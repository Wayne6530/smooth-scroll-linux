# Smooth Scroll Linux - Shared Memory IPC Protocol (v3)

## 1. Overview

The `smooth-scroll-linux` daemon communicates with external UI or CLI tools via a POSIX Shared Memory segment. This protocol uses a strict, lock-free (mutex-free) design, relying exclusively on C++11 atomic operations (`std::atomic`) to ensure high-performance, zero-latency state synchronization without disrupting the daemon's input event loop.

- **Shared Memory Name:** `/smooth_scroll_shm` (Typically mapped to `/dev/shm/smooth_scroll_shm`)
- **Total Size:** 32 Bytes
- **Endianness:** Host Endianness (Typically Little-Endian)
- **Segment Ownership:** The daemon creates the segment exclusively and reuses an existing segment only when it is a regular file owned by the daemon's user. `/dev/shm` is sticky, so the daemon replaces a segment planted by another local user at startup when it may remove it, and fails to start otherwise. Clients must treat a missing or unreadable segment exactly like `daemon_pid == 0`: no daemon is running.
- **Canonical C++ Header:** `include/smooth_scroll/ipc_protocol.h`

## 2. Memory Layout

The memory structure is strictly 32-bit (4-byte) aligned. All concurrent read/write operations to this memory block **MUST** use 32-bit atomic instructions.

```cpp
#include <cstdint>
#include <atomic>

// Ensure the struct is exactly 32 bytes and aligned to the cache line boundary
struct alignas(32) SmoothScrollIPC {
    // [0x00] Header
    std::atomic<uint32_t> magic_version; 
    
    // [0x04] Daemon Lifecycle
    std::atomic<uint32_t> daemon_pid;    
    
    // [0x08] Status (Daemon -> UI)
    std::atomic<uint32_t> state_bits;    
    
    // [0x0C] Control: Scroll ID (UI -> Daemon)
    std::atomic<uint32_t> scroll_id;     
    
    // [0x10] Control: Requested Profile ID (UI -> Daemon)
    std::atomic<uint32_t> requested_profile_id;
    
    // [0x14] Status: packed signed Auto Scroll offsets (Daemon -> UI)
    std::atomic<uint32_t> auto_scroll_offset;

    // [0x18] Actual profile selected by the daemon
    std::atomic<uint32_t> active_profile_id;
    // [0x1C] Reserved
    std::atomic<uint32_t> reserved;
};

static_assert(sizeof(SmoothScrollIPC) == 32, "IPC struct size mismatch");
```

## 3. Field Definitions

### 3.1 `magic_version` (Offset: 0x00)

- **Purpose:** Protocol validation and versioning.
- **High 16-bits:** Magic Number, strictly `0x5353` (ASCII: 'S', 'S').
- **Low 16-bits:** Protocol Version, currently `0x0003`.
- **Expected Value:** `0x53530003`.
- **Client Behavior:** Upon mapping the shared memory, clients must verify this field. If it does not match, the daemon is either initializing or running an incompatible version, and the client must not proceed. Clients that map the segment must also confirm the backing file is at least 32 bytes before mapping; mapping a shorter file can raise `SIGBUS` on first access.

### 3.2 `daemon_pid` (Offset: 0x04)

- **Purpose:** Tracks the operating system PID of the active daemon. Used for zero-overhead health monitoring.
- **Daemon Behavior:** Writes its PID upon successful initialization. Writes `0` during a graceful shutdown (`SIGINT`/`SIGTERM`).

### 3.3 `state_bits` (Offset: 0x08)

- **Purpose:** Real-time daemon state broadcast. Compressed into a single 32-bit bitfield.
- **Bit Layout:**
  - `Bit 0`: **Connected** (1 = Mouse device acquired, 0 = Lost/Searching)
  - `Bit 1`: **KeyboardPassthrough** (1 = a configured keyboard passthrough key is held)
  - `Bit 2`: **DragView** (1 = Drag View mode active)
  - `Bit 3`: **FreeSpin** (1 = Free Spin mode active)
  - `Bit 4`: **Horizontal** (ordinary scrolling only; 1 = horizontal, 0 = vertical)
  - `Bit 5`: **Direction** (ordinary scrolling only; 1 = positive/up/right, 0 = negative/down/left)
  - `Bit 6`: **AutoScroll** (1 = Auto Scroll owns the pointer, including while paused)
  - `Bit 7`: **AutoScrollHorizontalEnabled** (1 = the configured Auto Scroll mode enables the horizontal axis)
  - `Bit 8`: **AutoScrollVerticalEnabled** (1 = the configured Auto Scroll mode enables the vertical axis)
  - `Bit 9`: **DirectMode** (direct mode selected; retained across device disconnects until the daemon exits)
  - `Bits 10-15`: *Reserved*
  - `Bits 16-31`: **Speed** (unsigned 16-bit ordinary continuous-scroll speed; zero while Auto Scroll is active)

The Auto Scroll axis bits form these modes:

| Horizontal | Vertical | Mode |
| --- | --- | --- |
| 0 | 1 | Vertical only |
| 1 | 0 | Horizontal only |
| 1 | 1 | Omnidirectional |

The daemon publishes these configuration bits during initialization and every profile switch. They remain valid whether Auto Scroll is active or inactive, allowing clients to prepare the correct visualization before activation.

### 3.4 `scroll_id` (Offset: 0x0C)

- **Purpose:** Asynchronous brake trigger (UI writes, Daemon reads).
- **Interaction:** To brake scrolling from the UI, the client increments this ID or writes a randomized `uint32_t`. For ordinary inertia this stops motion. For Auto Scroll it re-anchors a held gesture, or exits the mode when it is latched hands-free.

### 3.5 `requested_profile_id` (Offset: 0x10)

Clients write a persistent unsigned target profile ID. Zero selects the default
profile. The latest request replaces any earlier pending request. Requesting the
active ID does not reset motion. Unknown IDs leave the active profile unchanged.
The daemon never clears the request after applying it.

Switching waits until Free Spin, Drag View and all Auto Scroll states have ended,
and every key in the union of all profile passthrough bindings is released.
Ordinary inertia is stopped on switching. Input synchronization must finish first.
Requests are checked on input/tick wakeups; an idle daemon need not confirm
immediately. Writing shared memory does not wake the event loop.
The daemon checks before each normal mouse event and generated tick. The current
event completes under that selection; changes caused by it are visible to the
next event. `SYN_REPORT` commits output and settles accumulated pointer movement,
but does not freeze profile selection for the whole frame. Sync recovery is
handled separately.

Profile IDs are zero-based configuration positions. By convention profile 1 is
compatibility passthrough; desktop indicators use its actual activation. The
daemon applies its configured options without special-casing that ID.

### 3.6 `auto_scroll_offset` (Offset: 0x14)

- **Purpose:** Publishes the two-dimensional virtual pointer displacement used by Auto Scroll. Both components are delivered in one atomic 32-bit snapshot.
- **Bits 0-15:** Signed 16-bit horizontal offset. Positive values point right.
- **Bits 16-31:** Signed 16-bit vertical offset. Positive values point down.
- **Axis filtering:** A component disabled by the configured Auto Scroll axis mode is always zero.
- **Range:** Each component is clamped to `[-32768, 32767]` for transport. The daemon retains its wider internal value.
- **Lifecycle:** The value is zero on entry, changes with consumed pointer movement, survives a held-to-latched transition, returns to zero when a held gesture is re-anchored, and is cleared on exit.

The daemon converts each offset component to scroll speed using the configured Auto Scroll curve. Clients should use the offset vector directly for visualization rather than interpreting the ordinary `Speed`, `Horizontal`, or `Direction` fields.

### 3.7 `active_profile_id` (Offset: 0x18)

`active_profile_id` is written only by the daemon. Use it with `connected` to
interpret whether a profile is currently in use. `requested != active` means the
target has not been satisfied; it can also mean an unknown target, not just waiting.
Fields are separate atomics, not a transactional snapshot.

## 4. Lifecycle & Health Monitoring

To provide a robust user experience, external clients (UI) must monitor the daemon's health without polling at high frequencies. Clients must implement the following two-tier monitoring strategy:

### Step 1: Handling Graceful Exits

The daemon guarantees that it will write `0` to `daemon_pid` upon a clean exit (e.g., standard service stop). The UI should periodically check if `ipc->daemon_pid.load() == 0` to immediately detect a clean shutdown. The segment itself remains after a clean exit with the cleared `daemon_pid`; a segment that is missing or too small to map carries the same meaning as `daemon_pid == 0`.

### Step 2: Handling Unexpected Crashes (Heartbeat)

If the daemon is killed forcefully (`kill -9`) or crashes (Segfault), `daemon_pid` will remain $> 0$. The UI must detect the death of the process entity.

**Primary Method (Linux 5.3+ via `pidfd`):**
This is the recommended, zero-overhead approach. The UI requests a file descriptor for the daemon's PID and adds it to its native event loop (e.g., `epoll`, Qt, GLib).

```c
int pid = ipc->daemon_pid.load(std::memory_order_relaxed);
if (pid > 0) {
    // Obtain a file descriptor for the process
    int pfd = syscall(SYS_pidfd_open, pid, 0);
    // Add 'pfd' to your UI's event loop. 
    // It will become readable the exact microsecond the daemon terminates.
}
```

**Fallback Method (Legacy via `kill`):**
If `pidfd_open` is unavailable, the UI should use a low-frequency timer (e.g., 1 Hz / once per second) to ping the process.

```c
int pid = ipc->daemon_pid.load(std::memory_order_relaxed);
if (pid > 0) {
    if (kill(pid, 0) == -1 && errno == ESRCH) {
        // Process no longer exists (crashed)
        handle_daemon_offline();
    }
}
```

## 5. Concurrency Guidelines

- **No Locks:** Do not attempt to use mutexes or semaphores.
- **Memory Ordering:** Both the Daemon and the UI should default to using `std::memory_order_relaxed` for reads and writes. The slight (nanosecond) latency in cache coherency is perfectly acceptable for UI rendering and asynchronous control, and omitting memory barriers maximizes overall system throughput.
