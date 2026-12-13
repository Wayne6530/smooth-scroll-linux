# Security

This document records the security posture of the Smooth Scroll Linux components on Linux:
the root daemon, its systemd service, the authenticated IPC channel, the CLI clients, and the
KDE configuration helper. The IPC wire format itself is specified in [ipc_protocol.md](ipc_protocol.md).

## Trust boundaries

- The daemon runs as root. It needs `/dev/uinput` for its virtual mouse and read access to the
  `/dev/input/event*` nodes; neither is available to an unprivileged user.
- Desktop clients (the GNOME and KDE extensions, the CLI tools) run as the logged-in user and
  reach the daemon only through its authenticated control socket. They never need elevated
  privileges.
- The system configuration `/etc/smooth-scroll/smooth-scroll.toml` is root-owned. Only the KDE
  configuration helper may replace it, and only after validating the new content.

## Service sandbox

`debian/smooth-scroll.service` confines the daemon without changing its behavior:

| Directive | Effect |
| --------- | ------ |
| `NoNewPrivileges=yes` | The daemon never gains privileges through execve or setuid transitions. |
| `ProtectSystem=strict` | The whole hierarchy is read-only except the API filesystems; the daemon only reads `/etc/smooth-scroll` and `/usr`. |
| `ProtectHome=yes` | User directories stay out of reach of a compromised daemon. |
| `ProtectKernelTunables=yes`, `ProtectKernelModules=yes`, `ProtectControlGroups=yes` | Kernel interfaces, module loading, and cgroups are read-only or blocked. |
| `RuntimeDirectory=smooth-scroll` + `ReadWritePaths=/run/smooth-scroll` | The IPC runtime directory is created for the service lifetime, removed when the service stops, and stays writable under the strict hierarchy. |
| `PrivateTmp=yes` | A private `/tmp` and `/var/tmp`; the daemon uses neither. |
| `RestrictAddressFamilies=AF_UNIX AF_NETLINK` | Only the socket families the daemon uses: netlink for the udev monitor. |
| `UMask=0077` | Any file the daemon might create in the future starts private; the IPC segment sets its own mode explicitly. |

`CapabilityBoundingSet` and `SystemCallFilter` are deliberately not set. Input device nodes
vary in ownership and group layout across distributions, and the daemon issues ioctls that are
easy to omit from a seccomp allowlist by mistake; both need per-distribution testing before
they can be tightened without risking the service.

## Authenticated IPC channel

The v4 protocol (see [ipc_protocol.md](ipc_protocol.md)) replaces the historical
world-writable `/dev/shm` segment with an authenticated control socket plus a
daemon-owned state block:

- Every connection is checked against kernel-provided `SO_PEERCRED` credentials before it is
  served, the credentials are logged, and the connection count is bounded; a stalled client is
  dropped instead of blocking the loop. The default policy admits any local credential because
  the root service must reach desktop-session clients; `authorizePeer` is the single point to
  tighten.
- The state segment lives in the service runtime directory with mode `0600` and is written only
  by the daemon. Clients receive it as a read-only descriptor over `SCM_RIGHTS`, so no client
  can corrupt the state block, and control operations (brake, profile switch) are validated
  messages, never segment writes.
- A reachable listener rejects a second daemon before any file is touched; stale socket and
  segment files from a crash are replaced at startup, so recovery never depends on the previous
  process cleaning up; an orderly shutdown removes both files and `RuntimeDirectory=` removes
  the directory with the service.
- All segment metadata, including `magic_version`, is initialized before the listener accepts,
  and `READY` only follows a version-checked `HELLO`.
- Profile IDs are validated against the configured profile count before applying, and no
  message content is ever interpreted as a pointer or length.
- Liveness is the connection. The `daemon_pid` field is informational only; no client uses it
  as proof of daemon identity.

Builds whose GJS lacks Unix-socket bindings cannot open the control socket; the GNOME extension
detects that once, warns, and treats the daemon as offline through its normal invalid-snapshot
path instead of failing.

## Build hardening

The daemon and the CLI tools are built with `-fstack-protector-strong`, `-fPIE` with `-pie`,
full RELRO (`-Wl,-z,relro -Wl,-z,now`), and `_FORTIFY_SOURCE=2` in every optimized build type.
The toml++ dependency is pinned to a tagged release and fetched shallowly.

## Configuration helper

`extensions/kde-setting` ships `smooth-scroll-config-helper`, which is not setuid and is only
ever started through `pkexec`:

- the source file must be regular, opened with `O_NOFOLLOW`, owned by the invoking user
  (`PKEXEC_UID`), and within the size cap;
- the content must parse as TOML, carry `@config_version`, and pass the device-filter checks;
- a custom `--target` is rejected for every pkexec invocation and for root runs without the
  explicit testing override, so the helper can only write the installed configuration under
  PolicyKit;
- the write is atomic, preserves the existing file permissions, and keeps a `.bak` copy.

The module ships an application-specific PolicyKit action
(`com.smooth-scroll.config-helper`) annotated with the installed helper path, so `pkexec`
authorizes the helper through that rule — administrator authentication in an active session,
denied for any and inactive ones — instead of the generic `org.freedesktop.policykit.exec`
default.

## Residual risks

- The IPC policy admits any local credential by default, so any user with a local account can
  read the state block and send brake and profile requests. The impact is limited to scroll
  behavior because the daemon validates every message and the segment is read-only to clients,
  and every connection is attributable through its logged credentials; tightening the policy is
  a one-function change when a deployment needs it.
- A client that forwards its received segment descriptor delegates read access to the state
  block. The descriptor is read-only, so the delegation cannot corrupt state.
- If the shipped PolicyKit action is removed or overridden by local rules, `pkexec` falls back
  to the distribution's generic authorization for the helper.

## Future candidates

- Add `SystemCallFilter=@system-service` and revisit `CapabilityBoundingSet` after verifying
  them on the supported distributions.
- Evaluate running the daemon as an unprivileged user with `input`/`uinput` group membership;
  that is an architectural change, not a hardening patch.