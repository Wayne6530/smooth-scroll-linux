// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "ipc_server.h"

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <system_error>
#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstring>
#include <vector>

#include <spdlog/spdlog.h>

namespace smooth_scroll
{

namespace
{

// Bound on simultaneous client connections. The listener drops a stalled client instead of
// blocking the loop, so the bound only protects against descriptor exhaustion.
constexpr std::size_t kMaxIpcClients = 64;
constexpr int kListenBacklog = 16;
constexpr uint32_t kCredentialOverflow = std::numeric_limits<uint32_t>::max();

bool readExact(int fd, void* buffer, std::size_t size)
{
  auto* bytes = static_cast<unsigned char*>(buffer);
  std::size_t received = 0;
  while (received < size)
  {
    const ssize_t result = recv(fd, bytes + received, size - received, 0);
    if (result > 0)
    {
      received += static_cast<std::size_t>(result);
      continue;
    }
    if (result == -1 && errno == EINTR)
      continue;
    // EOF, a stalled peer, or an error: the message stream is out of sync.
    return false;
  }
  return true;
}

bool writeExact(int fd, const void* buffer, std::size_t size)
{
  const auto* bytes = static_cast<const unsigned char*>(buffer);
  std::size_t sent = 0;
  while (sent < size)
  {
    const ssize_t result = send(fd, bytes + sent, size - sent, MSG_NOSIGNAL);
    if (result > 0)
    {
      sent += static_cast<std::size_t>(result);
      continue;
    }
    if (result == -1 && errno == EINTR)
      continue;
    // EAGAIN means the client stopped reading; drop it instead of stalling the loop.
    return false;
  }
  return true;
}

bool sendResponse(int fd, uint32_t type, uint32_t status, uint32_t arg0 = 0, uint32_t arg1 = 0)
{
  const IpcMessage message{ type, status, arg0, arg1 };
  return writeExact(fd, &message, sizeof(message));
}

}  // namespace

IpcServer::IpcServer(std::string_view runtime_dir) : runtime_dir_(runtime_dir)
{
}

IpcServer::~IpcServer()
{
  cleanup();
}

bool IpcServer::initialize()
{
  if (!resolveRuntimeDir())
    return false;
  if (!probeLiveListener())
    return false;
  if (!createSegment())
    return false;
  if (!openListener())
    return false;

  seen_brake_token_ = brake_token_.load(std::memory_order_relaxed);

  try
  {
    listener_thread_ = std::thread{ &IpcServer::runListenerLoop, this };
  }
  catch (const std::system_error& error)
  {
    SPDLOG_ERROR("Failed to start the IPC listener thread: {}", error.what());
    return false;
  }
  return true;
}

bool IpcServer::resolveRuntimeDir()
{
  if (runtime_dir_.empty())
  {
    const char* override_dir = std::getenv(IPC_RUNTIME_DIR_ENV);
    runtime_dir_ = (override_dir && *override_dir) ? override_dir : IPC_RUNTIME_DIR_DEFAULT;
  }
  while (runtime_dir_.size() > 1 && runtime_dir_.back() == '/')
    runtime_dir_.pop_back();

  socket_path_ = runtime_dir_ + "/" + IPC_SOCKET_NAME;
  segment_path_ = runtime_dir_ + "/" + IPC_SEGMENT_NAME;

  struct stat info {};
  if (stat(runtime_dir_.c_str(), &info) != 0)
  {
    if (errno != ENOENT || mkdir(runtime_dir_.c_str(), 0755) != 0)
    {
      SPDLOG_ERROR("Failed to open the IPC runtime directory '{}': {}", runtime_dir_, std::strerror(errno));
      return false;
    }
  }
  else if (!S_ISDIR(info.st_mode))
  {
    SPDLOG_ERROR("The IPC runtime path '{}' is not a directory", runtime_dir_);
    return false;
  }
  return true;
}

bool IpcServer::createSegment()
{
  // The runtime directory belongs to the daemon user, so anything already at the segment path
  // is stale: a crashed predecessor never got to remove it. Replace it instead of trusting it;
  // a segment this process may not remove is rejected rather than shared.
  unlink(segment_path_.c_str());

  segment_fd_ = open(segment_path_.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (segment_fd_ == -1)
  {
    SPDLOG_ERROR("Failed to create the state segment '{}': {}", segment_path_, std::strerror(errno));
    return false;
  }
  segment_owned_ = true;

  if (fchmod(segment_fd_, 0600) == -1)
  {
    SPDLOG_ERROR("Failed to chmod the state segment: {}", std::strerror(errno));
    return false;
  }

  if (ftruncate(segment_fd_, sizeof(SmoothScrollIPC)) == -1)
  {
    SPDLOG_ERROR("Failed to truncate the state segment: {}", std::strerror(errno));
    return false;
  }

  void* addr = mmap(nullptr, sizeof(SmoothScrollIPC), PROT_READ | PROT_WRITE, MAP_SHARED, segment_fd_, 0);
  if (addr == MAP_FAILED)
  {
    SPDLOG_ERROR("Failed to mmap the state segment: {}", std::strerror(errno));
    return false;
  }

  mapped_memory_ = static_cast<SmoothScrollIPC*>(addr);

  mapped_memory_->state_bits.store(0, std::memory_order_relaxed);
  mapped_memory_->scroll_id.store(0, std::memory_order_relaxed);
  mapped_memory_->requested_profile_id.store(0, std::memory_order_relaxed);
  mapped_memory_->auto_scroll_offset.store(0, std::memory_order_relaxed);
  mapped_memory_->active_profile_id.store(0, std::memory_order_relaxed);
  mapped_memory_->reserved.store(0, std::memory_order_relaxed);

  mapped_memory_->daemon_pid.store(getpid(), std::memory_order_relaxed);
  mapped_memory_->magic_version.store(IPC_MAGIC_VERSION_EXPECTED, std::memory_order_release);

  // Clients receive the read-only descriptor; the writable one stays with the daemon.
  segment_read_fd_ = open(segment_path_.c_str(), O_RDONLY | O_CLOEXEC);
  if (segment_read_fd_ == -1)
  {
    SPDLOG_ERROR("Failed to reopen the state segment for clients: {}", std::strerror(errno));
    return false;
  }
  return true;
}

bool IpcServer::probeLiveListener() const
{
  if (socket_path_.size() >= sizeof(sockaddr_un::sun_path))
  {
    SPDLOG_ERROR("The IPC socket path '{}' is too long", socket_path_);
    return false;
  }

  // A reachable listener means another daemon already owns the runtime directory; fail before
  // touching any files. A stale socket file from a crash refuses the connection and is
  // replaced by the bind below.
  const int probe = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (probe == -1)
  {
    SPDLOG_ERROR("Failed to probe the IPC socket: {}", std::strerror(errno));
    return false;
  }

  struct sockaddr_un address {};
  address.sun_family = AF_UNIX;
  std::memcpy(address.sun_path, socket_path_.c_str(), socket_path_.size() + 1);
  const bool serving = connect(probe, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) == 0;
  close(probe);
  if (serving)
  {
    SPDLOG_ERROR("Another Smooth Scroll daemon is already serving '{}'", socket_path_);
    return false;
  }
  return true;
}

bool IpcServer::openListener()
{
  listener_fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (listener_fd_ == -1)
  {
    SPDLOG_ERROR("Failed to create the IPC socket: {}", std::strerror(errno));
    return false;
  }

  struct sockaddr_un address {};
  address.sun_family = AF_UNIX;
  std::memcpy(address.sun_path, socket_path_.c_str(), socket_path_.size() + 1);

  unlink(socket_path_.c_str());
  if (bind(listener_fd_, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) != 0)
  {
    SPDLOG_ERROR("Failed to bind the IPC socket '{}': {}", socket_path_, std::strerror(errno));
    close(listener_fd_);
    listener_fd_ = -1;
    return false;
  }
  socket_owned_ = true;

  // Any local user may attempt the connection; every session is still authenticated through
  // its kernel-provided credentials before it is served. fchmod does not apply to socket
  // inodes, so the path is chmod'ed explicitly; until then the socket is owner-only.
  if (chmod(socket_path_.c_str(), 0666) == -1)
  {
    SPDLOG_ERROR("Failed to chmod the IPC socket: {}", std::strerror(errno));
    return false;
  }

  if (listen(listener_fd_, kListenBacklog) != 0)
  {
    SPDLOG_ERROR("Failed to listen on the IPC socket: {}", std::strerror(errno));
    return false;
  }

  const int flags = fcntl(listener_fd_, F_GETFL, 0);
  if (flags == -1 || fcntl(listener_fd_, F_SETFL, flags | O_NONBLOCK) != 0)
  {
    SPDLOG_ERROR("Failed to set the IPC socket non-blocking: {}", std::strerror(errno));
    return false;
  }

  shutdown_fd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  if (shutdown_fd_ == -1)
  {
    SPDLOG_ERROR("Failed to create the IPC shutdown eventfd: {}", std::strerror(errno));
    return false;
  }
  return true;
}

bool IpcServer::authorizePeer(uint32_t uid, uint32_t gid, int pid) const
{
  if (uid == kCredentialOverflow || gid == kCredentialOverflow)
  {
    SPDLOG_WARN("Rejected an IPC client with overflowed credentials");
    return false;
  }
  SPDLOG_DEBUG("IPC client connected: uid {} gid {} pid {}", uid, gid, pid);
  return true;
}

void IpcServer::runListenerLoop()
{
  struct Client
  {
    int fd;
    bool hello_done;
  };
  std::vector<Client> clients;

  while (!stopping_.load(std::memory_order_relaxed))
  {
    std::vector<pollfd> descriptors;
    descriptors.reserve(clients.size() + 2);
    descriptors.push_back({ listener_fd_, POLLIN, 0 });
    descriptors.push_back({ shutdown_fd_, POLLIN, 0 });
    for (const Client& client : clients)
      descriptors.push_back({ client.fd, POLLIN, 0 });

    const int poll_result = poll(descriptors.data(), descriptors.size(), -1);
    if (poll_result < 0)
    {
      if (errno == EINTR && !stopping_.load(std::memory_order_relaxed))
        continue;
      break;
    }
    if (descriptors[1].revents & POLLIN)
      break;

    // Service existing clients first so the descriptors match the client vector exactly;
    // connections accepted below are served on the next wake.
    std::size_t kept = 0;
    for (std::size_t index = 0; index < clients.size(); ++index)
    {
      const short revents = descriptors[index + 2].revents;
      if (revents & POLLIN)
      {
        if (serviceClient(clients[index].fd, clients[index].hello_done))
        {
          clients[kept++] = clients[index];
          continue;
        }
      }
      else if (!(revents & (POLLERR | POLLHUP | POLLNVAL)))
      {
        clients[kept++] = clients[index];
        continue;
      }
      // A hung-up client without pending data, or a failed exchange, is gone.
      close(clients[index].fd);
    }
    clients.resize(kept);

    if (descriptors[0].revents & POLLIN)
    {
      while (true)
      {
        const int fd = accept(listener_fd_, nullptr, nullptr);
        if (fd == -1)
        {
          if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR && errno != ECONNABORTED)
            SPDLOG_ERROR("IPC accept failed: {}", std::strerror(errno));
          break;
        }

        int flags = fcntl(fd, F_GETFD, 0);
        if (flags == -1 || fcntl(fd, F_SETFD, flags | FD_CLOEXEC) != 0)
        {
          SPDLOG_ERROR("Failed to configure an IPC client socket: {}", std::strerror(errno));
          close(fd);
          continue;
        }
        flags = fcntl(fd, F_GETFL, 0);
        if (flags == -1 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0)
        {
          SPDLOG_ERROR("Failed to configure an IPC client socket: {}", std::strerror(errno));
          close(fd);
          continue;
        }

        struct ucred peer {};
        socklen_t peer_length = sizeof(peer);
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &peer_length) != 0)
        {
          SPDLOG_WARN("Rejected an IPC client without credentials: {}", std::strerror(errno));
          close(fd);
          continue;
        }
        if (!authorizePeer(peer.uid, peer.gid, peer.pid))
        {
          close(fd);
          continue;
        }
        if (clients.size() >= kMaxIpcClients)
        {
          SPDLOG_WARN("Rejecting an IPC client: the connection limit is reached");
          close(fd);
          continue;
        }

        clients.push_back({ fd, false });
      }
    }
  }

  for (const Client& client : clients)
    close(client.fd);
}

bool IpcServer::serviceClient(int fd, bool& hello_done)
{
  IpcMessage request{};
  if (!readExact(fd, &request, sizeof(request)))
    return false;

  if (!hello_done)
  {
    if (request.type != IPC_MSG_HELLO)
    {
      sendResponse(fd, IPC_MSG_ERROR, IPC_ERR_MESSAGE);
      return false;
    }
    if (request.arg0 != IPC_PROTOCOL_VERSION)
    {
      sendResponse(fd, IPC_MSG_ERROR, IPC_ERR_VERSION);
      return false;
    }
    hello_done = true;
    sendResponse(fd, IPC_MSG_READY, 0, IPC_PROTOCOL_VERSION, static_cast<uint32_t>(getpid()));
    return true;
  }

  switch (request.type)
  {
    case IPC_MSG_GET_STATE:
    {
      struct alignas(4) StateMessage
      {
        IpcMessage header;
        uint32_t words[8];
      } response{{ IPC_MSG_STATE, 0, 0, 0 }, {}};

      response.words[0] = mapped_memory_->magic_version.load(std::memory_order_relaxed);
      response.words[1] = mapped_memory_->daemon_pid.load(std::memory_order_relaxed);
      response.words[2] = mapped_memory_->state_bits.load(std::memory_order_relaxed);
      response.words[3] = mapped_memory_->scroll_id.load(std::memory_order_relaxed);
      response.words[4] = mapped_memory_->requested_profile_id.load(std::memory_order_relaxed);
      response.words[5] = mapped_memory_->auto_scroll_offset.load(std::memory_order_relaxed);
      response.words[6] = mapped_memory_->active_profile_id.load(std::memory_order_relaxed);
      response.words[7] = mapped_memory_->reserved.load(std::memory_order_relaxed);
      return writeExact(fd, &response, sizeof(response));
    }

    case IPC_MSG_BRAKE:
      brake_token_.fetch_add(1, std::memory_order_relaxed);
      return sendResponse(fd, IPC_MSG_ACK, 0);

    case IPC_MSG_SET_PROFILE:
      requested_profile_.store(request.arg0, std::memory_order_relaxed);
      mapped_memory_->requested_profile_id.store(request.arg0, std::memory_order_relaxed);
      return sendResponse(fd, IPC_MSG_ACK, 0);

    case IPC_MSG_ATTACH:
    {
      IpcMessage header{ IPC_MSG_ACK, 0, 0, 0 };
      alignas(struct cmsghdr) unsigned char control[CMSG_SPACE(sizeof(int))];
      struct iovec iov{ &header, sizeof(header) };
      struct msghdr message {};
      message.msg_iov = &iov;
      message.msg_iovlen = 1;
      message.msg_control = control;
      message.msg_controllen = sizeof(control);

      struct cmsghdr* credential = CMSG_FIRSTHDR(&message);
      credential->cmsg_level = SOL_SOCKET;
      credential->cmsg_type = SCM_RIGHTS;
      credential->cmsg_len = CMSG_LEN(sizeof(int));
      std::memcpy(CMSG_DATA(credential), &segment_read_fd_, sizeof(int));

      ssize_t sent = 0;
      while (sent < static_cast<ssize_t>(sizeof(header)))
      {
        const ssize_t result = sendmsg(fd, &message, MSG_NOSIGNAL);
        if (result > 0)
        {
          sent += result;
          continue;
        }
        if (result == -1 && errno == EINTR)
          continue;
        return false;
      }
      return true;
    }

    default:
      sendResponse(fd, IPC_MSG_ERROR, IPC_ERR_MESSAGE);
      return false;
  }
}

void IpcServer::cleanup() noexcept
{
  stopping_.store(true, std::memory_order_relaxed);
  if (shutdown_fd_ >= 0)
  {
    const std::uint64_t value = 1;
    const ssize_t ignored = write(shutdown_fd_, &value, sizeof(value));
    static_cast<void>(ignored);
  }
  if (listener_thread_.joinable())
    listener_thread_.join();

  if (listener_fd_ != -1)
  {
    close(listener_fd_);
    listener_fd_ = -1;
  }
  if (shutdown_fd_ != -1)
  {
    close(shutdown_fd_);
    shutdown_fd_ = -1;
  }
  if (socket_owned_)
  {
    unlink(socket_path_.c_str());
    socket_owned_ = false;
  }
  if (segment_read_fd_ != -1)
  {
    close(segment_read_fd_);
    segment_read_fd_ = -1;
  }
  if (mapped_memory_)
  {
    // Announce the graceful exit for anything still observing the state block; the
    // closed listener is the primary signal.
    mapped_memory_->daemon_pid.store(0, std::memory_order_relaxed);
    munmap(mapped_memory_, sizeof(SmoothScrollIPC));
    mapped_memory_ = nullptr;
  }
  if (segment_fd_ != -1)
  {
    close(segment_fd_);
    segment_fd_ = -1;
  }
  if (segment_owned_)
  {
    unlink(segment_path_.c_str());
    segment_owned_ = false;
  }
}

void IpcServer::setConnected() noexcept
{
  state_ &= ~IPC_STATE_DIRECT_MODE;
  state_ |= IPC_STATE_CONNECTED;
  mapped_memory_->state_bits.store(state_, std::memory_order_relaxed);
}

void IpcServer::setDirectModeConnected() noexcept
{
  state_ |= IPC_STATE_CONNECTED | IPC_STATE_DIRECT_MODE;
  mapped_memory_->state_bits.store(state_, std::memory_order_relaxed);
}

void IpcServer::setDisconnected() noexcept
{
  state_ &= IPC_STATE_DIRECT_MODE;
  mapped_memory_->state_bits.store(state_, std::memory_order_relaxed);
  mapped_memory_->auto_scroll_offset.store(0, std::memory_order_relaxed);
}

void IpcServer::setKeyboardPassthrough(bool passthrough) noexcept
{
  if (passthrough)
  {
    state_ |= IPC_STATE_KEYBOARD_PASSTHROUGH;
  }
  else
  {
    state_ &= ~IPC_STATE_KEYBOARD_PASSTHROUGH;
  }
  mapped_memory_->state_bits.store(state_, std::memory_order_relaxed);
}

void IpcServer::setDragView(bool drag_view) noexcept
{
  if (drag_view)
  {
    state_ |= IPC_STATE_DRAG_VIEW;
    state_ &= 0x0000FFFF;
  }
  else
  {
    state_ &= ~IPC_STATE_DRAG_VIEW;
  }
  mapped_memory_->state_bits.store(state_, std::memory_order_relaxed);
}

void IpcServer::setFreeSpin(bool free_spin) noexcept
{
  if (free_spin)
  {
    state_ |= IPC_STATE_FREE_SPIN;
  }
  else
  {
    state_ &= ~IPC_STATE_FREE_SPIN;
  }
  mapped_memory_->state_bits.store(state_, std::memory_order_relaxed);
}

void IpcServer::setAutoScroll(bool auto_scroll) noexcept
{
  if (auto_scroll)
  {
    state_ |= IPC_STATE_AUTO_SCROLL;
  }
  else
  {
    state_ &= ~IPC_STATE_AUTO_SCROLL;
  }
  mapped_memory_->state_bits.store(state_, std::memory_order_relaxed);
}

void IpcServer::setAutoScrollAxes(bool horizontal_enabled, bool vertical_enabled) noexcept
{
  state_ &= ~(IPC_STATE_AUTO_SCROLL_HORIZONTAL_ENABLED | IPC_STATE_AUTO_SCROLL_VERTICAL_ENABLED);
  if (horizontal_enabled)
    state_ |= IPC_STATE_AUTO_SCROLL_HORIZONTAL_ENABLED;
  if (vertical_enabled)
    state_ |= IPC_STATE_AUTO_SCROLL_VERTICAL_ENABLED;
  mapped_memory_->state_bits.store(state_, std::memory_order_relaxed);
}

void IpcServer::setAutoScrollOffset(int64_t horizontal, int64_t vertical) noexcept
{
  const int16_t clamped_horizontal = static_cast<int16_t>(
      std::clamp<int64_t>(horizontal, std::numeric_limits<int16_t>::min(), std::numeric_limits<int16_t>::max()));
  const int16_t clamped_vertical = static_cast<int16_t>(
      std::clamp<int64_t>(vertical, std::numeric_limits<int16_t>::min(), std::numeric_limits<int16_t>::max()));
  const uint32_t packed = packAutoScrollOffset(clamped_horizontal, clamped_vertical);
  mapped_memory_->auto_scroll_offset.store(packed, std::memory_order_relaxed);
}

void IpcServer::setSpeed(double speed, bool positive, bool horizontal) noexcept
{
  uint32_t clamped_speed = static_cast<uint32_t>(std::clamp(speed, 0.0, 65535.0));

  state_ &= ~(0xFFFF0000u | IPC_STATE_HORIZONTAL | IPC_STATE_DIRECTION);

  if (horizontal)
    state_ |= IPC_STATE_HORIZONTAL;

  if (positive)
    state_ |= IPC_STATE_DIRECTION;

  state_ |= (clamped_speed << IPC_STATE_SPEED_SHIFT);
  mapped_memory_->state_bits.store(state_, std::memory_order_relaxed);
}

void IpcServer::resetMotionState() noexcept
{
  state_ &= ~(0xFFFF0000u | IPC_STATE_HORIZONTAL | IPC_STATE_DIRECTION | IPC_STATE_DRAG_VIEW | IPC_STATE_FREE_SPIN |
              IPC_STATE_AUTO_SCROLL);
  mapped_memory_->state_bits.store(state_, std::memory_order_relaxed);
  mapped_memory_->auto_scroll_offset.store(0, std::memory_order_relaxed);
}

bool IpcServer::checkBrakeRequest() noexcept
{
  const uint32_t token = brake_token_.load(std::memory_order_relaxed);
  if (token != seen_brake_token_)
  {
    seen_brake_token_ = token;
    return true;
  }
  return false;
}

uint32_t IpcServer::requestedProfileId() const noexcept
{
  return requested_profile_.load(std::memory_order_relaxed);
}

void IpcServer::setActiveProfileId(uint32_t id) noexcept
{
  assert(mapped_memory_);
  mapped_memory_->active_profile_id.store(id, std::memory_order_relaxed);
}

}  // namespace smooth_scroll