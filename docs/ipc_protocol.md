# Smooth Scroll Linux - IPC Protocol (v4)

## 1. Overview

The `smooth-scroll-linux` daemon serves every client through one **authenticated control
socket**. Clients read the daemon state from a **shared-memory state block** whose file
descriptor the daemon hands to them over that socket, and they send control operations
(brake, profile switch) as validated messages. The protocol is lock-free on the data path
and relies exclusively on C++11 atomic operations (`std::atomic`) plus fixed-size socket
messages.

- **Runtime directory:** `/run/smooth-scroll` (the service unit's `RuntimeDirectory=`).
  `SMOOTH_SCROLL_RUNTIME_DIR` overrides it for manual runs and tests.
- **Control socket:** `<runtime dir>/control.sock`, `AF_UNIX`, mode `0666`.
- **State segment:** `<runtime dir>/state.shm`, mode `0600`, regular file, owned by the
  daemon user. The daemon is its only writer; no other path reaches it.
- **Transport:** `AF_UNIX` `SOCK_STREAM` with fixed-size messages. Message boundaries come
  from the fixed sizes, not the socket type: GJS (GNOME Shell) cannot create `SOCK_SEQPACKET`
  sockets through its introspected GIO bindings, and every message below is a single
  fixed-size unit, so read-exactly/write-all framing preserves the semantics on any client.
- **Version:** protocol `4`; the state block's `magic_version` is `0x53530004`.
- **Canonical C++ Header:** `include/smooth_scroll/ipc_protocol.h`

Why not the historical world-writable `/dev/shm` segment: an unauthenticated, world-writable
file lets any local user forge daemon state, plant a segment before the daemon starts, and
hides behind a PID that writable memory cannot vouch for. The socket replaces all three: the
kernel provides peer credentials, the daemon owns the segment outright, and liveness is the
connection itself.

## 2. Transport and Endpoints

The listener thread accepts connections, reads `SO_PEERCRED` (`pid`, `uid`, `gid`) for every
connection, applies the authorization policy (section 7), and services requests. At most 64
connections are held; a client that stops reading is dropped instead of blocking the loop.

Clients keep one persistent connection. A connection that fails any exchange is closed, and
the next operation reconnects. Connect and read timeouts are the client's choice; a healthy
daemon answers in microseconds.

## 3. Message Format

All messages are fixed-size, little-endian `uint32` fields. A request always draws exactly
one response, and one connection processes one request at a time.

```cpp
struct alignas(4) IpcMessage
{
    uint32_t type;
    uint32_t arg0;   // response status / error code; request payload below
    uint32_t arg1;
    uint32_t arg2;
};
```

Requests (16 bytes):

| Type | Name | Fields | Response |
| ---- | ---- | ------ | -------- |
| `0x01` | `HELLO` | `arg0` = client `IPC_PROTOCOL_VERSION` | `READY` or `ERROR` + close |
| `0x02` | `GET_STATE` | — | `STATE` |
| `0x03` | `BRAKE` | — | `ACK` |
| `0x04` | `SET_PROFILE` | `arg0` = profile ID | `ACK` |
| `0x05` | `ATTACH` | — | `ACK` plus one `SCM_RIGHTS` descriptor |

Responses (16 bytes, `STATE` carries 32 more):

| Type | Name | Fields |
| ---- | ---- | ------ |
| `0x81` | `READY` | `arg0` = status (`0`), `arg1` = protocol version, `arg2` = daemon PID (informational) |
| `0x82` | `STATE` | header, then the 32-byte state block (48 bytes total) |
| `0x83` | `ACK` | `arg0` = status (`0`: the request was recorded) |
| `0x8F` | `ERROR` | `arg0` = `IPC_ERR_VERSION` (1), `IPC_ERR_MESSAGE` (2), or `IPC_ERR_INTERNAL` (3) |

`HELLO` must be the first message on a connection; anything else is answered with `ERROR`
(`IPC_ERR_MESSAGE`) and the connection is closed. A `HELLO` whose version is not `4` is
answered with `ERROR` (`IPC_ERR_VERSION`) and the connection is closed. `SET_PROFILE`
records the request; the daemon applies it when the session is eligible (section 4.5).
`ATTACH` answers with `ACK` and passes a **read-only** descriptor of the state segment in
the same `sendmsg`; the descriptor is a capability, so a client that passes it onward
delegates read access to the state block.

## 4. State Block (32 Bytes)

The structure is unchanged from v3 and stays exactly 32 bytes, 32-bit aligned:

```cpp
struct alignas(32) SmoothScrollIPC {
    std::atomic<uint32_t> magic_version;      // [0x00]
    std::atomic<uint32_t> daemon_pid;         // [0x04]
    std::atomic<uint32_t> state_bits;         // [0x08]
    std::atomic<uint32_t> scroll_id;          // [0x0C] reserved, always 0
    std::atomic<uint32_t> requested_profile_id; // [0x10]
    std::atomic<uint32_t> auto_scroll_offset; // [0x14]
    std::atomic<uint32_t> active_profile_id;  // [0x18]
    std::atomic<uint32_t> reserved;           // [0x1C]
};
```

The daemon writes every field; `GET_STATE` returns the block and `ATTACH` lets a client map
it read-only for high-frequency sampling. `scroll_id` is reserved in v4: braking is the
`BRAKE` message, never a segment write.

### 4.1 `magic_version` (Offset: 0x00)

- **Purpose:** Protocol validation and versioning.
- **High 16-bits:** Magic Number, strictly `0x5353` (ASCII: 'S', 'S').
- **Low 16-bits:** Protocol Version, currently `0x0004`.
- **Expected Value:** `0x53530004`.
- **Client Behavior:** The `READY` handshake already fixes the version; a state block whose
  magic does not match means the client is looking at a foreign or stale mapping and must
  discard it.

### 4.2 `daemon_pid` (Offset: 0x04)

The PID of the serving daemon, **informational only** — used to notice daemon restarts and
to label the UI. Liveness is the connection: a closed or broken socket means no daemon, and
a PID in this block is never proof of daemon identity. The daemon clears it to `0` during an
orderly shutdown.

### 4.3 `state_bits` (Offset: 0x08)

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

The daemon publishes these configuration bits during initialization and every profile switch.

### 4.4 `auto_scroll_offset` (Offset: 0x14)

Publishes the two-dimensional virtual pointer displacement used by Auto Scroll; both
components are delivered in one atomic 32-bit snapshot.

- **Bits 0-15:** Signed 16-bit horizontal offset. Positive values point right.
- **Bits 16-31:** Signed 16-bit vertical offset. Positive values point down.
- **Axis filtering:** A component disabled by the configured Auto Scroll axis mode is always zero.
- **Range:** Each component is clamped to `[-32768, 32767]` for transport.
- **Lifecycle:** Zero on entry, changes with consumed pointer movement, survives a
  held-to-latched transition, returns to zero when a held gesture is re-anchored, and is
  cleared on exit.

### 4.5 `requested_profile_id` / `active_profile_id` (Offsets: 0x10 / 0x18)

`SET_PROFILE` records a persistent unsigned target profile ID; the daemon mirrors it into
`requested_profile_id` and never clears it after applying. Zero selects the default profile.
The latest request replaces any earlier pending request. Requesting the active ID does not
reset motion. Unknown IDs leave the active profile unchanged: the session validates the ID
against the configured profile count before applying, so a request from any client can never
index outside the profile set.

Switching waits until Free Spin, Drag View and all Auto Scroll states have ended, and every
key in the union of all profile passthrough bindings is released. Ordinary inertia is stopped
on switching. Requests are checked on input/tick wakeups; an idle daemon need not confirm
immediately. `ACK` confirms the record, not the application; `active_profile_id` is written
only by the daemon when the switch lands. Use `requested != active` to observe a pending or
rejected target.

Profile IDs are zero-based configuration positions. By convention profile 1 is
compatibility passthrough; desktop indicators use its actual activation. The daemon applies
its configured options without special-casing that ID.

## 5. Lifecycle and Health

**Client side.** Treat a missing, unreadable, or too-short segment path, a refused or closed
connection, a failed exchange, or `daemon_pid == 0` identically: no daemon is serving. Reconnect
lazily before the next operation. Never infer liveness from `daemon_pid` alone.

**Daemon side.**

- The service's `RuntimeDirectory=` creates and removes `/run/smooth-scroll` with the service
  lifetime; nothing persists in `/dev/shm` anymore.
- At startup the daemon refuses to run when another daemon already answers on the socket, then
  replaces stale socket and segment files left by a crash — recovery never depends on the
  previous process having cleaned up.
- The segment is created exclusively with mode `0600`, and every field including
  `magic_version` is initialized **before** the listener accepts a connection; `READY` is only
  sent after the handshake.
- An orderly shutdown clears `daemon_pid`, stops the listener, and removes both files. A
  `SIGKILL` or crash leaves the files behind; the next start replaces them, and descriptors
  already passed to clients die with the daemon.

## 6. Authentication and Authorization

Every accepted connection is checked against `SO_PEERCRED` before it is served, and the
credentials (`uid`, `gid`, `pid`) are logged at debug level. The default policy admits any
local credential: the root service must reach desktop-session clients running as the logged-in
user, so a same-user rule would break the installed service. The check is the single point
where a stricter allow-list policy would be introduced without touching the wire format.

The segment descriptor passed by `ATTACH` is read-only, so an authorized client cannot
corrupt the state block; control operations are messages the daemon validates (section 4.5),
never writes. Passing the descriptor is a capability transfer — a client that forwards it
delegates read access — which is why it is never writable.

## 7. Reference Clients

- `extensions/cli` — header-only blocking client (`IpcClient`) plus `ss-status`, `ss-stop`,
  `ss-profile`.
- `extensions/kde` — the KWin effect's client: lazy connection, `GET_STATE` per tick,
  `BRAKE`/`SET_PROFILE` messages, 100 ms exchange cap.
- `extensions/gnome` — the GNOME Shell extension's client over GJS/GIO; builds whose GJS
  lacks Unix-socket bindings detect that once and treat the daemon as offline.
- `extensions/kde-setting` — the live scroll pane attaches with `ATTACH` and maps the
  read-only descriptor; `SMOOTH_SCROLL_SHM` redirects it to a fixture file for tests.

## 8. Concurrency Guidelines

- **No Locks:** Do not attempt to use mutexes or semaphores.
- **Memory Ordering:** Both the Daemon and the UI should default to using `std::memory_order_relaxed` for reads and writes. The slight (nanosecond) latency in cache coherency is perfectly acceptable for UI rendering and asynchronous control, and omitting memory barriers maximizes overall system throughput.
- **Snapshots:** `GET_STATE` and a read-only mapping return per-field atomics, not a
  transactional snapshot; a mixed-generation read is acceptable and clients must tolerate it.