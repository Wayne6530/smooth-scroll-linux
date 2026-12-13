// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <smooth_scroll/ipc_protocol.h>

#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <string>

namespace smooth_scroll
{

// Resolve the daemon runtime directory: SMOOTH_SCROLL_RUNTIME_DIR or the service
// default. The authenticated control socket lives inside it.
inline std::string ipc_socket_path()
{
  const char* override_dir = std::getenv(IPC_RUNTIME_DIR_ENV);
  std::string directory = (override_dir && *override_dir) ? override_dir : IPC_RUNTIME_DIR_DEFAULT;
  while (directory.size() > 1 && directory.back() == '/')
    directory.pop_back();
  return directory + "/" + IPC_SOCKET_NAME;
}

// A small blocking client for the daemon control socket. Every operation is one
// fixed-size request and one fixed-size response; any failed exchange closes the
// connection, so the caller reconnects before the next operation. The daemon
// authenticates the connection with kernel-provided peer credentials; no
// privileged setup is required of the caller.
class IpcClient
{
public:
  IpcClient() = default;
  ~IpcClient()
  {
    close();
  }

  IpcClient(const IpcClient&) = delete;
  IpcClient& operator=(const IpcClient&) = delete;

  // Connect to the default socket and complete the handshake.
  bool connect()
  {
    return connect(ipc_socket_path());
  }

  // Connect to an explicit socket path and complete the handshake.
  bool connect(const std::string& socket_path)
  {
    close();

    fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd_ == -1)
      return false;

    const timeval timeout{ 2, 0 };
    setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd_, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    struct sockaddr_un address {};
    address.sun_family = AF_UNIX;
    if (socket_path.size() >= sizeof(address.sun_path))
    {
      close();
      return false;
    }
    std::memcpy(address.sun_path, socket_path.c_str(), socket_path.size() + 1);
    if (::connect(fd_, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) != 0)
    {
      close();
      return false;
    }

    const IpcMessage hello{ IPC_MSG_HELLO, IPC_PROTOCOL_VERSION, 0, 0 };
    IpcMessage response{};
    if (!write_exact(&hello, sizeof(hello)) || !read_exact(&response, sizeof(response)) ||
        response.type != IPC_MSG_READY)
    {
      close();
      return false;
    }
    return true;
  }

  // Fetch the current 32-byte state block.
  bool requestState(SmoothScrollIPC& state)
  {
    const IpcMessage request{ IPC_MSG_GET_STATE, 0, 0, 0 };
    struct alignas(4) StateResponse
    {
      IpcMessage header;
      uint32_t words[8];
    } response{};

    if (!write_exact(&request, sizeof(request)) || !read_exact(&response, sizeof(response)) ||
        response.header.type != IPC_MSG_STATE)
    {
      close();
      return false;
    }

    state.magic_version.store(response.words[0], std::memory_order_relaxed);
    state.daemon_pid.store(response.words[1], std::memory_order_relaxed);
    state.state_bits.store(response.words[2], std::memory_order_relaxed);
    state.scroll_id.store(response.words[3], std::memory_order_relaxed);
    state.requested_profile_id.store(response.words[4], std::memory_order_relaxed);
    state.auto_scroll_offset.store(response.words[5], std::memory_order_relaxed);
    state.active_profile_id.store(response.words[6], std::memory_order_relaxed);
    state.reserved.store(response.words[7], std::memory_order_relaxed);
    return true;
  }

  // Stop ordinary inertia, re-anchor a held Auto Scroll gesture, or exit latched
  // Auto Scroll.
  bool brake()
  {
    return acknowledge(IPC_MSG_BRAKE, 0);
  }

  // Request a persistent profile switch. Success confirms the daemon recorded the
  // request, not that the switch finished.
  bool setRequestedProfile(uint32_t id)
  {
    return acknowledge(IPC_MSG_SET_PROFILE, id);
  }

  void close()
  {
    if (fd_ != -1)
    {
      ::close(fd_);
      fd_ = -1;
    }
  }

private:
  bool acknowledge(uint32_t type, uint32_t arg0)
  {
    const IpcMessage request{ type, arg0, 0, 0 };
    IpcMessage response{};
    if (!write_exact(&request, sizeof(request)) || !read_exact(&response, sizeof(response)) ||
        response.type != IPC_MSG_ACK || response.arg0 != 0)
    {
      close();
      return false;
    }
    return true;
  }

  bool write_exact(const void* data, std::size_t size)
  {
    const auto* bytes = static_cast<const unsigned char*>(data);
    std::size_t sent = 0;
    while (sent < size)
    {
      const ssize_t result = ::send(fd_, bytes + sent, size - sent, MSG_NOSIGNAL);
      if (result > 0)
      {
        sent += static_cast<std::size_t>(result);
        continue;
      }
      if (result == -1 && errno == EINTR)
        continue;
      close();
      return false;
    }
    return true;
  }

  bool read_exact(void* data, std::size_t size)
  {
    auto* bytes = static_cast<unsigned char*>(data);
    std::size_t received = 0;
    while (received < size)
    {
      const ssize_t result = ::recv(fd_, bytes + received, size - received, 0);
      if (result > 0)
      {
        received += static_cast<std::size_t>(result);
        continue;
      }
      if (result == -1 && errno == EINTR)
        continue;
      close();
      return false;
    }
    return true;
  }

  int fd_{ -1 };
};

}  // namespace smooth_scroll