import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';

import { Extension } from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {DEFAULT_CONFIG} from './settings.js';
import {profileId, profileForWindow} from './rules.js';
import {ConfigManager} from './settingsStore.js';
import {ShellBridge} from './shellBridge.js';

// Keep in sync with include/smooth_scroll/ipc_protocol.h.
const IPC_RUNTIME_ENV = 'SMOOTH_SCROLL_RUNTIME_DIR';
const IPC_DEFAULT_RUNTIME_DIR = '/run/smooth-scroll';
const IPC_SOCKET_NAME = 'control.sock';
const IPC_PROTOCOL_VERSION = 4;
const IPC_MAGIC = 0x53530004;
const MSG_HELLO = 1;
const MSG_GET_STATE = 2;
const MSG_BRAKE = 3;
const MSG_SET_PROFILE = 4;
const MSG_READY = 0x81;
const MSG_STATE = 0x82;
const MSG_ACK = 0x83;

function showDirectModeOsd(directMode) {
    const icon = Gio.Icon.new_for_string('input-mouse-symbolic');
    const label = directMode ? 'Direct mode on' : 'Direct mode off';
    if (Main.osdWindowManager.showAll)
        Main.osdWindowManager.showAll(icon, label, null);
    else
        Main.osdWindowManager.show(-1, icon, label, null);
}

function clamp(value, min, max) {
    return Math.max(min, Math.min(max, value));
}

function parseColor(color) {
    if (typeof color !== 'string')
        return { r: 0.31, g: 0.63, b: 1.0 };

    const longHex = color.match(/^#([0-9a-fA-F]{6})$/);
    if (longHex) {
        const value = parseInt(longHex[1], 16);
        return {
            r: ((value >> 16) & 0xff) / 255,
            g: ((value >> 8) & 0xff) / 255,
            b: (value & 0xff) / 255,
        };
    }

    const shortHex = color.match(/^#([0-9a-fA-F]{3})$/);
    if (shortHex) {
        const r = parseInt(shortHex[1][0] + shortHex[1][0], 16);
        const g = parseInt(shortHex[1][1] + shortHex[1][1], 16);
        const b = parseInt(shortHex[1][2] + shortHex[1][2], 16);
        return { r: r / 255, g: g / 255, b: b / 255 };
    }

    return { r: 0.31, g: 0.63, b: 1.0 };
}

function monotonicMillis() {
    return GLib.get_monotonic_time() / 1000;
}

const POINTER_CAPTURED_EVENT_TYPES = [
    Clutter.EventType.MOTION,
    Clutter.EventType.BUTTON_PRESS,
    Clutter.EventType.BUTTON_RELEASE,
    Clutter.EventType.SCROLL,
].filter(type => type !== undefined);

function eventType(event) {
    try {
        if (typeof event?.type === 'function')
            return event.type();

        if (typeof event?.get_type === 'function')
            return event.get_type();
    } catch (error) {
        return null;
    }

    return null;
}

function isPointerCapturedEvent(event) {
    return POINTER_CAPTURED_EVENT_TYPES.includes(eventType(event));
}

function ipcSocketPath() {
    const directory = GLib.getenv(IPC_RUNTIME_ENV) || IPC_DEFAULT_RUNTIME_DIR;
    return directory.replace(/\/+$/, '') + '/' + IPC_SOCKET_NAME;
}

class SmoothScrollIpcClient {
    constructor(socketPath = ipcSocketPath()) {
        this._path = socketPath;
        this._client = null;
        this._connection = null;
        this._input = null;
        this._output = null;
        this._warned = false;
    }

    close() {
        for (const stream of [this._input, this._output]) {
            if (stream) {
                try {
                    stream.close(null);
                } catch (error) {
                    // Close errors do not matter; the next poll reconnects.
                }
            }
        }
        if (this._connection) {
            try {
                this._connection.close(null);
            } catch (error) {
                // Same.
            }
        }
        this._client = null;
        this._connection = null;
        this._input = null;
        this._output = null;
    }

    readSnapshot() {
        if (!this._ensureConnected())
            return this._invalidSnapshot();

        try {
            this._writeMessage(MSG_GET_STATE);
            const response = this._readBytes(48);
            if (!response)
                throw new Error('The daemon closed the connection.');

            const view = new DataView(response.buffer, response.byteOffset, response.byteLength);
            if (view.getUint32(0, true) !== MSG_STATE)
                throw new Error('Unexpected state response.');
            if (view.getUint32(16, true) !== IPC_MAGIC)
                throw new Error('Incompatible daemon state block.');
            const pid = view.getUint32(20, true);
            if (pid === 0)
                throw new Error('The daemon is shutting down.');

            const stateBits = view.getUint32(24, true);
            return {
                valid: true,
                pid,
                directMode: (stateBits & (1 << 9)) !== 0,
                connected: (stateBits & (1 << 0)) !== 0,
                keyboardPassthrough: (stateBits & (1 << 1)) !== 0,
                dragView: (stateBits & (1 << 2)) !== 0,
                freeSpin: (stateBits & (1 << 3)) !== 0,
                autoScroll: (stateBits & (1 << 6)) !== 0,
                autoScrollHorizontalEnabled: (stateBits & (1 << 7)) !== 0,
                autoScrollVerticalEnabled: (stateBits & (1 << 8)) !== 0,
                autoScrollOffsetX: view.getInt16(36, true),
                autoScrollOffsetY: view.getInt16(38, true),
                speed: stateBits >>> 16,
                scrollId: view.getUint32(28, true),
                requestedProfileId: view.getUint32(32, true),
                activeProfileId: view.getUint32(40, true),
            };
        } catch (error) {
            this.close();
            return this._invalidSnapshot();
        }
    }

    requestStop(snapshot = null) {
        // BRAKE no longer consumes a segment-side scroll-ID counter.
        return this._request(MSG_BRAKE);
    }

    setRequestedProfile(id) {
        return this._request(MSG_SET_PROFILE, id);
    }

    _invalidSnapshot() {
        return {
            valid: false,
            pid: 0,
            connected: false,
            directMode: false,
            keyboardPassthrough: false,
            dragView: false,
            freeSpin: false,
            autoScroll: false,
            autoScrollHorizontalEnabled: false,
            autoScrollVerticalEnabled: false,
            autoScrollOffsetX: 0,
            autoScrollOffsetY: 0,
            speed: 0,
            scrollId: 0,
            requestedProfileId: 0,
            activeProfileId: 0,
        };
    }

    _ensureConnected() {
        if (this._connection)
            return true;
        this.close();

        if (typeof Gio.UnixSocketAddress !== 'function' || typeof Gio.SocketClient !== 'function') {
            if (!this._warned) {
                this._warned = true;
                console.warn('Smooth Scroll: this GNOME build cannot open Unix domain sockets; the daemon will appear offline.');
            }
            return false;
        }

        try {
            const address = this._makeAddress(this._path);
            if (!address)
                return false;

            const client = new Gio.SocketClient();
            client.timeout = 1000;
            const connection = client.connect(address, null);
            const socket = connection.get_socket();
            if (socket)
                socket.timeout = 250; // Best-effort cap on one exchange.

            this._client = client;
            this._connection = connection;
            this._input = connection.get_input_stream();
            this._output = connection.get_output_stream();

            this._writeMessage(MSG_HELLO, IPC_PROTOCOL_VERSION);
            const header = this._readBytes(16);
            if (!header)
                throw new Error('The daemon closed the connection.');
            if (new DataView(header.buffer, header.byteOffset, header.byteLength).getUint32(0, true) !== MSG_READY)
                throw new Error('The daemon did not confirm protocol v4.');
            return true;
        } catch (error) {
            this.close();
            return false;
        }
    }

    _makeAddress(path) {
        try {
            return new Gio.UnixSocketAddress({ path });
        } catch (error) {
            // Fall back to the factory form where the properties are not constructible.
        }
        if (typeof Gio.UnixSocketAddress.new === 'function') {
            try {
                return Gio.UnixSocketAddress.new(path);
            } catch (error) {
                // Fall through and report the channel unavailable.
            }
        }
        return null;
    }

    _request(type, arg0 = 0) {
        if (!this._ensureConnected())
            return false;
        try {
            this._writeMessage(type, arg0);
            const header = this._readBytes(16);
            if (!header)
                throw new Error('The daemon closed the connection.');
            const view = new DataView(header.buffer, header.byteOffset, header.byteLength);
            if (view.getUint32(0, true) !== MSG_ACK || view.getUint32(4, true) !== 0)
                throw new Error('The daemon rejected the request.');
            return true;
        } catch (error) {
            this.close();
            return false;
        }
    }

    _writeMessage(type, arg0 = 0) {
        const bytes = new Uint8Array(16);
        const view = new DataView(bytes.buffer);
        view.setUint32(0, type, true);
        view.setUint32(4, arg0, true);
        this._output.write_all(bytes, null);
        this._output.flush(null);
    }

    _readBytes(size) {
        const chunks = [];
        let total = 0;
        while (total < size) {
            const data = this._input.read_bytes(size - total, null).get_data();
            if (!data || data.byteLength === 0)
                return null; // EOF or a closed stream.
            chunks.push(data);
            total += data.byteLength;
        }
        if (chunks.length === 1)
            return chunks[0];
        const merged = new Uint8Array(total);
        let offset = 0;
        for (const chunk of chunks) {
            merged.set(new Uint8Array(chunk.buffer, chunk.byteOffset, chunk.byteLength), offset);
            offset += chunk.byteLength;
        }
        return merged;
    }
}class PointerWindowResolver {
    constructor() {
        this._tracker = Shell.WindowTracker.get_default();
    }

    windowAt(x, y) {
        const windows = [];

        for (const actor of global.get_window_actors()) {
            const window = actor.meta_window || actor.get_meta_window?.();
            if (!window || !this._isPointerWindowCandidate(window, x, y))
                continue;

            windows.push(window);
        }

        if (windows.length === 0)
            return null;

        const sorted = global.display.sort_windows_by_stacking(windows);
        return sorted[sorted.length - 1] || null;
    }

    shellInteractionActive(x, y) {
        return this._overviewActive() || this._shellActorOnTop(x, y);
    }

    _overviewActive() {
        return Boolean(
            Main.overview?.visible ||
            Main.overview?.visibleTarget ||
            Main.overview?.animationInProgress
        );
    }

    _shellActorOnTop(x, y) {
        let actor = null;

        try {
            actor = global.stage.get_actor_at_pos(Clutter.PickMode.REACTIVE, x, y);
        } catch (error) {
            return false;
        }

        for (let current = actor; current; current = current.get_parent?.()) {
            const window = current.meta_window || current.get_meta_window?.();
            if (!window) {
                if (current === global.window_group)
                    return false;

                if (current === Main.layoutManager?.uiGroup)
                    return true;

                continue;
            }

            return this._isExcludedWindowType(window.get_window_type?.());
        }

        return false;
    }

    keyForWindow(window) {
        if (!window)
            return null;

        if (window.get_stable_sequence)
            return `stable:${window.get_stable_sequence()}`;

        if (window.get_id)
            return `id:${window.get_id()}`;

        return window.get_description?.() || null;
    }

    infoForWindow(window, includePresentation = false) {
        if (!window)
            return null;

        let app = null;
        try {
            app = this._tracker.get_window_app(window);
        } catch (error) {
            app = null;
        }

        // Only desktop-backed Shell applications have persistent identities suitable
        // for new rules. Never persist startup IDs or transient window-backed IDs.
        const desktop = app?.get_app_info?.();
        const appId = desktop ? app.get_id() : null;
        const info = {
            appIds: appId ? [appId] : [],
            app: appId || '',
            title: window.get_title?.() || '',
        };
        if (includePresentation) {
            info.name = app?.get_name?.() || '';
            info.icon = desktop?.get_icon()?.to_string() || '';
        }
        return info;
    }

    _isPointerWindowCandidate(window, x, y) {
        if (!this._isVisibleWindow(window))
            return false;

        if (this._isExcludedWindowType(window.get_window_type?.()))
            return false;

        return this._containsPointer(window, x, y);
    }

    _isExcludedWindowType(type) {
        const excludedTypes = [
            Meta.WindowType.DESKTOP,
            Meta.WindowType.DOCK,
            Meta.WindowType.MENU,
            Meta.WindowType.DROPDOWN_MENU,
            Meta.WindowType.POPUP_MENU,
            Meta.WindowType.TOOLTIP,
            Meta.WindowType.NOTIFICATION,
            Meta.WindowType.COMBO,
            Meta.WindowType.DND,
            Meta.WindowType.OVERRIDE_OTHER,
        ].filter(value => value !== undefined);

        return excludedTypes.includes(type);
    }

    _isVisibleWindow(window) {
        if (window.is_hidden?.())
            return false;

        if (window.showing_on_its_workspace && !window.showing_on_its_workspace())
            return false;

        return true;
    }

    _containsPointer(window, x, y) {
        const rect = window.get_frame_rect?.();
        if (!rect)
            return false;

        return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
    }
}

class DotOverlay {
    constructor() {
        this._actor = new St.DrawingArea({
            visible: false,
            reactive: false,
            can_focus: false,
        });
        this._autoScrollDotActor = new St.DrawingArea({
            visible: false,
            reactive: false,
            can_focus: false,
        });
        this._mode = 'dot';
        this._anchorMode = 'dot';
        this._mainSize = DEFAULT_CONFIG.dot.size;
        this._currentSize = DEFAULT_CONFIG.dot.size;
        this._contentPadding = 0;
        this._mainAlpha = DEFAULT_CONFIG.dot.max_alpha;
        this._freeSpinRingVisible = false;
        this._profilePending = false;
        this._autoScrollDotSize = DEFAULT_CONFIG.auto_scroll.dot_size;
        this._lastX = null;
        this._lastY = null;
        this._lastAutoScrollDotX = null;
        this._lastAutoScrollDotY = null;
        this._dotColor = parseColor(DEFAULT_CONFIG.dot.color);
        this._freeSpinColor = parseColor(DEFAULT_CONFIG.free_spin.color);
        this._arrowColor = parseColor(DEFAULT_CONFIG.arrow.color);
        this._autoScrollColor = parseColor(DEFAULT_CONFIG.auto_scroll.color);
        this._autoScrollDotColor = parseColor(DEFAULT_CONFIG.auto_scroll.dot_color);
        this._autoScrollOffsetX = 0;
        this._autoScrollOffsetY = 0;
        this._passthroughColor = parseColor(DEFAULT_CONFIG.passthrough.color);
        this._repaintId = this._actor.connect('repaint', area => this._draw(area));
        this._autoScrollDotRepaintId =
            this._autoScrollDotActor.connect('repaint', area => this._drawAutoScrollDot(area));

        Main.layoutManager.uiGroup.add_child(this._actor);
        Main.layoutManager.uiGroup.add_child(this._autoScrollDotActor);
        this.applyConfig(DEFAULT_CONFIG);
    }

    destroy() {
        this.hide();
        if (this._repaintId) {
            this._actor.disconnect(this._repaintId);
            this._repaintId = 0;
        }
        if (this._autoScrollDotRepaintId) {
            this._autoScrollDotActor.disconnect(this._autoScrollDotRepaintId);
            this._autoScrollDotRepaintId = 0;
        }
        this._actor.destroy();
        this._autoScrollDotActor.destroy();
        this._actor = null;
        this._autoScrollDotActor = null;
    }

    applyConfig(config) {
        if (!this._actor)
            return;

        this._config = config;
        this._dotColor = parseColor(config.dot.color);
        this._freeSpinColor = parseColor(config.free_spin.color);
        this._arrowColor = parseColor(config.arrow.color);
        this._autoScrollColor = parseColor(config.auto_scroll.color);
        this._autoScrollDotColor = parseColor(config.auto_scroll.dot_color);
        this._autoScrollDotSize = Math.round(config.auto_scroll.dot_size);
        this._passthroughColor = parseColor(config.passthrough.color);
        this._actor.queue_repaint();
        this._autoScrollDotActor.set_size(this._autoScrollDotSize + 2, this._autoScrollDotSize + 2);
        this._autoScrollDotActor.queue_repaint();
    }

    update(snapshot, x, y, wheelPassthrough = false) {
        if (!this._actor) {
            this.hide();
            return false;
        }

        const specialActive = snapshot.freeSpin || snapshot.dragView || snapshot.autoScroll;
        const wheelPassthroughReady = wheelPassthrough && !specialActive;
        const profilePending = Boolean(
            snapshot.requestedProfileId !== snapshot.activeProfileId && this._config.passthrough.enabled);
        const freeSpinRingVisible = Boolean(snapshot.freeSpin && this._config.free_spin.enabled);
        const nextMode = this._modeForSnapshot(snapshot, wheelPassthroughReady);
        if (!nextMode && !freeSpinRingVisible) {
            this.hide();
            return false;
        }

        const nextAnchorMode = nextMode || this._anchorModeForSnapshot(snapshot);
        const nextMainSize = nextMode ? this._visualSize(nextMode) : 0;
        const anchorSize = this._visualSize(nextAnchorMode);
        const nextPadding = freeSpinRingVisible
            ? Math.ceil(this._config.free_spin.ring_gap + this._config.free_spin.ring_width)
            : 0;
        const nextSize = anchorSize + nextPadding * 2;
        const nextMainAlpha = nextMode ? this._alphaForMode(nextMode, snapshot) : 0;
        const geometryChanged =
            !this._actor.visible || nextMode !== this._mode ||
            nextAnchorMode !== this._anchorMode || nextMainSize !== this._mainSize ||
            nextSize !== this._currentSize || nextPadding !== this._contentPadding;
        const visualChanged = geometryChanged ||
            nextMainAlpha !== this._mainAlpha ||
            freeSpinRingVisible !== this._freeSpinRingVisible ||
            profilePending !== this._profilePending;

        this._mode = nextMode;
        this._anchorMode = nextAnchorMode;
        this._mainSize = nextMainSize;
        this._currentSize = nextSize;
        this._contentPadding = nextPadding;
        this._freeSpinRingVisible = freeSpinRingVisible;
        this._profilePending = profilePending;
        this._autoScrollOffsetX = snapshot.autoScrollOffsetX;
        this._autoScrollOffsetY = snapshot.autoScrollOffsetY;

        this._mainAlpha = nextMainAlpha;

        if (geometryChanged)
            this._actor.set_size(this._currentSize, this._currentSize);

        this._actor.opacity = 255;
        this._autoScrollDotActor.opacity = Math.round(this._mainAlpha * 255);
        this._setPointerPosition(x, y);
        this._raiseTop();

        if (visualChanged) {
            this._actor.queue_repaint();
            this._autoScrollDotActor.queue_repaint();
        }

        this._actor.show();
        if (nextMode === 'auto-scroll')
            this._autoScrollDotActor.show();
        else
            this._autoScrollDotActor.hide();
        return true;
    }

    moveTo(x, y) {
        if (!this.isVisible())
            return false;

        this._setPointerPosition(x, y);
        this._raiseTop();
        return true;
    }

    isVisible() {
        return Boolean(this._actor?.visible);
    }

    hide() {
        if (this._actor) {
            this._actor.hide();
            this._lastX = null;
            this._lastY = null;
        }
        if (this._autoScrollDotActor) {
            this._autoScrollDotActor.hide();
            this._lastAutoScrollDotX = null;
            this._lastAutoScrollDotY = null;
        }
    }

    _raiseTop() {
        if (!this._actor || !this._autoScrollDotActor)
            return;

        for (const actor of [this._actor, this._autoScrollDotActor]) {
            const parent = actor.get_parent?.();
            try {
                if (parent?.set_child_above_sibling)
                    parent.set_child_above_sibling(actor, null);
                else if (actor.raise_top)
                    actor.raise_top();
            } catch (error) {
                // Layering is best-effort; the indicator still works if a Shell
                // version does not expose a supported raise API.
            }
        }
    }

    _setPointerPosition(x, y) {
        const size = this._currentSize;
        const offset = this._offsetForMode(this._anchorMode);
        const actorX = Math.round(x + offset.x - size / 2);
        const actorY = Math.round(y + offset.y - size / 2);

        if (actorX !== this._lastX || actorY !== this._lastY) {
            this._actor.set_position(actorX, actorY);
            this._lastX = actorX;
            this._lastY = actorY;
        }

        if (this._mode === 'auto-scroll') {
            const dotRadius = this._autoScrollDotSize / 2;
            const originX = actorX + size / 2;
            const originY = actorY + size / 2;
            const dotX = Math.round(originX + this._autoScrollOffsetX - dotRadius);
            const dotY = Math.round(originY + this._autoScrollOffsetY - dotRadius);

            if (dotX !== this._lastAutoScrollDotX || dotY !== this._lastAutoScrollDotY) {
                this._autoScrollDotActor.set_position(dotX, dotY);
                this._lastAutoScrollDotX = dotX;
                this._lastAutoScrollDotY = dotY;
            }
        }
    }

    _modeForSnapshot(snapshot, wheelPassthroughReady) {
        if (wheelPassthroughReady && this._config.passthrough.enabled)
            return 'passthrough';

        if (snapshot.autoScroll)
            return this._config.auto_scroll.enabled ? 'auto-scroll' : null;

        if (snapshot.dragView)
            return this._config.arrow.enabled ? 'arrow' : null;

        if (snapshot.speed > 0)
            return this._config.dot.enabled ? 'dot' : null;

        return null;
    }

    _anchorModeForSnapshot(snapshot) {
        if (snapshot.autoScroll)
            return 'auto-scroll';

        if (snapshot.dragView)
            return 'arrow';

        return 'dot';
    }

    _alphaForMode(mode, snapshot) {
        if (mode === 'passthrough')
            return this._config.passthrough.alpha;

        if (mode === 'arrow')
            return this._config.arrow.alpha;

        if (mode === 'auto-scroll')
            return this._config.auto_scroll.alpha;

        return this._alphaForSpeed(snapshot.speed);
    }

    _offsetForMode(mode) {
        if (mode === 'passthrough') {
            return {
                x: this._config.passthrough.offset_x,
                y: this._config.passthrough.offset_y,
            };
        }

        if (mode === 'arrow') {
            return {
                x: this._config.arrow.offset_x,
                y: this._config.arrow.offset_y,
            };
        }

        if (mode === 'auto-scroll') {
            return {
                x: this._config.auto_scroll.offset_x,
                y: this._config.auto_scroll.offset_y,
            };
        }

        return {
            x: this._config.dot.offset_x,
            y: this._config.dot.offset_y,
        };
    }

    _alphaForSpeed(speed) {
        const startSpeed = this._config.dot.min_alpha_speed;
        const endSpeed = this._config.dot.max_alpha_speed;
        const startAlpha = this._config.dot.min_alpha;
        const endAlpha = this._config.dot.max_alpha;

        if (startSpeed === endSpeed)
            return speed >= endSpeed ? endAlpha : startAlpha;

        const t = clamp((speed - startSpeed) / (endSpeed - startSpeed), 0, 1);
        return clamp(startAlpha + (endAlpha - startAlpha) * t, 0, 1);
    }

    _visualSize(mode) {
        if (mode === 'arrow')
            return this._config.arrow.size;

        if (mode === 'auto-scroll')
            return this._config.auto_scroll.size;

        if (mode === 'passthrough') {
            return this._config.passthrough.size;
        }

        return Math.round(this._config.dot.size);
    }

    _draw(area) {
        const cr = area.get_context();
        const size = this._mainSize;

        if (this._freeSpinRingVisible)
            this._drawFreeSpinRing(cr);

        if (this._mode) {
            cr.save();
            cr.translate(this._contentPadding, this._contentPadding);

            if (this._mode === 'auto-scroll') {
                this._drawAutoScroll(cr, size, this._mainAlpha);
            } else {
                if (this._mode === 'arrow' || this._mode === 'passthrough') {
                    cr.setSourceRGBA(0, 0, 0, 0.28 * this._mainAlpha);
                    if (this._mode === 'arrow')
                        this._drawArrow(cr, size, 1);
                    else
                        this._drawPassthrough(cr, size, 1);
                }

                const color = this._colorForMode(this._mode);
                cr.setSourceRGBA(color.r, color.g, color.b, this._mainAlpha);
                if (this._mode === 'arrow')
                    this._drawArrow(cr, size, 0);
                else if (this._mode === 'passthrough')
                    this._drawPassthrough(cr, size, 0);
                else
                    this._drawDot(cr, size, 0);
            }

            cr.restore();
        }

        if (cr.$dispose)
            cr.$dispose();
    }

    _colorForMode(mode) {
        if (this._profilePending && mode !== 'auto-scroll')
            return this._passthroughColor;

        if (mode === 'passthrough')
            return this._passthroughColor;

        if (mode === 'arrow')
            return this._arrowColor;

        if (mode === 'auto-scroll')
            return this._autoScrollColor;

        return this._dotColor;
    }

    _drawDot(cr, size, shadowOffset) {
        const radius = Math.max(1, (size - shadowOffset * 2) / 2);
        const center = size / 2 + shadowOffset;

        cr.arc(center, center, radius, 0, Math.PI * 2);
        cr.fill();
    }

    _drawArrow(cr, size, shadowOffset) {
        const arrow = this._config.arrow;
        const center = size / 2 + shadowOffset;
        const pad = Math.max(arrow.min_padding, Math.round(size * arrow.padding_scale));
        const head = Math.max(arrow.min_head_size, Math.round(size * arrow.head_size_scale));
        const lineWidth = Math.max(arrow.min_line_width, Math.round(size * arrow.line_width_scale));
        const start = pad + head;
        const end = size - pad - head;

        cr.setLineWidth(lineWidth);
        cr.moveTo(start + shadowOffset, center);
        cr.lineTo(end + shadowOffset, center);
        cr.moveTo(center, start + shadowOffset);
        cr.lineTo(center, end + shadowOffset);
        cr.stroke();

        this._fillTriangle(cr, center, pad + shadowOffset, head, arrow.head_width_scale, 'up');
        this._fillTriangle(cr, center, size - pad + shadowOffset, head, arrow.head_width_scale, 'down');
        this._fillTriangle(cr, pad + shadowOffset, center, head, arrow.head_width_scale, 'left');
        this._fillTriangle(cr, size - pad + shadowOffset, center, head, arrow.head_width_scale, 'right');
    }

    _drawAutoScroll(cr, size, alpha) {
        const center = size / 2;
        const ringWidth = Math.max(1, Math.round(size * 0.05));
        const radius = Math.max(1, (size - ringWidth - 4) / 2);
        const triangleLength = Math.max(3, Math.round(size * 0.15));
        const triangleHalfWidth = Math.max(2, Math.round(size * 0.09));
        const triangleTipDistance = Math.max(triangleLength, radius - ringWidth - 2);

        const drawFrame = shadowOffset => {
            const frameCenter = center + shadowOffset;
            cr.setLineWidth(ringWidth);
            cr.arc(frameCenter, frameCenter, radius, 0, Math.PI * 2);
            cr.stroke();

            const widthScale = triangleHalfWidth / triangleLength;
            this._fillTriangle(
                cr,
                frameCenter,
                frameCenter - triangleTipDistance,
                triangleLength,
                widthScale,
                'up');
            this._fillTriangle(
                cr,
                frameCenter,
                frameCenter + triangleTipDistance,
                triangleLength,
                widthScale,
                'down');
            this._fillTriangle(
                cr,
                frameCenter - triangleTipDistance,
                frameCenter,
                triangleLength,
                widthScale,
                'left');
            this._fillTriangle(
                cr,
                frameCenter + triangleTipDistance,
                frameCenter,
                triangleLength,
                widthScale,
                'right');
        };

        cr.setSourceRGBA(0, 0, 0, 0.32 * alpha);
        drawFrame(1);
        cr.setSourceRGBA(
            this._autoScrollColor.r, this._autoScrollColor.g, this._autoScrollColor.b, alpha);
        drawFrame(0);
    }

    _drawFreeSpinRing(cr) {
        const freeSpin = this._config.free_spin;
        const center = this._currentSize / 2;
        const anchorSize = this._currentSize - this._contentPadding * 2;
        const radius = anchorSize / 2 + freeSpin.ring_gap + freeSpin.ring_width / 2;
        const color = this._profilePending ? this._passthroughColor : this._freeSpinColor;

        cr.setSourceRGBA(color.r, color.g, color.b, freeSpin.alpha);
        cr.setLineWidth(freeSpin.ring_width);
        cr.arc(center, center, radius, 0, Math.PI * 2);
        cr.stroke();
    }

    _drawAutoScrollDot(area) {
        const cr = area.get_context();
        const radius = this._autoScrollDotSize / 2;
        cr.setSourceRGBA(0, 0, 0, 0.32);
        cr.arc(radius + 1, radius + 1, radius, 0, Math.PI * 2);
        cr.fill();
        const color = this._profilePending ? this._passthroughColor : this._autoScrollDotColor;
        cr.setSourceRGBA(color.r, color.g, color.b, 1);
        cr.arc(radius, radius, radius, 0, Math.PI * 2);
        cr.fill();

        if (cr.$dispose)
            cr.$dispose();
    }

    _fillTriangle(cr, x, y, head, widthScale, direction) {
        const half = head * widthScale;

        switch (direction) {
            case 'up':
                cr.moveTo(x, y);
                cr.lineTo(x - half, y + head);
                cr.lineTo(x + half, y + head);
                break;
            case 'down':
                cr.moveTo(x, y);
                cr.lineTo(x - half, y - head);
                cr.lineTo(x + half, y - head);
                break;
            case 'left':
                cr.moveTo(x, y);
                cr.lineTo(x + head, y - half);
                cr.lineTo(x + head, y + half);
                break;
            case 'right':
                cr.moveTo(x, y);
                cr.lineTo(x - head, y - half);
                cr.lineTo(x - head, y + half);
                break;
            default:
                return;
        }

        cr.closePath();
        cr.fill();
    }

    _drawPassthrough(cr, size, shadowOffset) {
        const passthrough = this._config.passthrough;
        const maxPad = Math.max(0, Math.floor((size - 2) / 2));
        const pad = Math.min(
            maxPad,
            Math.max(passthrough.min_padding, Math.round(size * passthrough.padding_scale))
        );
        const lineWidth = Math.max(
            passthrough.min_line_width,
            Math.round(size * passthrough.line_width_scale)
        );
        const start = pad + shadowOffset;
        const end = size - pad + shadowOffset;

        cr.setLineWidth(lineWidth);
        cr.moveTo(start, start);
        cr.lineTo(end, end);
        cr.moveTo(end, start);
        cr.lineTo(start, end);
        cr.stroke();
    }
}

export default class SmoothScrollIpcCompanionExtension extends Extension {
    enable() {
        this._ipc = new SmoothScrollIpcClient();
        this._resolver = new PointerWindowResolver();
        this._dot = new DotOverlay();
        this._anchorWindowKey = null;
        this._stopRequestedForAnchor = false;
        this._lastSpeed = 0;
        this._lastPid = 0;
        this._lastRequestedProfile = null;
        this._lastSnapshot = null;
        this._pendingPointerStateSourceId = 0;
        this._pendingPointerX = null;
        this._pendingPointerY = null;
        this._pointerFallbackSourceId = 0;
        this._lastPointerEventTimeMs = 0;
        this._unredirectDisabled = false;

        this._configManager = new ConfigManager(this.getSettings(), config => this._onConfigReload(config));
        this._configManager.start();
        this._config = this._configManager.config;
        this._dot.applyConfig(this._config);

        this._stage = global.get_stage();
        this._stageCapturedEventId = this._stage.connect(
            'captured-event',
            (_stage, event) => this._onStageCapturedEvent(event));

        this._bridge = new ShellBridge(this._resolver, () => this._ipc.readSnapshot());
        this._startPoll();
    }

    disable() {
        this._bridge?.destroy();
        this._bridge = null;
        if (this._stageCapturedEventId && this._stage) {
            this._stage.disconnect(this._stageCapturedEventId);
            this._stageCapturedEventId = 0;
            this._stage = null;
        }

        if (this._pollSourceId) {
            GLib.source_remove(this._pollSourceId);
            this._pollSourceId = 0;
        }

        if (this._pendingPointerStateSourceId) {
            GLib.source_remove(this._pendingPointerStateSourceId);
            this._pendingPointerStateSourceId = 0;
        }

        this._stopPointerFallback();

        if (this._configManager) {
            this._configManager.stop();
            this._configManager = null;
        }

        this._setUnredirectDisabled(false);

        if (this._ipc)
            this._ipc.setRequestedProfile(0);

        if (this._ipc)
            this._ipc.close();

        if (this._dot) {
            this._dot.destroy();
            this._dot = null;
        }

        this._config = null;
        this._ipc = null;
        this._resolver = null;
        this._anchorWindowKey = null;
        this._lastRequestedProfile = null;
        this._lastSnapshot = null;
        this._pendingPointerX = null;
        this._pendingPointerY = null;
        this._unredirectDisabled = false;
    }

    _onConfigReload(config) {
        const oldInterval = this._config?.scroll?.poll_interval_ms;

        this._config = config;
        this._dot.applyConfig(config);

        if (oldInterval !== config.scroll.poll_interval_ms)
            this._startPoll();

        this._restartPointerFallbackIfVisible();
    }

    _startPoll() {
        if (this._pollSourceId)
            GLib.source_remove(this._pollSourceId);

        this._pollSourceId = GLib.timeout_add(
            GLib.PRIORITY_DEFAULT,
            this._config?.scroll?.poll_interval_ms || DEFAULT_CONFIG.scroll.poll_interval_ms,
            () => {
                try {
                    this._tick();
                } catch (error) {
                    console.warn(`Smooth Scroll: poll failed: ${error.message}`);
                }

                return GLib.SOURCE_CONTINUE;
            });
    }

    _tick() {
        const snapshot = this._ipc.readSnapshot();
        const previous = this._lastSnapshot;
        this._lastSnapshot = snapshot;
        const [x, y] = global.get_pointer();

        if (!snapshot.valid) {
            this._resetScrollAnchor();
            this._setRequestedProfile(0);
            this._hideDot();
            this._lastSpeed = 0;
            this._lastPid = 0;
            return;
        }

        if (this._lastPid !== snapshot.pid) {
            this._resetScrollAnchor();
            this._lastRequestedProfile = null;
            this._lastPid = snapshot.pid;
        }

        if (this._config.scroll.notify_direct_mode && snapshot.connected && previous?.connected &&
            previous.pid === snapshot.pid && previous.directMode !== snapshot.directMode)
            showDirectModeOsd(snapshot.directMode);

        this._handlePointerState(snapshot, x, y);

        this._lastSpeed = snapshot.speed;
    }

    _onStageCapturedEvent(event) {
        if (!this._lastSnapshot?.valid)
            return false;

        if (!isPointerCapturedEvent(event))
            return false;

        const [x, y] = global.get_pointer();
        this._lastPointerEventTimeMs = monotonicMillis();
        const snapshot = this._lastSnapshot;

        if (!snapshot.connected || snapshot.directMode) {
            this._schedulePointerState(x, y);
            return false;
        }

        this._dot.moveTo(x, y);

        this._schedulePointerState(x, y);

        return false;
    }

    _schedulePointerState(x, y) {
        this._pendingPointerX = x;
        this._pendingPointerY = y;

        if (this._pendingPointerStateSourceId)
            return;

        this._pendingPointerStateSourceId = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this._pendingPointerStateSourceId = 0;

            if (!this._lastSnapshot?.valid ||
                this._pendingPointerX === null || this._pendingPointerY === null)
                return GLib.SOURCE_REMOVE;

            const pendingX = this._pendingPointerX;
            const pendingY = this._pendingPointerY;
            this._pendingPointerX = null;
            this._pendingPointerY = null;

            this._handlePointerState(this._lastSnapshot, pendingX, pendingY, true);

            return GLib.SOURCE_REMOVE;
        });
    }

    _handlePointerState(snapshot, x, y, dotAlreadyUpdated = false) {
        const pointerWindow = this._resolver.windowAt(x, y);
        const pointerWindowInfo = this._resolver.infoForWindow(pointerWindow);
        const wasWheelPassthrough =
            this._isWheelPassthrough(snapshot);
        this._updateRequestedProfile(pointerWindow, pointerWindowInfo, x, y);
        const wheelPassthrough = (snapshot.activeProfileId === 1);

        if (!snapshot.connected || snapshot.directMode) {
            this._resetScrollAnchor();
            this._hideDot();
            return;
        }

        if (wheelPassthrough)
            this._resetScrollAnchor();
        else
            this._updatePointerLeaveBrake(snapshot, pointerWindow);

        // A brake request is not an acknowledgement that motion has stopped.
        // Keep rendering daemon state, including special-mode releases.
        if (!dotAlreadyUpdated ||
            wasWheelPassthrough !== wheelPassthrough ||
            !this._dot?.isVisible())
            this._updateDot(snapshot, x, y, wheelPassthrough);
    }

    _updateDot(snapshot, x, y, wheelPassthrough) {
        const specialActive = snapshot.freeSpin || snapshot.dragView || snapshot.autoScroll;
        const wheelPassthroughReady = wheelPassthrough && !specialActive;
        const canShowIndicator = Boolean(
            (wheelPassthroughReady && this._config?.passthrough?.enabled) ||
            (snapshot.freeSpin && this._config?.free_spin?.enabled) ||
            (snapshot.autoScroll && this._config?.auto_scroll?.enabled) ||
            (snapshot.dragView && this._config?.arrow?.enabled) ||
            (snapshot.speed > 0 && this._config?.dot?.enabled)
        );

        if (canShowIndicator)
            this._setUnredirectDisabled(true);

        let visible = false;
        try {
            visible = this._dot.update(snapshot, x, y, wheelPassthrough);
        } finally {
            if (!visible || !canShowIndicator)
                this._setUnredirectDisabled(false);
        }

        this._setPointerFallbackActive(visible);
    }

    _hideDot() {
        this._setUnredirectDisabled(false);
        this._setPointerFallbackActive(false);
        this._dot?.hide();
    }

    _setUnredirectDisabled(disabled) {
        if (this._unredirectDisabled === disabled)
            return;

        const updateUnredirect = disabled
            ? Meta.disable_unredirect_for_display
            : Meta.enable_unredirect_for_display;

        if (typeof updateUnredirect !== 'function')
            return;

        try {
            updateUnredirect(global.display);
            this._unredirectDisabled = disabled;
        } catch (error) {
            console.warn(`Smooth Scroll: failed to update unredirect state: ${error.message}`);
        }
    }

    _setPointerFallbackActive(active) {
        if (active && this._config?.pointer_fallback?.enabled)
            this._startPointerFallback();
        else
            this._stopPointerFallback();
    }

    _startPointerFallback() {
        if (this._pointerFallbackSourceId)
            return;

        this._pointerFallbackSourceId = GLib.timeout_add(
            GLib.PRIORITY_DEFAULT,
            this._config?.pointer_fallback?.interval_ms || DEFAULT_CONFIG.pointer_fallback.interval_ms,
            () => {
                if (!this._dot?.isVisible()) {
                    this._pointerFallbackSourceId = 0;
                    return GLib.SOURCE_REMOVE;
                }

                const eventFreshMs = this._config?.pointer_fallback?.event_fresh_ms ??
                    DEFAULT_CONFIG.pointer_fallback.event_fresh_ms;
                if (monotonicMillis() - this._lastPointerEventTimeMs >= eventFreshMs) {
                    const [x, y] = global.get_pointer();
                    this._dot.moveTo(x, y);
                }

                return GLib.SOURCE_CONTINUE;
            });
    }

    _stopPointerFallback() {
        if (!this._pointerFallbackSourceId)
            return;

        GLib.source_remove(this._pointerFallbackSourceId);
        this._pointerFallbackSourceId = 0;
    }

    _restartPointerFallbackIfVisible() {
        const wasActive = this._pointerFallbackSourceId !== 0;
        this._stopPointerFallback();

        if ((wasActive || this._dot?.isVisible()) && this._config?.pointer_fallback?.enabled)
            this._startPointerFallback();
    }

    _updatePointerLeaveBrake(snapshot, pointerWindow) {
        if (!this._config.scroll.stop_on_pointer_leave_window || snapshot.speed <= 0) {
            if (snapshot.speed <= 0)
                this._resetScrollAnchor();
            return;
        }

        const pointerWindowKey = this._resolver.keyForWindow(pointerWindow);

        if (this._lastSpeed === 0) {
            this._anchorWindowKey = pointerWindowKey;
            this._stopRequestedForAnchor = false;

            if (!this._anchorWindowKey)
                this._requestAnchorStop(snapshot);
            return;
        }

        if (!this._anchorWindowKey) {
            this._requestAnchorStop(snapshot);
            return;
        }

        if (pointerWindowKey !== this._anchorWindowKey)
            this._requestAnchorStop(snapshot);
    }

    _requestAnchorStop(snapshot) {
        if (this._stopRequestedForAnchor)
            return;

        this._ipc.requestStop(snapshot);
        this._stopRequestedForAnchor = true;
    }

    _resetScrollAnchor() {
        this._anchorWindowKey = null;
        this._stopRequestedForAnchor = false;
    }

    _requestedProfileForWindow(pointerWindow, pointerWindowInfo, x, y) {
        if (this._resolver.shellInteractionActive(x, y) || !pointerWindow)
            return profileId(this._config.shell_profile_id);
        return profileForWindow(this._config.profile_rules, pointerWindowInfo, this._config.default_profile_id);
    }

    _updateRequestedProfile(pointerWindow, pointerWindowInfo, x, y) {
        this._setRequestedProfile(
            this._requestedProfileForWindow(pointerWindow, pointerWindowInfo, x, y));
    }

    _isWheelPassthrough(snapshot) {
        // Profile 1 is the shared compatibility convention. Requests may still be pending.
        return (snapshot.activeProfileId === 1);
    }

    _setRequestedProfile(id) {
        if (this._lastRequestedProfile === id)
            return;
        if (this._ipc.setRequestedProfile(id))
            this._lastRequestedProfile = id;
    }
}
