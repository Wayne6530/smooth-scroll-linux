#!/bin/bash
# GNOME 50 headless integration test. Never install into the user's active session.
set -euo pipefail
cd "$(dirname "$0")/.."
export SMOOTH_SCROLL_SOURCE_DIR="$PWD"
export SMOOTH_SCROLL_TEST_DIR
SMOOTH_SCROLL_TEST_DIR=$(mktemp -d /tmp/smooth-scroll-gnome.XXXXXX)
export XDG_CONFIG_HOME="$SMOOTH_SCROLL_TEST_DIR/config"
export XDG_DATA_HOME="$SMOOTH_SCROLL_TEST_DIR/data"
export XDG_CACHE_HOME="$SMOOTH_SCROLL_TEST_DIR/cache"
export XDG_RUNTIME_DIR="$SMOOTH_SCROLL_TEST_DIR/runtime"
export SMOOTH_SCROLL_RUNTIME_DIR="$XDG_RUNTIME_DIR"
export GSETTINGS_BACKEND=keyfile WAYLAND_DISPLAY=smooth-scroll-test
unset DISPLAY WAYLAND_SOCKET
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME/gnome-shell/extensions" "$XDG_DATA_HOME/applications" "$XDG_CACHE_HOME" "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
cp -r smooth-scroll@wayne6530 "$XDG_DATA_HOME/gnome-shell/extensions/"
# Only the temporary test copy exposes an Eval handle. Seed the state fixture served by
# the fake daemon below, so even a running real daemon cannot receive test
# profile/brake requests.
python3 - "$XDG_DATA_HOME/gnome-shell/extensions/smooth-scroll@wayne6530/extension.js" "$SMOOTH_SCROLL_TEST_DIR/ipc" <<'PY'
from pathlib import Path
import os, struct, sys
path = Path(sys.argv[1])
source = path.read_text()
source = source.replace('    enable() {', '''    enable() {
        global.context.unsafe_mode = true;
        global.smoothScrollTestExtension = this;
        global.smoothScrollTestClutter = Clutter;''')
path.write_text(source)
Path(sys.argv[2]).write_bytes(struct.pack('<8I', 0x53530004, os.getpid(), 1, 0, 0, 0, 0, 0))
PY
cat > "$XDG_DATA_HOME/applications/org.example.SmoothScrollFixture.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=Smooth Scroll Fixture
Exec=gjs
Icon=application-x-executable
DESKTOP
export GSETTINGS_SCHEMA_DIR="$XDG_DATA_HOME/gnome-shell/extensions/smooth-scroll@wayne6530/schemas"
glib-compile-schemas --strict "$GSETTINGS_SCHEMA_DIR"
# A fake daemon on the isolated control socket serves the state fixture to the
# extension. The test flips state bits inside the fixture and the daemon picks them
# up on the next GET_STATE, exactly like the daemon OSD flow expects.
python3 - "$SMOOTH_SCROLL_TEST_DIR/ipc" "$SMOOTH_SCROLL_RUNTIME_DIR/control.sock" > "$SMOOTH_SCROLL_TEST_DIR/fake-daemon.log" 2>&1 <<'PY' &
import os, socket, struct, sys, threading

state_path, sock_path = sys.argv[1], sys.argv[2]
PROTOCOL = 4
MAGIC = 0x53530004
HELLO, GET_STATE, BRAKE, SET_PROFILE = 1, 2, 3, 4
READY, STATE, ACK, ERROR = 0x81, 0x82, 0x83, 0x8F

def state_frame():
    try:
        with open(state_path, 'rb') as handle:
            block = handle.read(32)
    except OSError:
        block = b''
    if len(block) != 32:
        block = struct.pack('<8I', MAGIC, os.getpid(), 1, 0, 0, 0, 0, 0)
    return struct.pack('<4I', STATE, 0, 0, 0) + block

def serve(client):
    client.settimeout(60)
    buffer = b''
    while True:
        while len(buffer) < 16:
            try:
                chunk = client.recv(16 - len(buffer))
            except OSError:
                return
            if not chunk:
                return
            buffer += chunk
        message_type, _arg0 = struct.unpack('<2I', buffer[:8])
        buffer = buffer[16:]
        if message_type == HELLO:
            reply = struct.pack('<4I', READY, 0, PROTOCOL, os.getpid())
        elif message_type == GET_STATE:
            reply = state_frame()
        elif message_type in (BRAKE, SET_PROFILE):
            reply = struct.pack('<4I', ACK, 0, 0, 0)
        else:
            reply = struct.pack('<4I', ERROR, 2, 0, 0)
        try:
            client.sendall(reply)
        except OSError:
            return

def handle(client):
    serve(client)
    client.close()

try:
    os.unlink(sock_path)
except FileNotFoundError:
    pass
listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
listener.bind(sock_path)
os.chmod(sock_path, 0o666)
listener.listen(8)
while True:
    try:
        client, _ = listener.accept()
    except OSError:
        break
    threading.Thread(target=handle, args=(client,), daemon=True).start()
PY
fake_daemon_pid=$!
trap 'kill "$fake_daemon_pid" 2>/dev/null || true; wait "$fake_daemon_pid" 2>/dev/null || true' EXIT
for attempt in $(seq 1 40); do
    test -S "$SMOOTH_SCROLL_RUNTIME_DIR/control.sock" && break
    sleep 0.1
done
status=0
dbus-run-session -- bash -euo pipefail <<'SESSION' > "$SMOOTH_SCROLL_TEST_DIR/session.log" 2>&1 || status=$?
gsettings set org.gnome.shell enabled-extensions '["smooth-scroll@wayne6530"]'
gsettings set org.gnome.shell disable-user-extensions false
gsettings set org.gnome.desktop.interface enable-animations false
gsettings set org.gnome.desktop.session idle-delay 0
gnome-shell --headless --wayland --no-x11 --virtual-monitor 1280x800 --wayland-display smooth-scroll-test > "$SMOOTH_SCROLL_TEST_DIR/shell.log" 2>&1 &
shell_pid=$!
cleanup() {
    gnome-extensions disable smooth-scroll@wayne6530 || true
    kill "$shell_pid" 2>/dev/null || true
    wait "$shell_pid" || true
}
trap cleanup EXIT
ready=false
for attempt in $(seq 1 80); do
    if test -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" && gdbus call --session --dest org.gnome.Shell \
        --object-path /org/gnome/Shell/Extensions/SmoothScroll \
        --method org.gnome.Shell.Extensions.SmoothScroll.GetStatus >/dev/null 2>&1; then
        ready=true
        break
    fi
    sleep 0.25
done
if ! "$ready"; then
    cat "$SMOOTH_SCROLL_TEST_DIR/shell.log"
    exit 1
fi
gjs -m "$SMOOTH_SCROLL_SOURCE_DIR/tests/integration.js"
SESSION
if [ "$status" -eq 0 ]; then
    # A successful test must not hide runtime JS errors in the Shell process.
    if rg 'JS ERROR|Gjs-CRITICAL' "$SMOOTH_SCROLL_TEST_DIR/shell.log"; then
        status=1
    fi
fi
if [ "$status" -eq 0 ]; then
    rg 'passed\.' "$SMOOTH_SCROLL_TEST_DIR/session.log"
else
    cat "$SMOOTH_SCROLL_TEST_DIR/session.log" "$SMOOTH_SCROLL_TEST_DIR/shell.log"
fi
printf 'Integration artifacts: %s\n' "$SMOOTH_SCROLL_TEST_DIR"
exit "$status"
