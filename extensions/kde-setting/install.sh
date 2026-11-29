#!/usr/bin/env bash
set -euo pipefail

SCRIPT_PATH="$(readlink -f -- "${BASH_SOURCE[0]}")"
SCRIPT_DIR="$(cd -- "$(dirname -- "$SCRIPT_PATH")" && pwd)"
REPO_ROOT="$(cd -- "$SCRIPT_DIR/../.." && pwd)"
KDE_SETTING_DIR="$SCRIPT_DIR"
BUILD_DIR="$REPO_ROOT/build/kde-setting-install"
BUILD_TYPE="Release"
INSTALL_PREFIX="/usr"
DRY_RUN=0

INSTALL_PKGS=()
PLASMA_VERSION=""
OS_NAME="Linux"
OS_ID=""
OS_LIKE=""
PKG_MGR=""
cmake_version=""
cxx_ok=0
deps_ok=0

usage() {
  cat <<'EOF'
Usage: install.sh [--dry-run] [-h|--help]

Build and install the Smooth Scroll KDE Plasma 6 System Settings module.

Options:
  --dry-run   Detect the environment and print the commands that would run,
              without calling sudo or changing the system.
  -h, --help  Show this help and exit.

The script checks for a KDE Plasma 6 session, installs only the missing build
dependencies with the distribution package manager, configures and builds in
build/kde-setting-install, and installs the KCM and helper into /usr.

Run it as your normal desktop user, not as root. It uses sudo only to install
distribution packages and to run cmake --install. It does not install, start,
or restart the smooth-scroll daemon.
EOF
}

log() {
  printf '\n==> %s\n' "$*"
}

info() {
  printf '    %s\n' "$*"
}

warn() {
  printf 'warning: %s\n' "$*" >&2
}

die() {
  printf 'error: %s\n' "$*" >&2
  exit 1
}

print_command() {
  printf '[dry-run]'
  printf ' %q' "$@"
  printf '\n'
}

run_sudo() {
  if (( DRY_RUN )); then
    printf '[dry-run] sudo'
    printf ' %q' "$@"
    printf '\n'
  else
    sudo "$@"
  fi
}

version_ge() {
  local have="$1"
  local want="$2"
  local first
  first="$(printf '%s\n%s\n' "$want" "$have" | sort -V | sed -n '1p')"
  [[ "$first" == "$want" ]]
}

check_qt_version() {
  local qt_version=""
  if command -v qtpaths6 >/dev/null 2>&1; then
    qt_version="$(qtpaths6 --qt-version 2>/dev/null | sed -n '1p')"
  elif command -v qmake6 >/dev/null 2>&1; then
    qt_version="$(qmake6 -query QT_VERSION 2>/dev/null | sed -n '1p')"
  fi
  if [[ -n "$qt_version" ]] && ! version_ge "$qt_version" "6.5"; then
    die "Qt $qt_version is too old; Qt 6.5 or newer is required. Install a newer Qt 6 for $OS_NAME."
  fi
}

get_plasma_version() {
  local bin
  local out=""
  bin="$(command -v plasmashell || true)"
  if [[ -z "$bin" && -x /usr/bin/plasmashell ]]; then
    bin="/usr/bin/plasmashell"
  fi
  if [[ -z "$bin" ]]; then
    return 0
  fi

  if [[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]]; then
    out="$("$bin" --version 2>/dev/null | awk '/^plasmashell /{print $2; exit}' || true)"
  fi
  if [[ -z "$out" ]]; then
    out="$(QT_QPA_PLATFORM=minimal "$bin" --version 2>/dev/null | awk '/^plasmashell /{print $2; exit}' || true)"
  fi
  printf '%s\n' "$out"
}

detect_desktop() {
  local xdg="${XDG_CURRENT_DESKTOP:-}"
  local session="${DESKTOP_SESSION:-}"
  local full="${KDE_FULL_SESSION:-}"
  local xdg_lc="${xdg,,}"
  local session_lc="${session,,}"
  local full_lc="${full,,}"
  local kde_signal=0
  local plasmashell_uid="${SUDO_UID:-$EUID}"

  if [[ "$xdg_lc" == *kde* || "$xdg_lc" == *plasma* || "$session_lc" == *kde* || "$session_lc" == *plasma* || "$full_lc" == "true" || "$full_lc" == "1" ]]; then
    kde_signal=1
  fi

  if (( ! kde_signal )); then
    if [[ -n "$xdg" || -n "$session" ]]; then
      die "current desktop is not KDE Plasma (XDG_CURRENT_DESKTOP='${xdg:-<unset>}', DESKTOP_SESSION='${session:-<unset>}'). Run this installer from a KDE Plasma 6 session."
    fi

    if command -v pgrep >/dev/null 2>&1; then
      if ! pgrep -u "$plasmashell_uid" -x plasmashell >/dev/null 2>&1; then
        die "KDE Plasma session not detected: desktop environment variables are unset and no plasmashell process was found for the current user. Run this installer from a KDE Plasma 6 session."
      fi
    elif ! pidof plasmashell >/dev/null 2>&1; then
      die "KDE Plasma session not detected: desktop environment variables are unset and no plasmashell process was found. Run this installer from a KDE Plasma 6 session."
    fi

    info "KDE Plasma session inferred from a running plasmashell process."
  fi

  PLASMA_VERSION="$(get_plasma_version)"
  if [[ -z "$PLASMA_VERSION" ]]; then
    die "could not determine the Plasma version from plasmashell. Run this installer from a KDE Plasma 6 session."
  fi

  local major="${PLASMA_VERSION%%.*}"
  if [[ "$major" != "6" ]]; then
    die "detected KDE Plasma $PLASMA_VERSION; this module requires KDE Plasma 6. Plasma 5 is not supported."
  fi

  log "Desktop: KDE Plasma $PLASMA_VERSION"
}

detect_distro() {
  OS_NAME="Linux"
  OS_ID=""
  OS_LIKE=""

  if [[ -r /etc/os-release ]]; then
    # shellcheck disable=SC1091
    . /etc/os-release
    OS_NAME="${PRETTY_NAME:-${NAME:-Linux}}"
    OS_ID="${ID:-}"
    OS_LIKE="${ID_LIKE:-}"
  fi

  PKG_MGR=""
  local -a tokens=()
  read -r -a tokens <<< "$OS_ID $OS_LIKE" || true
  local token
  for token in "${tokens[@]}"; do
    case "$token" in
      debian|ubuntu|linuxmint|pop)
        PKG_MGR="apt"
        break
        ;;
      fedora|rhel|centos|rocky|almalinux)
        PKG_MGR="dnf"
        break
        ;;
      arch|manjaro|endeavouros)
        PKG_MGR="pacman"
        break
        ;;
      opensuse*|suse|sles)
        PKG_MGR="zypper"
        break
        ;;
    esac
  done

  if [[ -z "$PKG_MGR" ]]; then
    die "unsupported distribution: $OS_NAME. Supported package managers are apt (Debian/Ubuntu), dnf (Fedora/RHEL), pacman (Arch), and zypper (openSUSE). Install CMake 3.20+, a C++17 compiler with make, extra-cmake-modules, Qt 6.5+ development files (Core, Gui, Widgets, DBus, Test), KF6 development files (CoreAddons, I18n, KCMUtils, WidgetsAddons), gettext (msgfmt), git, pkexec, and sudo manually, then rerun."
  fi

  local cmd=""
  case "$PKG_MGR" in
    apt) cmd="apt-get" ;;
    dnf) cmd="dnf" ;;
    pacman) cmd="pacman" ;;
    zypper) cmd="zypper" ;;
  esac
  if ! command -v "$cmd" >/dev/null 2>&1; then
    die "detected $PKG_MGR distribution, but $cmd is not installed."
  fi

  log "Distribution: $OS_NAME"
  log "Package manager: $PKG_MGR"
}

pkg_installed() {
  local pkg="$1"
  case "$PKG_MGR" in
    apt)
      local status
      status="$(dpkg-query -W -f='${Status}' "$pkg" 2>/dev/null || true)"
      [[ "$status" == *"ok installed"* ]]
      ;;
    dnf|zypper)
      if command -v rpm >/dev/null 2>&1; then
        rpm -q --whatprovides "$pkg" >/dev/null 2>&1 || rpm -q "$pkg" >/dev/null 2>&1
      else
        return 1
      fi
      ;;
    pacman)
      pacman -Q "$pkg" >/dev/null 2>&1
      ;;
    *)
      return 1
      ;;
  esac
}

qt_packages() {
  case "$PKG_MGR" in
    apt)
      printf '%s\n' qt6-base-dev
      ;;
    dnf|zypper)
      printf '%s\n' 'cmake(Qt6Core)' 'cmake(Qt6Gui)' 'cmake(Qt6Widgets)' 'cmake(Qt6DBus)' 'cmake(Qt6Test)'
      ;;
    pacman)
      printf '%s\n' qt6-base
      ;;
  esac
}

kf6_packages() {
  case "$PKG_MGR" in
    apt)
      printf '%s\n' libkf6coreaddons-dev libkf6i18n-dev libkf6kcmutils-dev libkf6widgetsaddons-dev
      ;;
    dnf|zypper)
      printf '%s\n' 'cmake(KF6CoreAddons)' 'cmake(KF6I18n)' 'cmake(KF6KCMUtils)' 'cmake(KF6WidgetsAddons)'
      ;;
    pacman)
      printf '%s\n' kcoreaddons ki18n kcmutils kwidgetsaddons
      ;;
  esac
}

add_pkg() {
  local pkg
  local i
  local found
  for pkg in "$@"; do
    [[ -n "$pkg" ]] || continue
    if pkg_installed "$pkg"; then
      continue
    fi
    found=0
    for ((i = 0; i < ${#INSTALL_PKGS[@]}; i++)); do
      if [[ "${INSTALL_PKGS[i]}" == "$pkg" ]]; then
        found=1
        break
      fi
    done
    if (( ! found )); then
      INSTALL_PKGS+=("$pkg")
    fi
  done
}

add_build_packages() {
  case "$PKG_MGR" in
    apt)
      add_pkg build-essential
      ;;
    dnf|zypper)
      add_pkg gcc-c++ make
      ;;
    pacman)
      add_pkg gcc make
      ;;
  esac
}

check_compiler() {
  cxx_ok=0
  if command -v c++ >/dev/null 2>&1; then
    if printf 'int main(void) { return 0; }\n' | c++ -std=c++17 -x c++ -fsyntax-only - >/dev/null 2>&1; then
      cxx_ok=1
    fi
  fi
}

check_base_tools() {
  if command -v cmake >/dev/null 2>&1; then
    cmake_version="$(LC_ALL=C cmake --version 2>/dev/null | awk 'NR==1 {print $3}')"
    if [[ -z "$cmake_version" ]]; then
      die "could not determine the CMake version. Reinstall CMake and try again."
    fi
    if ! version_ge "$cmake_version" "3.20"; then
      die "CMake $cmake_version is too old; version 3.20 or newer is required. Install a newer CMake for $OS_NAME."
    fi
  else
    add_pkg cmake
  fi

  check_qt_version
  check_compiler
  if (( ! cxx_ok )); then
    add_build_packages
  fi
  if ! command -v make >/dev/null 2>&1; then
    add_build_packages
  fi

  if ! command -v msgfmt >/dev/null 2>&1; then
    case "$PKG_MGR" in
      apt|dnf|pacman)
        add_pkg gettext
        ;;
      zypper)
        add_pkg gettext-tools
        ;;
    esac
  fi

  if ! command -v git >/dev/null 2>&1; then
    add_pkg git
  fi

  if ! command -v pkexec >/dev/null 2>&1; then
    case "$PKG_MGR" in
      apt)
        add_pkg pkexec
        ;;
      dnf|pacman|zypper)
        add_pkg polkit
        ;;
    esac
  fi
}

dep_probe() {
  local verbose="${1:-0}"
  local dir
  local log
  local rc
  dir="$(mktemp -d "${TMPDIR:-/tmp}/smooth-scroll-depcheck.XXXXXX")" || return 1
  cat >"$dir/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.20)
project(smooth_scroll_depcheck LANGUAGES CXX)
find_package(ECM REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} ${ECM_MODULE_PATH})
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets DBus Test)
find_package(KF6 REQUIRED COMPONENTS CoreAddons I18n KCMUtils WidgetsAddons)
message(STATUS "smooth-scroll dependencies OK")
CMAKE

  log="$dir/cmake.log"
  if cmake -S "$dir" -B "$dir/build" >"$log" 2>&1; then
    rc=0
  else
    rc=$?
  fi

  if (( rc != 0 && verbose )); then
    printf 'CMake dependency probe failed:\n' >&2
    sed 's/^/  /' "$log" >&2
  fi

  rm -rf -- "$dir"
  return "$rc"
}

check_dependencies() {
  check_base_tools

  deps_ok=0
  if command -v cmake >/dev/null 2>&1 && (( cxx_ok )); then
    if dep_probe 0; then
      deps_ok=1
    fi
  fi

  if (( ! deps_ok )); then
    add_pkg extra-cmake-modules

    local -a pkgs=()
    mapfile -t pkgs < <(qt_packages)
    if ((${#pkgs[@]})); then
      add_pkg "${pkgs[@]}"
    fi

    pkgs=()
    mapfile -t pkgs < <(kf6_packages)
    if ((${#pkgs[@]})); then
      add_pkg "${pkgs[@]}"
    fi
  fi
}

install_packages() {
  case "$PKG_MGR" in
    apt)
      run_sudo apt-get update || die "failed to refresh apt package lists"
      run_sudo apt-get install -y "${INSTALL_PKGS[@]}" || die "failed to install build dependencies"
      ;;
    dnf)
      run_sudo dnf install -y "${INSTALL_PKGS[@]}" || die "failed to install build dependencies"
      ;;
    pacman)
      run_sudo pacman -S --needed --noconfirm "${INSTALL_PKGS[@]}" || die "failed to install build dependencies"
      ;;
    zypper)
      run_sudo zypper --non-interactive install "${INSTALL_PKGS[@]}" || die "failed to install build dependencies"
      ;;
  esac
}

verify_base_tools() {
  if ! command -v cmake >/dev/null 2>&1; then
    die "cmake is still not installed."
  fi
  cmake_version="$(LC_ALL=C cmake --version 2>/dev/null | awk 'NR==1 {print $3}')"
  if [[ -z "$cmake_version" ]] || ! version_ge "$cmake_version" "3.20"; then
    die "CMake 3.20 or newer is required; found '${cmake_version:-unknown}'."
  fi

  check_compiler
  if (( ! cxx_ok )); then
    die "a working C++17 compiler is still not available. Install a C++17 compiler and retry."
  fi

  if ! command -v make >/dev/null 2>&1; then
    die "make is still not installed."
  fi
  if ! command -v msgfmt >/dev/null 2>&1; then
    die "msgfmt from gettext is still not installed."
  fi
  if ! command -v git >/dev/null 2>&1; then
    die "git is still not installed; CMake needs it to fetch toml++."
  fi
  if ! command -v pkexec >/dev/null 2>&1; then
    die "pkexec is still not installed; the KCM needs PolicyKit to write the system configuration."
  fi
  if ! command -v sudo >/dev/null 2>&1; then
    die "sudo is required to install the KCM into $INSTALL_PREFIX."
  fi

  check_qt_version

  if ! dep_probe 1; then
    die "required CMake packages are missing or too old (Qt 6.5+ and KF6 are required); see the probe output above."
  fi
}

build_and_install() {
  log "Configuring the build in $BUILD_DIR"
  mkdir -p "$(dirname -- "$BUILD_DIR")"
  if ! cmake -S "$KDE_SETTING_DIR" -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" \
    -DBUILD_TESTING=OFF; then
    die "CMake configuration failed."
  fi

  log "Building"
  if ! cmake --build "$BUILD_DIR" --parallel; then
    die "build failed."
  fi

  log "Installing into $INSTALL_PREFIX (sudo required)"
  if ! sudo cmake --install "$BUILD_DIR"; then
    die "installation failed."
  fi
}

verify_install() {
  local rel="plasma/kcms/systemsettings/kcm_smooth_scroll.so"
  local manifest="$BUILD_DIR/install_manifest.txt"
  local path=""
  local line

  if [[ -f "$manifest" ]]; then
    while IFS= read -r line; do
      case "$line" in
        */"$rel")
          path="$line"
          break
          ;;
      esac
    done <"$manifest"
  fi

  if [[ -z "$path" ]]; then
    path="$(find /usr/lib /usr/lib64 /usr/local/lib -type f -path "*/$rel" -print -quit 2>/dev/null || true)"
  fi

  if [[ -z "$path" || ! -f "$path" ]]; then
    die "installation completed, but $rel was not found under $INSTALL_PREFIX. Check the install output."
  fi

  KCM_PATH="$path"
  log "Installed KCM: $KCM_PATH"
  printf '\nOpen System Settings -> Mouse & Touchpad -> Smooth Scroll, or run:\n'
  printf '  kcmshell6 kcm_smooth_scroll\n'
  if ! command -v kcmshell6 >/dev/null 2>&1; then
    warn "kcmshell6 was not found in PATH; open the module from System Settings instead."
  fi
}

main() {
  while (($# > 0)); do
    case "$1" in
      -h|--help)
        usage
        exit 0
        ;;
      --dry-run)
        DRY_RUN=1
        ;;
      *)
        die "unknown option: $1 (try --help)"
        ;;
    esac
    shift
  done

  if (( EUID == 0 )); then
    if (( ! DRY_RUN )); then
      die "do not run this script as root. Run it as your normal desktop user; it uses sudo only for package installation and cmake --install."
    fi
    warn "running as root with --dry-run; no system changes will be made."
  fi

  if [[ ! -f "$KDE_SETTING_DIR/CMakeLists.txt" ]]; then
    die "cannot find extensions/kde-setting/CMakeLists.txt at $KDE_SETTING_DIR"
  fi

  log "Smooth Scroll KDE Plasma 6 settings installer"
  info "Repository: $REPO_ROOT"

  detect_desktop
  detect_distro

  log "Checking build dependencies"
  check_dependencies

  if ((${#INSTALL_PKGS[@]} > 0)); then
    log "Missing build dependencies"
    info "${INSTALL_PKGS[*]}"
  else
    log "All required build dependencies are already installed"
  fi

  if (( ! deps_ok )) && ((${#INSTALL_PKGS[@]} == 0)); then
    dep_probe 1 || die "required CMake packages are missing or too old (Qt 6.5+ and KF6 are required); see the probe output above."
  fi

  if ((${#INSTALL_PKGS[@]} > 0)); then
    if ! command -v sudo >/dev/null 2>&1; then
      if (( DRY_RUN )); then
        warn "sudo is not installed; the printed package-install command cannot run."
      else
        die "sudo is required to install build dependencies."
      fi
    fi
    install_packages
  fi

  if (( DRY_RUN )); then
    log "Dry run: no packages were installed and no build was performed"
    print_command mkdir -p "$(dirname -- "$BUILD_DIR")"
    print_command cmake -S "$KDE_SETTING_DIR" -B "$BUILD_DIR" \
      -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
      -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" \
      -DBUILD_TESTING=OFF
    print_command cmake --build "$BUILD_DIR" --parallel
    print_command sudo cmake --install "$BUILD_DIR"
    print_command kcmshell6 kcm_smooth_scroll
    exit 0
  fi

  verify_base_tools
  build_and_install
  verify_install
}

main "$@"
