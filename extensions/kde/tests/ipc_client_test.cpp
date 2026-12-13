// SPDX-License-Identifier: MIT
#include "ipc_client.h"

#include <smooth_scroll/ipc_protocol.h>

#include <csignal>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{

using smooth_scroll::IpcMessage;
using smooth_scroll::IPC_MSG_ACK;
using smooth_scroll::IPC_MSG_GET_STATE;
using smooth_scroll::IPC_MSG_HELLO;
using smooth_scroll::IPC_MSG_READY;
using smooth_scroll::IPC_MSG_SET_PROFILE;
using smooth_scroll::IPC_MSG_STATE;
using smooth_scroll::IPC_MSG_BRAKE;
using smooth_scroll::IPC_MAGIC_VERSION_EXPECTED;
using smooth_scroll::IPC_PROTOCOL_VERSION;
using smooth_scroll::IPC_STATE_CONNECTED;
using smooth_scroll::IPC_STATE_DIRECT_MODE;

// A minimal fake daemon: READY after HELLO, a fixed state block for GET_STATE, ACK for
// everything else. It exercises the client's handshake, exchange, and reconnect paths.
void fakeDaemon(const std::string& path)
{
  unlink(path.c_str());

  const int listener = socket(AF_UNIX, SOCK_STREAM, 0);
  if (listener < 0)
    _exit(1);

  struct sockaddr_un address {};
  address.sun_family = AF_UNIX;
  std::strncpy(address.sun_path, path.c_str(), sizeof(address.sun_path) - 1);
  if (bind(listener, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) != 0 ||
      chmod(path.c_str(), 0666) != 0 || listen(listener, 4) != 0)
    _exit(1);

  while (true)
  {
    const int client = accept(listener, nullptr, nullptr);
    if (client < 0)
      continue;

    while (true)
    {
      IpcMessage request{};
      auto* bytes = reinterpret_cast<unsigned char*>(&request);
      std::size_t received = 0;
      while (received < sizeof(request))
      {
        const ssize_t result = recv(client, bytes + received, sizeof(request) - received, 0);
        if (result <= 0)
          break;
        received += static_cast<std::size_t>(result);
      }
      if (received != sizeof(request))
        break;

      if (request.type == IPC_MSG_HELLO)
      {
        const IpcMessage ready{ IPC_MSG_READY, 0, IPC_PROTOCOL_VERSION, static_cast<uint32_t>(getpid()) };
        if (send(client, &ready, sizeof(ready), MSG_NOSIGNAL) != static_cast<ssize_t>(sizeof(ready)))
          break;
        continue;
      }
      if (request.type == IPC_MSG_GET_STATE)
      {
        struct alignas(4) StateResponse
        {
          IpcMessage header;
          uint32_t words[8];
        } response{{ IPC_MSG_STATE, 0, 0, 0 }, {}};
        response.words[0] = IPC_MAGIC_VERSION_EXPECTED;
        response.words[1] = static_cast<uint32_t>(getpid());
        response.words[2] = IPC_STATE_CONNECTED | IPC_STATE_DIRECT_MODE;
        if (send(client, &response, sizeof(response), MSG_NOSIGNAL) != static_cast<ssize_t>(sizeof(response)))
          break;
        continue;
      }
      if (request.type == IPC_MSG_BRAKE || request.type == IPC_MSG_SET_PROFILE)
      {
        const IpcMessage ack{ IPC_MSG_ACK, 0, 0, 0 };
        if (send(client, &ack, sizeof(ack), MSG_NOSIGNAL) != static_cast<ssize_t>(sizeof(ack)))
          break;
        continue;
      }
      break;
    }
    close(client);
  }
}

pid_t startFakeDaemon(const std::string& path)
{
  const pid_t child = fork();
  if (child < 0)
    return -1;
  if (child == 0)
  {
    fakeDaemon(path);
    _exit(0);
  }
  return child;
}

void stopFakeDaemon(pid_t& daemon)
{
  if (daemon > 0)
  {
    kill(daemon, SIGKILL);
    int status = 0;
    waitpid(daemon, &status, 0);
    daemon = -1;
  }
}

template <typename Predicate>
bool eventually(Predicate predicate)
{
  for (int attempt = 0; attempt < 100; ++attempt)
  {
    if (predicate())
      return true;
    usleep(10000);
  }
  return false;
}

}  // namespace

int main()
{
  char pattern[] = "/tmp/smooth-scroll-kde-ipc-XXXXXX";
  const std::string directory = mkdtemp(pattern);
  if (directory.empty())
    return 1;
  const std::string path = directory + "/control.sock";

  SmoothScrollKWin::IpcClient client(path);

  // Nothing is listening yet: the client reports an invalid snapshot.
  if (client.readSnapshot().valid)
    return 1;

  pid_t daemon = startFakeDaemon(path);
  if (daemon <= 0)
    return 1;

  const bool connected = eventually([&] {
    const auto snapshot = client.readSnapshot();
    return snapshot.valid && snapshot.connected && snapshot.directMode &&
           snapshot.pid == static_cast<uint32_t>(daemon);
  });
  const bool stopped = client.requestStop({});
  const bool profiled = client.setRequestedProfile(2);

  // A killed daemon breaks the connection; the next read reports invalid instead of
  // trusting the stale state block.
  stopFakeDaemon(daemon);
  const bool detectedExit = !client.readSnapshot().valid;

  // A restarted daemon is picked up by the lazy reconnect.
  daemon = startFakeDaemon(path);
  const bool reconnected =
      daemon > 0 &&
      eventually([&] { return client.readSnapshot().connected; });
  stopFakeDaemon(daemon);

  unlink(path.c_str());
  rmdir(directory.c_str());
  return connected && stopped && profiled && detectedExit && reconnected ? 0 : 1;
}