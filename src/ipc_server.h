// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <smooth_scroll/ipc_protocol.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace smooth_scroll
{

class IpcServer
{
public:
  explicit IpcServer(std::string_view shm_name = IPC_SHM_NAME);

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

  // The segment is world-writable by design so desktop clients running as another user can
  // reach the daemon. Only a regular segment owned by this effective user may be reused;
  // anything else is replaced when permitted and rejected otherwise.
  enum class ExistingSegment
  {
    Owned,
    Removed,
    Foreign,
  };

  bool acquireSegment();
  ExistingSegment classifyExistingSegment();

  std::string shm_name_;
  int shm_fd_{ -1 };
  SmoothScrollIPC* mapped_memory_{ nullptr };

  uint32_t state_{ 0 };
  uint32_t scroll_id_{ 0 };
};

}  // namespace smooth_scroll
