// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "ipc_server.h"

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

using smooth_scroll::IPC_STATE_KEYBOARD_PASSTHROUGH;
using smooth_scroll::IpcServer;
using smooth_scroll::SmoothScrollIPC;

void testProfileRequestDoesNotBrake()
{
  const std::string shm_name = "/smooth_scroll_ipc_test_" + std::to_string(getpid());
  shm_unlink(shm_name.c_str());

  {
    IpcServer server{ shm_name };
    const bool initialized = server.initialize();
    assert(initialized);
    if (!initialized)
      std::abort();

    const int fd = shm_open(shm_name.c_str(), O_RDWR, 0);
    assert(fd >= 0);
    if (fd < 0)
      std::abort();
    void* address = mmap(nullptr, sizeof(SmoothScrollIPC), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    assert(address != MAP_FAILED);
    if (address == MAP_FAILED)
      std::abort();
    auto* ipc = static_cast<SmoothScrollIPC*>(address);

    assert(!server.directMode());
    assert(!server.requestedProfileId());
    assert(!server.checkBrakeRequest());

    ipc->requested_profile_id.store(1, std::memory_order_relaxed);
    assert(server.requestedProfileId());
    assert(!server.checkBrakeRequest());

    server.setDirectModeConnected();
    assert(ipc->state_bits.load() == (smooth_scroll::IPC_STATE_CONNECTED | smooth_scroll::IPC_STATE_DIRECT_MODE));
    server.setDisconnected();
    assert(server.directMode());
    assert(ipc->state_bits.load() == smooth_scroll::IPC_STATE_DIRECT_MODE);
    server.setDirectModeConnected();
    server.resetMotionState();
    assert(ipc->state_bits.load() & smooth_scroll::IPC_STATE_DIRECT_MODE);
    server.setConnected();
    assert(ipc->state_bits.load() == smooth_scroll::IPC_STATE_CONNECTED);
    server.setDisconnected();
    assert(ipc->state_bits.load() == 0);

    server.setActiveProfileId(42);
    assert(ipc->active_profile_id.load() == 42);
    assert(ipc->requested_profile_id.load() == 1);
    server.setKeyboardPassthrough(true);
    assert((ipc->state_bits.load(std::memory_order_relaxed) & IPC_STATE_KEYBOARD_PASSTHROUGH) != 0);
    server.setKeyboardPassthrough(false);
    assert((ipc->state_bits.load(std::memory_order_relaxed) & IPC_STATE_KEYBOARD_PASSTHROUGH) == 0);

    ipc->scroll_id.fetch_add(1, std::memory_order_relaxed);
    assert(server.checkBrakeRequest());
    assert(!server.checkBrakeRequest());

    server.setDirectModeConnected();
    if (munmap(address, sizeof(SmoothScrollIPC)) != 0)
      std::abort();
    if (close(fd) != 0)
      std::abort();
  }

  {
    IpcServer restarted{ shm_name };
    if (!restarted.initialize())
      std::abort();
    assert(!restarted.directMode());
  }

  if (shm_unlink(shm_name.c_str()) != 0)
    std::abort();
}

unsigned long segmentInode(const std::string& shm_name)
{
  const int fd = shm_open(shm_name.c_str(), O_RDWR, 0);
  assert(fd >= 0);
  if (fd < 0)
    std::abort();
  struct stat info {};
  assert(fstat(fd, &info) == 0);
  assert(close(fd) == 0);
  return static_cast<unsigned long>(info.st_ino);
}

void testSegmentOwnership()
{
  const std::string shm_name = "/smooth_scroll_ipc_ownership_" + std::to_string(getpid());
  const std::string path = "/dev/shm" + shm_name;
  shm_unlink(shm_name.c_str());

  // A stale regular segment owned by this user is reused in place so clients that stayed
  // mapped across a daemon restart keep observing the fresh state.
  unsigned long inode = 0;
  {
    IpcServer server{ shm_name };
    assert(server.initialize());
    inode = segmentInode(shm_name);
  }
  {
    IpcServer restarted{ shm_name };
    assert(restarted.initialize());
    assert(segmentInode(shm_name) == inode);
  }

  // A non-regular segment planted at the name is replaced by a usable one.
  assert(shm_unlink(shm_name.c_str()) == 0);
  assert(mkfifo(path.c_str(), 0666) == 0);
  {
    IpcServer server{ shm_name };
    assert(server.initialize());
    const int fd = shm_open(shm_name.c_str(), O_RDWR, 0);
    assert(fd >= 0);
    if (fd < 0)
      std::abort();
    struct stat info {};
    assert(fstat(fd, &info) == 0);
    assert(S_ISREG(info.st_mode));
    assert(close(fd) == 0);
  }

  // A segment owned by another local user is replaced when the daemon runs as root.
  if (geteuid() == 0)
  {
    assert(shm_unlink(shm_name.c_str()) == 0);
    const int planted = open(path.c_str(), O_RDWR | O_CREAT, 0600);
    assert(planted >= 0);
    if (planted < 0)
      std::abort();
    assert(close(planted) == 0);
    assert(chown(path.c_str(), 65534, -1) == 0);
    {
      IpcServer server{ shm_name };
      assert(server.initialize());
      const int fd = shm_open(shm_name.c_str(), O_RDWR, 0);
      assert(fd >= 0);
      if (fd < 0)
        std::abort();
      struct stat info {};
      assert(fstat(fd, &info) == 0);
      assert(info.st_uid == geteuid());
      assert(close(fd) == 0);
    }
  }

  assert(shm_unlink(shm_name.c_str()) == 0);
}

}  // namespace

int main()
{
  testProfileRequestDoesNotBrake();
  testSegmentOwnership();
  std::cout << "ipc_server_test: all tests passed\n";
  return 0;
}
