// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "ipc_client.h"

#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <utility>

namespace SmoothScrollKWin
{

namespace
{

// Upper bound on any single exchange. A healthy daemon answers in microseconds; the
// timeout only fires when the daemon is stopped or wedged, and keeps the compositor
// from blocking on a sick one.
constexpr int kIoTimeoutMs = 100;

}  // namespace

IpcClient::IpcClient(std::string socket_path) : m_socketPath(std::move(socket_path))
{
}

IpcClient::~IpcClient()
{
  close();
}

bool IpcClient::connect()
{
  if (m_fd != -1)
    return true;

  m_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (m_fd == -1)
    return false;

  const timeval timeout{ kIoTimeoutMs / 1000, (kIoTimeoutMs % 1000) * 1000 };
  setsockopt(m_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(m_fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

  struct sockaddr_un address {};
  address.sun_family = AF_UNIX;
  if (m_socketPath.size() >= sizeof(address.sun_path))
  {
    close();
    return false;
  }
  std::memcpy(address.sun_path, m_socketPath.c_str(), m_socketPath.size() + 1);
  if (::connect(m_fd, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) != 0)
  {
    close();
    return false;
  }

  const smooth_scroll::IpcMessage hello{ smooth_scroll::IPC_MSG_HELLO, smooth_scroll::IPC_PROTOCOL_VERSION, 0, 0 };
  smooth_scroll::IpcMessage response{};
  if (!roundTrip(hello, &response, sizeof(response)) || response.type != smooth_scroll::IPC_MSG_READY)
  {
    close();
    return false;
  }
  return true;
}

bool IpcClient::ensureConnected()
{
  return m_fd != -1 || connect();
}

bool IpcClient::roundTrip(const smooth_scroll::IpcMessage& request, void* response, std::size_t size)
{
  const auto* out = reinterpret_cast<const unsigned char*>(&request);
  auto* buffer = reinterpret_cast<unsigned char*>(response);
  std::size_t sent = 0;
  std::size_t received = 0;
  while (sent < sizeof(request))
  {
    const ssize_t result = ::send(m_fd, out + sent, sizeof(request) - sent, MSG_NOSIGNAL);
    if (result > 0)
    {
      sent += static_cast<std::size_t>(result);
      continue;
    }
    if (result == -1 && errno == EINTR)
      continue;
    return false;
  }
  while (received < size)
  {
    const ssize_t result = ::recv(m_fd, buffer + received, size - received, 0);
    if (result > 0)
    {
      received += static_cast<std::size_t>(result);
      continue;
    }
    if (result == -1 && errno == EINTR)
      continue;
    return false;
  }
  return true;
}

IpcSnapshot IpcClient::readSnapshot()
{
  if (!ensureConnected())
    return invalidSnapshot();

  struct alignas(4) StateResponse
  {
    smooth_scroll::IpcMessage header;
    uint32_t words[8];
  } response{};

  if (!roundTrip({ smooth_scroll::IPC_MSG_GET_STATE, 0, 0, 0 }, &response, sizeof(response)) ||
      response.header.type != smooth_scroll::IPC_MSG_STATE ||
      response.words[0] != smooth_scroll::IPC_MAGIC_VERSION_EXPECTED)
  {
    close();
    return invalidSnapshot();
  }

  IpcSnapshot snapshot;
  snapshot.valid = true;
  snapshot.pid = response.words[1];
  snapshot.scrollId = response.words[3];
  snapshot.requestedProfileId = response.words[4];
  snapshot.activeProfileId = response.words[6];

  const uint32_t stateBits = response.words[2];
  snapshot.directMode = (stateBits & smooth_scroll::IPC_STATE_DIRECT_MODE) != 0;
  snapshot.connected = (stateBits & smooth_scroll::IPC_STATE_CONNECTED) != 0;
  snapshot.keyboardPassthrough = (stateBits & smooth_scroll::IPC_STATE_KEYBOARD_PASSTHROUGH) != 0;
  snapshot.dragView = (stateBits & smooth_scroll::IPC_STATE_DRAG_VIEW) != 0;
  snapshot.freeSpin = (stateBits & smooth_scroll::IPC_STATE_FREE_SPIN) != 0;
  snapshot.autoScroll = (stateBits & smooth_scroll::IPC_STATE_AUTO_SCROLL) != 0;
  snapshot.autoScrollHorizontalEnabled = (stateBits & smooth_scroll::IPC_STATE_AUTO_SCROLL_HORIZONTAL_ENABLED) != 0;
  snapshot.autoScrollVerticalEnabled = (stateBits & smooth_scroll::IPC_STATE_AUTO_SCROLL_VERTICAL_ENABLED) != 0;
  snapshot.autoScrollOffsetX = smooth_scroll::autoScrollHorizontalOffset(response.words[5]);
  snapshot.autoScrollOffsetY = smooth_scroll::autoScrollVerticalOffset(response.words[5]);
  snapshot.horizontal = (stateBits & smooth_scroll::IPC_STATE_HORIZONTAL) != 0;
  snapshot.positive = (stateBits & smooth_scroll::IPC_STATE_DIRECTION) != 0;
  snapshot.speed = stateBits >> smooth_scroll::IPC_STATE_SPEED_SHIFT;
  return snapshot;
}

bool IpcClient::requestStop(const IpcSnapshot&)
{
  // The brake is a message now; the old segment-side scroll ID counter is gone.
  if (!ensureConnected())
    return false;

  smooth_scroll::IpcMessage response{};
  if (!roundTrip({ smooth_scroll::IPC_MSG_BRAKE, 0, 0, 0 }, &response, sizeof(response)) ||
      response.type != smooth_scroll::IPC_MSG_ACK || response.arg0 != 0)
  {
    close();
    return false;
  }
  return true;
}

bool IpcClient::setRequestedProfile(uint32_t id)
{
  if (!ensureConnected())
    return false;

  smooth_scroll::IpcMessage response{};
  if (!roundTrip({ smooth_scroll::IPC_MSG_SET_PROFILE, id, 0, 0 }, &response, sizeof(response)) ||
      response.type != smooth_scroll::IPC_MSG_ACK || response.arg0 != 0)
  {
    close();
    return false;
  }
  return true;
}

void IpcClient::close()
{
  if (m_fd != -1)
  {
    ::close(m_fd);
    m_fd = -1;
  }
}

IpcSnapshot IpcClient::invalidSnapshot()
{
  return {};
}

}  // namespace SmoothScrollKWin