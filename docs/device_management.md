# Device management and Session lifecycle

## Discovery and hotplug

Subscribe to udev before the first device scan and keep the subscription across the handoff to the active
Session. Otherwise, a device plugged in between scanning and monitoring can go unnoticed until the next
hotplug. Keep discovery off the real-time input loop. All discovery waits must wake on shutdown.

A single compatible mouse is selected immediately. With several candidates, the daemon waits for the first
one to emit relative input (`EV_REL`). Adding a relevant mouse or keyboard triggers a fresh selection, even
if the previous mouse is still connected. The debounce interval groups related event nodes from a composite
device into one rescan. Disconnecting the active mouse ends the Session. Disconnecting a keyboard clears
its contribution to keyboard state while scrolling continues.

## Device filtering

The same filter applies during discovery and hotplug, including to keyboards used for shortcuts. Match
devices before opening their event nodes so excluded devices do not require read permission. Recheck the
opened device because the node may have changed since discovery. Always exclude the daemon's virtual mouse
to prevent it from consuming its own output.

Within a rule, every specified field must match. Across rules, any match is sufficient. The [Web Configurator](https://wayne6530.github.io/smooth-scroll-linux/config.html#device) converts Linux input device listings into selectable rules with exact names and IDs.
The [Device section of the configuration template](../config/smooth-scroll.toml) shows the modes and rule formats.

## Mode changes and restarts

The daemon starts in profile mode and retains the selected mode across mouse replacement. Before grabbing
the mouse, drain queued input and wait for all mouse keys to be up. When releasing the grab for direct mode
or a hotplug restart, finish pending output and wait for held mouse keys to be released. This keeps forwarded
presses paired with their releases. Unread input at the direct-mode transition can still be lost.

A graceful restart reuses the virtual mouse if it supports the next mouse's capabilities. After device loss
or a fatal error, discard the virtual mouse. Its last forwarded event may have been a press, and reusing it
could leave a key held.

## Remapped mouse buttons

Keyboard braking and passthrough bindings work whether a mouse reports a remapped key on its mouse node or
on a separate keyboard interface. Pointer buttons (`BTN_MOUSE` through `BTN_TASK`) retain mouse-button
semantics on either node. Separate keyboard nodes are observed without grabbing or forwarding their input.
The direct-mode toggle must come from a selected node other than the active mouse, which can be a separate
keyboard interface on the same physical mouse.
