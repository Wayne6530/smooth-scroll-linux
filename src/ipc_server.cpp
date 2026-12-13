// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "ipc_server.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstring>
#include <cerrno>

#include <spdlog/spdlog.h>

namespace smooth_scroll
{

namespace
{

// Retry bounded exclusive creations while another process races to re-claim the name between
// the removal of a foreign segment and the creation of the daemon's own segment.
constexpr int kSegmentAttempts = 3;

}  // namespace

IpcServer::IpcServer(std::string_view shm_name) : shm_name_(shm_name)
{
}

IpcServer::~IpcServer()
{
  cleanup();
}

bool IpcServer::acquireSegment()
{
  for (int attempt = 0; attempt < kSegmentAttempts; ++attempt)
  {
    shm_fd_ = shm_open(shm_name_.c_str(), O_RDWR | O_CREAT | O_EXCL, 0666);
    if (shm_fd_ != -1)
      return true;
    if (errno != EEXIST)
    {
      SPDLOG_ERROR("Failed to open shared memory '{}': {}", shm_name_, std::strerror(errno));
      return false;
    }

    switch (classifyExistingSegment())
    {
      case ExistingSegment::Owned:
        return true;
      case ExistingSegment::Removed:
        break;
      case ExistingSegment::Foreign:
        SPDLOG_ERROR("Shared memory '{}' is owned by another user; stop its owner or remove the segment before "
                     "starting the daemon",
                     shm_name_);
        return false;
    }
  }

  SPDLOG_ERROR("Failed to claim shared memory '{}': another process keeps re-creating it", shm_name_);
  return false;
}

IpcServer::ExistingSegment IpcServer::classifyExistingSegment()
{
  int fd = shm_open(shm_name_.c_str(), O_RDWR | O_CLOEXEC, 0);
  if (fd != -1)
  {
    struct stat info {};
    // Reuse keeps the existing inode so clients that stayed mapped across a daemon restart
    // continue to observe the fresh state.
    if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_uid == geteuid())
    {
      shm_fd_ = fd;
      return ExistingSegment::Owned;
    }
    close(fd);
  }

  // The name exists but is not a usable segment of this user: a non-regular file or one
  // planted by another local user would stay writable by its planter, so replace it. A sticky
  // /dev/shm only lets the owner or root remove a foreign segment.
  if (shm_unlink(shm_name_.c_str()) != 0)
  {
    if (errno == ENOENT)
      return ExistingSegment::Removed;
    return ExistingSegment::Foreign;
  }
  return ExistingSegment::Removed;
}

bool IpcServer::initialize()
{
  if (!acquireSegment())
    return false;

  if (fchmod(shm_fd_, 0666) == -1)
  {
    SPDLOG_ERROR("Failed to fchmod shared memory: {}", std::strerror(errno));
    close(shm_fd_);
    shm_fd_ = -1;
    return false;
  }

  if (ftruncate(shm_fd_, sizeof(SmoothScrollIPC)) == -1)
  {
    SPDLOG_ERROR("Failed to truncate shared memory: {}", std::strerror(errno));
    close(shm_fd_);
    shm_fd_ = -1;
    return false;
  }

  void* addr = mmap(nullptr, sizeof(SmoothScrollIPC), PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd_, 0);
  if (addr == MAP_FAILED)
  {
    SPDLOG_ERROR("Failed to mmap shared memory: {}", std::strerror(errno));
    close(shm_fd_);
    shm_fd_ = -1;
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

  scroll_id_ = 0;

  return true;
}

void IpcServer::cleanup() noexcept
{
  if (mapped_memory_)
  {
    mapped_memory_->daemon_pid.store(0, std::memory_order_relaxed);
    mapped_memory_->state_bits.store(0, std::memory_order_relaxed);
    mapped_memory_->auto_scroll_offset.store(0, std::memory_order_relaxed);

    munmap(mapped_memory_, sizeof(SmoothScrollIPC));
    mapped_memory_ = nullptr;
  }

  if (shm_fd_ != -1)
  {
    close(shm_fd_);
    shm_fd_ = -1;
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

[[nodiscard]] bool IpcServer::checkBrakeRequest() noexcept
{
  assert(mapped_memory_);

  uint32_t current_id = mapped_memory_->scroll_id.load(std::memory_order_relaxed);
  if (current_id != scroll_id_)
  {
    scroll_id_ = current_id;
    return true;
  }

  return false;
}

[[nodiscard]] uint32_t IpcServer::requestedProfileId() const noexcept
{
  assert(mapped_memory_);

  return mapped_memory_->requested_profile_id.load(std::memory_order_relaxed);
}

void IpcServer::setActiveProfileId(uint32_t id) noexcept
{
  mapped_memory_->active_profile_id.store(id, std::memory_order_relaxed);
}

}  // namespace smooth_scroll
