// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <smooth_scroll/ipc_protocol.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>

namespace smooth_scroll
{

// Serves the daemon state and control operations over the authenticated Unix-socket protocol.
// A listener thread accepts client connections, verifies their kernel-provided credentials,
// and services requests from the shared protocol header. Brake and profile requests land in
// atomics that the input session consumes; the state block itself stays single-owner.
class IpcServer
{
public:
  // An empty runtime directory selects SMOOTH_SCROLL_RUNTIME_DIR or the service default.
  explicit IpcServer(std::string_view runtime_dir = std::string_view{});

  ~IpcServer();

  IpcServer(const IpcServer&) = delete;
  IpcServer& operator=(const IpcServer&) = delete;

  bool initialize();

  void setConnected() noexcept;
  [[nodiscard]] bool directMode() const noexcept
  {
    return (state_ & IPC_STATE_DIRECT_MODE) != 0;
  }
  void setDirectModeConnected() noexcept;

  void setDisconnected() noexcept;

  void setKeyboardPassthrough(bool passthrough) noexcept;

  void setDragView(bool drag_view) noexcept;

  void setFreeSpin(bool free_spin) noexcept;

  void setAutoScroll(bool auto_scroll) noexcept;

  void setAutoScrollAxes(bool horizontal_enabled, bool vertical_enabled) noexcept;

  void setAutoScrollOffset(int64_t horizontal, int64_t vertical) noexcept;

  void setSpeed(double speed, bool positive, bool horizontal) noexcept;

  void resetMotionState() noexcept;

  [[nodiscard]] bool checkBrakeRequest() noexcept;

  [[nodiscard]] uint32_t requestedProfileId() const noexcept;
  void setActiveProfileId(uint32_t id) noexcept;

private:
  void cleanup() noexcept;

  bool resolveRuntimeDir();
  bool probeLiveListener() const;
  bool createSegment();
  bool openListener();
  void runListenerLoop();
  bool serviceClient(int fd, bool& hello_done);

  // Single authorization point for connected peers. The default policy admits any local
  // credential: the root service must reach desktop-session clients, so a same-user check
  // would break the installed service. Credentials are captured per connection for logging
  // and this function is where a stricter allow-list policy would be introduced.
  [[nodiscard]] bool authorizePeer(uint32_t uid, uint32_t gid, int pid) const;

  std::string runtime_dir_;
  std::string socket_path_;
  std::string segment_path_;

  int segment_fd_{ -1 };
  int segment_read_fd_{ -1 };
  int listener_fd_{ -1 };
  int shutdown_fd_{ -1 };
  bool segment_owned_{ false };
  bool socket_owned_{ false };
  SmoothScrollIPC* mapped_memory_{ nullptr };

  std::atomic_bool stopping_{ false };
  std::thread listener_thread_;

  std::atomic<uint32_t> brake_token_{ 0 };
  std::atomic<uint32_t> requested_profile_{ 0 };

  uint32_t state_{ 0 };
  uint32_t seen_brake_token_{ 0 };
};

}  // namespace smooth_scroll