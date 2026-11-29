# Smooth Scroll settings for KDE Plasma

**English** | [简体中文](README-zh.md)

A standalone KDE Plasma 6 System Settings module for the Smooth Scroll daemon.
It is independent of `extensions/kde`: it does not install a KWin effect and
does not require KWin development headers.

The module has two tabs:

- **Configuration** edits the annotated daemon configuration
  (`/etc/smooth-scroll/smooth-scroll.toml`) with a form generated from the
  `@label-*`, `@type`, `@unit`, `@group`, `@enum`, `@depends-on`, and
  `@disabled-when` comments in the file. Values are validated before they are
  written; comments, key order, and sections that are not editable are kept.
- **Service** shows the state of `smooth-scroll.service`, can start, stop, and
  restart it, and controls whether it starts automatically at boot.

The user interface is available in English and Simplified Chinese. Language
selection follows the normal Plasma/KDE locale settings.

## Requirements

- KDE Plasma 6 / Qt 6.5 or newer
- KF6 CoreAddons, I18n, KCMUtils, and WidgetsAddons development files
- CMake 3.20 or newer, Extra CMake Modules (ECM), a C++17 compiler,
  `msgfmt` from gettext, and `git`
- systemd, PolicyKit (`pkexec`), and `sudo`
- Network access on the first build, because CMake fetches toml++

On Debian/Ubuntu the development packages are typically:

```bash
sudo apt install build-essential cmake extra-cmake-modules gettext git \
  qt6-base-dev libkf6coreaddons-dev libkf6i18n-dev \
  libkf6kcmutils-dev libkf6widgetsaddons-dev pkexec
```

## Quick install

On Debian/Ubuntu, Fedora, Arch, or openSUSE, run the installer from
the repository root in a KDE Plasma 6 session:

```bash
./extensions/kde-setting/install.sh
```

Run it as your normal desktop user, not as root. The script refuses to
install as root, verifies that the current session is KDE Plasma 6,
detects the distribution and package manager, installs only the missing
dependencies, then configures `build/kde-setting-install`, builds
the module, and installs it into `/usr` with `sudo cmake --install`.

The script supports apt (Debian/Ubuntu), dnf (Fedora/RHEL), pacman
(Arch), and zypper (openSUSE). On unsupported distributions it exits
with the dependency list to install manually. It does not add
third-party repositories, upgrade the distribution, or install, start,
or restart the `smooth-scroll` daemon. It uses `sudo` only for package
installation and the final install step.

To check the environment and see the commands without changing the
system:

```bash
./extensions/kde-setting/install.sh --dry-run
```

`--dry-run` performs the desktop, distribution, and dependency checks,
prints the package and build commands it would run, and exits without
calling `sudo` or changing the system. Use `--help` for the full usage
text. If the current desktop is not KDE Plasma 6 (including Plasma 5),
the script reports what it detected on stderr and exits with a non-zero
status.

After installation, open
**System Settings → Mouse & Touchpad → Smooth Scroll**, or run
`kcmshell6 kcm_smooth_scroll`.

## Build and install

```bash
cmake -S extensions/kde-setting -B build/kde-setting \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/kde-setting --parallel
sudo cmake --install build/kde-setting
```

This installs:

- `kcm_smooth_scroll.so` into the Plasma 6 System Settings plugin directory
- `smooth-scroll-config-helper` into the KDE libexec directory
- the Simplified Chinese catalog into the KDE locale directory

The helper is not setuid. It is only started through `pkexec` when the
configuration file is not writable by the current user.

Open **System Settings → Mouse & Touchpad → Smooth Scroll** (Chinese: **系统设置 → 鼠标和触摸板 → 鼠标滚轮**), or run:

```bash
kcmshell6 kcm_smooth_scroll
```

The module can also be found by searching for “Smooth Scroll” in System
Settings.

## Configuration tab

![The Configuration tab: the accordion of daemon settings on the left and the Scroll report with speed and displacement charts on the right](docs/images/config-tab-en.png)

The tab mirrors the groups in the daemon configuration: Device, Scrolling,
Braking, Drag View, Auto Scroll, and Advanced, followed by one section for each
`[[profiles]]` entry. They are arranged as a single scrollable accordion.
Only **Scrolling** is expanded initially; click a header, or focus it and press
Space or Enter, to expand or collapse it. Profiles are editor-only here: the
daemon does not switch the active runtime profile. Keys that a profile repeats
from the top level are shown once, in their normal group. Fields whose metadata
has `@depends-on` or `@disabled-when` are disabled until their dependency is
satisfied. Bounded numeric fields pair a slider with a spin box; `@unit`
values appear next to the control, and each field's description is available
from the adjacent `?` button.

The **Scroll report** on the right simulates the current editor values for a
single wheel tick, a slow scroll, a fast scroll, or a multi-burst gesture. It
shows the total distance and duration, with the built-in defaults for
comparison, and speed-time and displacement-time charts. The current values are
solid and the defaults are dashed. The report follows unsaved edits, sliders,
**Reload**, and **Restore Defaults** immediately; **Default** always refers to
the built-in TOML, not the file on disk. Simulation covers the scroll path only;
drag-view, auto-scroll, and mouse braking are not modeled. At the minimum window
size the report is intentionally dense and may need scrolling.

Changes are collected locally and written when you click **Apply**. Saving:

1. validates every value in the form;
2. writes a temporary file and asks PolicyKit to run the helper as root;
3. validates the TOML and requires `@config_version` in the helper;
4. keeps the previous file as `smooth-scroll.toml.bak` and replaces the
   configuration atomically.

If the file does not exist yet, the module shows the built-in defaults and
**Apply** creates it. **Restore Defaults** only changes the form; it does not
write the file until you apply.

The daemon reads its configuration once when it starts. After applying changes,
open the **Service** tab and click **Restart** to make them take effect.

If PolicyKit authorization is denied or cancelled, the error is shown and the
form keeps its changes so you can retry.

## Service tab

![The Service tab: unit state, start, stop, and restart controls, the start-at-boot option, and the Service log](docs/images/service-tab-en.png)

The service tab displays one of these states:

- **Running**: `smooth-scroll.service` is active
- **Stopped**: the unit exists but is not running
- **Not installed**: the unit file could not be found
- **Permission denied**: PolicyKit or systemd refused the request
- **Unknown**: systemd or the system D-Bus could not be queried

**Start**, **Stop**, and **Restart** act on `smooth-scroll.service`.
Stopping asks for confirmation. **Start automatically at boot** maps to the
systemd unit-file state: enabling adds the unit to `graphical.target`, and
disabling asks for confirmation. Units whose file state is `static` or
`masked` cannot be enabled or disabled from the module.

The status refreshes every five seconds and whenever **Refresh** is clicked.

The **Service log** strip below the configuration note shows the last 80 journal
entries and refreshes every ten seconds. It appears only when the page has
enough room and hides automatically when the window is too small. If the
journal is not readable, the strip explains how to join the `systemd-journal`
group and sign in again.

## Tests

```bash
cmake -S extensions/kde-setting -B build/kde-setting -DBUILD_TESTING=ON
ctest --test-dir build/kde-setting --output-on-failure
```

The ten tests cover configuration parsing and editing, the accordion and live
report, simulation parity with the web configurator, chart/report behavior, the
helper’s validation and atomic write path, service-state mapping, and KCM
metadata. They do not start or stop the real service.

## Notes

- All visible strings use the `smooth-scroll-settings` translation domain.
  Field labels and descriptions come from the configuration file’s
  `@label-en`/`@label-zh` and `@desc-en`/`@desc-zh` annotations.
- The parser preserves comments and unknown keys, but only annotated fields are
  shown in the form.
- For local testing without root, point the module at a writable file:
  ```bash
  SMOOTH_SCROLL_CONFIG=/tmp/smooth-scroll.toml \
  SMOOTH_SCROLL_CONFIG_WRITER=direct kcmshell6 kcm_smooth_scroll
  ```
  This bypasses PolicyKit and should only be used with a test file.
