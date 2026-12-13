// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

// Minimal protocol client for the daemon-side IPC tests. It speaks the fixed-size messages
// from smooth_scroll/ipc_protocol.h over the control socket and is not part of the shipped
// surface; extensions/cli carries the production client.

#include <smooth_scroll/ipc_protocol.h>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <fcntl.h>
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace smooth_scroll_test
{

using smooth_scroll::IpcMessage;
using smooth_scroll::IPC_MSG_ACK;
using smooth_scroll::IPC_MSG_ATTACH;
using smooth_scroll::IPC_MSG_BRAKE;
using smooth_scroll::IPC_MSG_GET_STATE;
using smooth_scroll::IPC_MSG_HELLO;
using smooth_scroll::IPC_MSG_READY;
using smooth_scroll::IPC_MSG_SET_PROFILE;
using smooth_scroll::IPC_MSG_STATE;
using smooth_scroll::IPC_PROTOCOL_VERSION;
using smooth_scroll::IPC_SOCKET_NAME;

class IpcTestClient
{
public:
  explicit IpcTestClient(const std::string& runtime_dir)
  {
    socket_path_ = runtime_dir;
    if (socket_path_.size() > 1 && socket_path_.back() == '/')
      socket_path_.pop_back();
    socket_path_ += "/" + std::string(IPC_SOCKET_NAME);
  }

  ~IpcTestClient()
  {
    close();
  }

  IpcTestClient(const IpcTestClient&) = delete;
  IpcTestClient& operator=(const IpcTestClient&) = delete;

  bool open()
  {
    fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd_ == -1)
      return false;

    const timeval timeout{ 2, 0 };
    setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd_, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    struct sockaddr_un address {};
    address.sun_family = AF_UNIX;
    if (socket_path_.size() >= sizeof(address.sun_path))
      return fail();
    std::memcpy(address.sun_path, socket_path_.c_str(), socket_path_.size() + 1);
    if (connect(fd_, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) != 0)
      return fail();
    return true;
  }

  bool send(const IpcMessage& message)
  {
    return write_exact(&message, sizeof(message));
  }

  bool receive(IpcMessage& message)
  {
    return read_exact(&message, sizeof(message));
  }

  bool hello(uint32_t version = IPC_PROTOCOL_VERSION)
  {
    return send(IpcMessage{ IPC_MSG_HELLO, version, 0, 0 });
  }

  bool handshake(uint32_t* version = nullptr, uint32_t* pid = nullptr)
  {
    if (!open() || !hello())
      return false;
    IpcMessage response{};
    if (!receive(response) || response.type != IPC_MSG_READY)
      return false;
    if (version)
      *version = response.arg1;
    if (pid)
      *pid = response.arg2;
    return true;
  }

  bool get_state(uint32_t words[8])
  {
    if (!send(IpcMessage{ IPC_MSG_GET_STATE, 0, 0, 0 }))
      return false;
    struct alignas(4) StateMessage
    {
      IpcMessage header;
      uint32_t words[8];
    } response{};
    if (!read_exact(&response, sizeof(response)) || response.header.type != IPC_MSG_STATE)
      return false;
    std::memcpy(words, response.words, sizeof(response.words));
    return true;
  }

  bool brake()
  {
    return acknowledge(IpcMessage{ IPC_MSG_BRAKE, 0, 0, 0 });
  }

  bool set_profile(uint32_t id)
  {
    return acknowledge(IpcMessage{ IPC_MSG_SET_PROFILE, id, 0, 0 });
  }

  // Returns the received read-only segment descriptor, or -1.
  int attach()
  {
    if (!send(IpcMessage{ IPC_MSG_ATTACH, 0, 0, 0 }))
      return -1;

    IpcMessage response{};
    alignas(struct cmsghdr) unsigned char control[CMSG_SPACE(sizeof(int))];
    struct iovec iov{ &response, sizeof(response) };
    struct msghdr message {};
    message.msg_iov = &iov;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);

    ssize_t received = 0;
    while (received <= 0)
    {
      received = recvmsg(fd_, &message, 0);
      if (received <= 0 && !(received == -1 && errno == EINTR))
        return -1;
    }
    if (response.type != IPC_MSG_ACK || response.arg0 != 0)
      return -1;

    for (struct cmsghdr* credential = CMSG_FIRSTHDR(&message); credential;
         credential = CMSG_NXTHDR(&message, credential))
    {
      if (credential->cmsg_level == SOL_SOCKET && credential->cmsg_type == SCM_RIGHTS &&
          credential->cmsg_len == CMSG_LEN(sizeof(int)))
      {
        int fd = -1;
        std::memcpy(&fd, CMSG_DATA(credential), sizeof(int));
        return fd;
      }
    }
    return -1;
  }

  int fd() const
  {
    return fd_;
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
  bool acknowledge(const IpcMessage& request)
  {
    if (!send(request))
      return false;
    IpcMessage response{};
    return receive(response) && response.type == IPC_MSG_ACK && response.arg0 == 0;
  }

  bool fail()
  {
    close();
    return false;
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
      return fail();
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
      return fail();
    }
    return true;
  }

  std::string socket_path_;
  int fd_{ -1 };
};

}  // namespace smooth_scroll_test