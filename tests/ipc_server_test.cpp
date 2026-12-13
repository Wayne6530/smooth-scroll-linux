// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "ipc_server.h"
#include "ipc_test_client.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdlib>
#include <cstdint>
#include <iostream>
#include <string>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

using smooth_scroll::IpcServer;
using smooth_scroll::SmoothScrollIPC;
using smooth_scroll_test::IpcTestClient;

std::string makeTempDir()
{
  char pattern[] = "/tmp/smooth-scroll-ipc-test-XXXXXX";
  const char* directory = mkdtemp(pattern);
  assert(directory);
  if (!directory)
    std::abort();
  return directory;
}

void removeTree(const std::string& directory)
{
  unlink((directory + "/control.sock").c_str());
  unlink((directory + "/state.shm").c_str());
  rmdir(directory.c_str());
}

void testHandshakeAndState()
{
  const std::string dir = makeTempDir();
  {
    IpcServer server{ dir };
    assert(server.initialize());

    struct stat info {};
    assert(stat((dir + "/control.sock").c_str(), &info) == 0);
    assert(S_ISSOCK(info.st_mode));
    assert((info.st_mode & 0777) == 0666);
    assert(stat((dir + "/state.shm").c_str(), &info) == 0);
    assert(S_ISREG(info.st_mode));
    assert((info.st_mode & 0777) == 0600);

    IpcTestClient client{ dir };
    uint32_t version = 0;
    uint32_t pid = 0;
    assert(client.handshake(&version, &pid));
    assert(version == smooth_scroll::IPC_PROTOCOL_VERSION);
    assert(pid == static_cast<uint32_t>(getpid()));

    uint32_t words[8] = {};
    assert(client.get_state(words));
    assert(words[0] == smooth_scroll::IPC_MAGIC_VERSION_EXPECTED);
    assert(words[1] == static_cast<uint32_t>(getpid()));
    assert(words[2] == 0);

    server.setConnected();
    server.setSpeed(100, true, false);
    server.setActiveProfileId(3);
    assert(client.get_state(words));
    assert(words[2] == (smooth_scroll::IPC_STATE_CONNECTED | smooth_scroll::IPC_STATE_DIRECTION | (100u << 16)));
    assert(words[6] == 3);

    server.setDirectModeConnected();
    assert(server.directMode());
    server.setDisconnected();
    assert(client.get_state(words));
    assert(words[2] == smooth_scroll::IPC_STATE_DIRECT_MODE);
    server.setDirectModeConnected();
    server.resetMotionState();
    assert(client.get_state(words));
    assert(words[2] & smooth_scroll::IPC_STATE_DIRECT_MODE);
    server.setConnected();
    assert(client.get_state(words));
    assert(words[2] == smooth_scroll::IPC_STATE_CONNECTED);

    server.setKeyboardPassthrough(true);
    assert(client.get_state(words));
    assert(words[2] & smooth_scroll::IPC_STATE_KEYBOARD_PASSTHROUGH);
    server.setKeyboardPassthrough(false);
    server.setAutoScrollOffset(-123, 456);
    assert(client.get_state(words));
    assert(words[5] == smooth_scroll::packAutoScrollOffset(-123, 456));

    // Brake and profile requests travel as authenticated messages, not as segment writes.
    assert(client.brake());
    assert(server.checkBrakeRequest());
    assert(!server.checkBrakeRequest());
    assert(server.requestedProfileId() == 0);
    assert(client.set_profile(2));
    assert(server.requestedProfileId() == 2);
    assert(client.get_state(words));
    assert(words[4] == 2);
    assert(client.brake());
    assert(server.checkBrakeRequest());

    // ATTACH transfers a read-only descriptor of the daemon-written segment.
    const int attached = client.attach();
    assert(attached >= 0);
    assert((fcntl(attached, F_GETFL) & O_ACCMODE) == O_RDONLY);
    void* address = mmap(nullptr, sizeof(SmoothScrollIPC), PROT_READ, MAP_SHARED, attached, 0);
    assert(address != MAP_FAILED);
    auto* ipc = static_cast<SmoothScrollIPC*>(address);
    assert(ipc->magic_version.load() == smooth_scroll::IPC_MAGIC_VERSION_EXPECTED);
    assert(ipc->active_profile_id.load() == 3);
    assert(munmap(address, sizeof(SmoothScrollIPC)) == 0);
    assert(close(attached) == 0);
  }

  // An orderly shutdown removes both runtime files.
  assert(access((dir + "/control.sock").c_str(), F_OK) == -1);
  assert(access((dir + "/state.shm").c_str(), F_OK) == -1);
  removeTree(dir);
}

void testProtocolRejections()
{
  const std::string dir = makeTempDir();
  {
    IpcServer server{ dir };
    assert(server.initialize());

    // A stale client version is answered with an error and the connection is closed.
    IpcTestClient stale{ dir };
    assert(stale.open());
    assert(stale.hello(smooth_scroll::IPC_PROTOCOL_VERSION - 1));
    smooth_scroll::IpcMessage response{};
    assert(stale.receive(response));
    assert(response.type == smooth_scroll::IPC_MSG_ERROR);
    assert(response.arg0 == smooth_scroll::IPC_ERR_VERSION);

    // A request before the handshake is rejected.
    IpcTestClient impatient{ dir };
    assert(impatient.open());
    assert(impatient.send(smooth_scroll::IpcMessage{ smooth_scroll::IPC_MSG_GET_STATE, 0, 0, 0 }));
    assert(impatient.receive(response));
    assert(response.type == smooth_scroll::IPC_MSG_ERROR);
    assert(response.arg0 == smooth_scroll::IPC_ERR_MESSAGE);

    // A second handshake on the same connection is rejected.
    IpcTestClient abrupt{ dir };
    assert(abrupt.open());
    assert(abrupt.hello());
    smooth_scroll::IpcMessage ready{};
    assert(abrupt.receive(ready));
    assert(ready.type == smooth_scroll::IPC_MSG_READY);
    assert(abrupt.send(smooth_scroll::IpcMessage{ smooth_scroll::IPC_MSG_HELLO, 0, 0, 0 }));
    assert(abrupt.receive(response));
    assert(response.type == smooth_scroll::IPC_MSG_ERROR);
    assert(response.arg0 == smooth_scroll::IPC_ERR_MESSAGE);
  }
  removeTree(dir);
}

void testStaleFilesAreReplaced()
{
  const std::string dir = makeTempDir();
  {
    // A crashed predecessor can leave junk at both paths; the daemon replaces them.
    const int junk = open((dir + "/state.shm").c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
    assert(junk >= 0);
    assert(write(junk, "junk", 4) == 4);
    assert(close(junk) == 0);
    const int junk_socket = open((dir + "/control.sock").c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
    assert(junk_socket >= 0);
    assert(close(junk_socket) == 0);

    IpcServer server{ dir };
    assert(server.initialize());

    struct stat info {};
    assert(stat((dir + "/state.shm").c_str(), &info) == 0);
    assert(S_ISREG(info.st_mode));
    assert((info.st_mode & 0777) == 0600);

    IpcTestClient client{ dir };
    assert(client.handshake());
    uint32_t words[8] = {};
    assert(client.get_state(words));
    assert(words[0] == smooth_scroll::IPC_MAGIC_VERSION_EXPECTED);
  }

  // The replacement is durable: a fresh daemon starts cleanly in the same directory.
  {
    IpcServer server{ dir };
    assert(server.initialize());
    IpcTestClient client{ dir };
    assert(client.handshake());
  }
  removeTree(dir);
}

void testSecondInstanceIsRejected()
{
  const std::string dir = makeTempDir();
  {
    IpcServer first{ dir };
    assert(first.initialize());

    IpcServer second{ dir };
    assert(!second.initialize());

    // The running daemon keeps serving and its segment survives the rejected start.
    IpcTestClient client{ dir };
    assert(client.handshake());
    struct stat info {};
    assert(stat((dir + "/state.shm").c_str(), &info) == 0);
  }
  removeTree(dir);
}

void testRuntimeDirFromEnvironment()
{
  const std::string dir = makeTempDir();
  assert(setenv(smooth_scroll::IPC_RUNTIME_DIR_ENV, dir.c_str(), 1) == 0);
  {
    IpcServer server{};
    assert(server.initialize());
    IpcTestClient client{ dir };
    assert(client.handshake());
  }
  assert(unsetenv(smooth_scroll::IPC_RUNTIME_DIR_ENV) == 0);
  removeTree(dir);
}

}  // namespace

int main()
{
  testHandshakeAndState();
  testProtocolRejections();
  testStaleFilesAreReplaced();
  testSecondInstanceIsRejected();
  testRuntimeDirFromEnvironment();
  std::cout << "ipc_server_test: all tests passed\n";
  return 0;
}