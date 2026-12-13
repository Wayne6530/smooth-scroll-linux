// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace smooth_scroll
{

// The daemon publishes its 32-byte state block through shared memory. The block is
// daemon-written only: clients receive the file descriptor over the authenticated control
// socket and map it read-only, so its fields stay single-owner atomic snapshots.
struct alignas(32) SmoothScrollIPC
{
  std::atomic<uint32_t> magic_version;
  std::atomic<uint32_t> daemon_pid;
  std::atomic<uint32_t> state_bits;
  std::atomic<uint32_t> scroll_id;
  std::atomic<uint32_t> requested_profile_id;
  std::atomic<uint32_t> auto_scroll_offset;
  std::atomic<uint32_t> active_profile_id;
  std::atomic<uint32_t> reserved;
};

static_assert(sizeof(SmoothScrollIPC) == 32, "IPC struct size must be exactly 32 bytes");
static_assert(offsetof(SmoothScrollIPC, requested_profile_id) == 0x10,
              "Profile request must remain at IPC offset "
              "0x10");
static_assert(offsetof(SmoothScrollIPC, auto_scroll_offset) == 0x14,
              "Auto Scroll offset must remain at IPC offset 0x14");

static_assert(offsetof(SmoothScrollIPC, active_profile_id) == 0x18);

inline constexpr uint32_t IPC_PROTOCOL_VERSION = 4;
inline constexpr uint32_t IPC_MAGIC_VERSION_EXPECTED = 0x53530000u | IPC_PROTOCOL_VERSION;

// The daemon serves every client through one authenticated control socket inside its systemd
// runtime directory. SMOOTH_SCROLL_RUNTIME_DIR overrides the directory for manual runs and
// tests; the service unit provides RuntimeDirectory=smooth-scroll.
inline constexpr const char* IPC_RUNTIME_DIR_DEFAULT = "/run/smooth-scroll";
inline constexpr const char* IPC_RUNTIME_DIR_ENV = "SMOOTH_SCROLL_RUNTIME_DIR";
inline constexpr const char* IPC_SOCKET_NAME = "control.sock";
inline constexpr const char* IPC_SEGMENT_NAME = "state.shm";

// Resolve the daemon runtime directory: the environment override, or the service default.
inline std::string ipc_runtime_dir()
{
  const char* override_dir = std::getenv(IPC_RUNTIME_DIR_ENV);
  std::string directory = (override_dir && *override_dir) ? override_dir : IPC_RUNTIME_DIR_DEFAULT;
  while (directory.size() > 1 && directory.back() == '/')
    directory.pop_back();
  return directory;
}

// Resolve the authenticated control socket path.
inline std::string ipc_socket_path()
{
  return ipc_runtime_dir() + "/" + IPC_SOCKET_NAME;
}

// Control messages are fixed-size in both directions; a request always draws exactly one
// response. IpcMessage is the shared header: in responses arg0 carries the status or error
// code, and the STATE response carries the 32-byte SmoothScrollIPC block immediately after
// the header.
struct alignas(4) IpcMessage
{
  uint32_t type;
  uint32_t arg0;
  uint32_t arg1;
  uint32_t arg2;
};

static_assert(sizeof(IpcMessage) == 16, "IPC control messages must be exactly 16 bytes");

// Client requests.
inline constexpr uint32_t IPC_MSG_HELLO = 1;        // arg0: client IPC_PROTOCOL_VERSION
inline constexpr uint32_t IPC_MSG_GET_STATE = 2;    // response: IPC_MSG_STATE
inline constexpr uint32_t IPC_MSG_BRAKE = 3;        // response: IPC_MSG_ACK
inline constexpr uint32_t IPC_MSG_SET_PROFILE = 4;  // arg0: profile ID; response: IPC_MSG_ACK
inline constexpr uint32_t IPC_MSG_ATTACH = 5;       // response: IPC_MSG_ACK plus a read-only segment descriptor

// Daemon responses. arg0 is the status or error code; READY carries the protocol version in
// arg1 and the daemon PID in arg2, which is informational only.
inline constexpr uint32_t IPC_MSG_READY = 0x81;
inline constexpr uint32_t IPC_MSG_STATE = 0x82;  // followed by the 32-byte state block
inline constexpr uint32_t IPC_MSG_ACK = 0x83;    // status 0: the request was recorded
inline constexpr uint32_t IPC_MSG_ERROR = 0x8F;  // status: IPC_ERR_*

// Response error codes.
inline constexpr uint32_t IPC_ERR_VERSION = 1;   // HELLO carried an unsupported protocol version
inline constexpr uint32_t IPC_ERR_MESSAGE = 2;   // malformed or out-of-order message
inline constexpr uint32_t IPC_ERR_INTERNAL = 3;  // the daemon could not service the request

inline constexpr uint32_t IPC_STATE_CONNECTED = 1u << 0;
inline constexpr uint32_t IPC_STATE_KEYBOARD_PASSTHROUGH = 1u << 1;
inline constexpr uint32_t IPC_STATE_DRAG_VIEW = 1u << 2;
inline constexpr uint32_t IPC_STATE_FREE_SPIN = 1u << 3;
inline constexpr uint32_t IPC_STATE_HORIZONTAL = 1u << 4;
inline constexpr uint32_t IPC_STATE_DIRECTION = 1u << 5;
inline constexpr uint32_t IPC_STATE_AUTO_SCROLL = 1u << 6;
inline constexpr uint32_t IPC_STATE_AUTO_SCROLL_HORIZONTAL_ENABLED = 1u << 7;
inline constexpr uint32_t IPC_STATE_AUTO_SCROLL_VERTICAL_ENABLED = 1u << 8;
inline constexpr uint32_t IPC_STATE_DIRECT_MODE = 1u << 9;
inline constexpr uint32_t IPC_STATE_SPEED_SHIFT = 16;

inline constexpr uint32_t packAutoScrollOffset(int16_t horizontal, int16_t vertical) noexcept
{
  return static_cast<uint16_t>(horizontal) | (static_cast<uint32_t>(static_cast<uint16_t>(vertical)) << 16);
}

inline constexpr int16_t decodeAutoScrollOffsetComponent(uint16_t value) noexcept
{
  return value <= 0x7FFFu ? static_cast<int16_t>(value) : static_cast<int16_t>(static_cast<int32_t>(value) - 0x10000);
}

inline constexpr int16_t autoScrollHorizontalOffset(uint32_t packed) noexcept
{
  return decodeAutoScrollOffsetComponent(static_cast<uint16_t>(packed));
}

inline constexpr int16_t autoScrollVerticalOffset(uint32_t packed) noexcept
{
  return decodeAutoScrollOffsetComponent(static_cast<uint16_t>(packed >> 16));
}

static_assert(autoScrollHorizontalOffset(packAutoScrollOffset(-123, 456)) == -123);
static_assert(autoScrollVerticalOffset(packAutoScrollOffset(-123, 456)) == 456);

}  // namespace smooth_scroll