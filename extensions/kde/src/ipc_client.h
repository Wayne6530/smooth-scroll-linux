// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <smooth_scroll/ipc_protocol.h>

#include <cstdint>
#include <string>

namespace SmoothScrollKWin
{

struct IpcSnapshot
{
  bool valid = false;
  uint32_t pid = 0;
  uint32_t scrollId = 0;
  uint32_t requestedProfileId = 0;
  uint32_t activeProfileId = 0;
  bool directMode = false;
  bool connected = false;
  bool keyboardPassthrough = false;
  bool dragView = false;
  bool freeSpin = false;
  bool autoScroll = false;
  bool autoScrollHorizontalEnabled = false;
  bool autoScrollVerticalEnabled = false;
  int16_t autoScrollOffsetX = 0;
  int16_t autoScrollOffsetY = 0;
  bool horizontal = false;
  bool positive = false;
  uint32_t speed = 0;
};

// Client for the daemon's authenticated control socket. Connections are lazy and any
// failed exchange drops them, so a daemon restart is picked up by the next call. The
// daemon PID inside the state block is informational only; liveness is the connection
// itself, which the kernel maintains for the peer.
class IpcClient
{
public:
  explicit IpcClient(std::string socket_path = smooth_scroll::ipc_socket_path());
  ~IpcClient();

  IpcClient(const IpcClient&) = delete;
  IpcClient& operator=(const IpcClient&) = delete;

  IpcSnapshot readSnapshot();
  bool requestStop([[maybe_unused]] const IpcSnapshot& snapshot);
  bool setRequestedProfile(uint32_t id);
  void close();

private:
  bool connect();
  bool ensureConnected();
  bool roundTrip(const smooth_scroll::IpcMessage& request, void* response, std::size_t size);
  static IpcSnapshot invalidSnapshot();

  std::string m_socketPath;
  int m_fd = -1;
};

}  // namespace SmoothScrollKWin