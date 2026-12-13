// node extensions/gnome/tests/profile-ipc.test.cjs
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const source = fs.readFileSync(__dirname + '/../smooth-scroll@wayne6530/extension.js', 'utf8');

const MSG_HELLO = 1;
const MSG_GET_STATE = 2;
const MSG_BRAKE = 3;
const MSG_SET_PROFILE = 4;
const MSG_READY = 0x81;
const MSG_STATE = 0x82;
const MSG_ACK = 0x83;
const MSG_ERROR = 0x8f;
const MAGIC = 0x53530004;
const PROTOCOL = 4;

function message(type, arg0 = 0) {
  const bytes = new Uint8Array(16);
  const view = new DataView(bytes.buffer);
  view.setUint32(0, type, true);
  view.setUint32(4, arg0, true);
  return bytes;
}

function stateFrame(state) {
  const bytes = new Uint8Array(48);
  const view = new DataView(bytes.buffer);
  const words = [MSG_STATE, 0, 0, 0, state.magic, state.pid, state.stateBits, 0, state.requested,
    state.offset, state.active, 0];
  words.forEach((word, index) => view.setUint32(index * 4, word, true));
  return bytes;
}

// A fake daemon behind mocked GIO streams: it answers the handshake, serves the state
// block, records SET_PROFILE requests, and can fail connects, reject the version, or
// "die" (every stream op throws) to model a daemon restart.
let daemon = null;
function createDaemon(state, options = {}) {
  const pending = [];
  let dead = false;
  const output = {
    write_all(bytes) {
      if (dead)
        throw new Error('stream closed');
      const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
      const type = view.getUint32(0, true);
      const arg0 = view.getUint32(4, true);
      if (type === MSG_HELLO) {
        if (options.rejectVersion) {
          pending.push(message(MSG_ERROR, 1));
          dead = true;
          return;
        }
        pending.push(message(MSG_READY, PROTOCOL));
      } else if (type === MSG_GET_STATE) {
        pending.push(stateFrame(state));
      } else if (type === MSG_BRAKE || type === MSG_SET_PROFILE) {
        if (type === MSG_SET_PROFILE)
          state.requested = arg0;
        pending.push(message(MSG_ACK, 0));
      }
    },
    flush() {},
    close() {},
  };
  const input = {
    read_bytes(count) {
      if (dead || pending.length === 0)
        throw new Error('stream closed');
      const chunk = pending.shift();
      assert.ok(chunk.byteLength >= count, 'the fake daemon over-delivers');
      return {get_data: () => chunk.subarray(0, count)};
    },
    close() {},
  };
  return {
    input,
    output,
    kill() {
      dead = true;
    },
    connection: {
      get_socket: () => ({}),
      get_input_stream: () => input,
      get_output_stream: () => output,
      close() {},
    },
  };
}

const context = vm.createContext({
  Gio: {
    UnixSocketAddress: class {
      constructor(properties) {
        this.path = properties.path;
      }
    },
    SocketClient: class {
      constructor() {
        this.timeout = -1;
      }
      connect() {
        if (daemon === null)
          throw new Error('connection refused');
        return daemon.connection;
      }
    },
  },
  GLib: {getenv: () => null},
  console: {warn() {}},
});

const constants = source.slice(source.indexOf('// Keep in sync'), source.indexOf('function showDirectModeOsd'));
const clientCode = source.slice(source.indexOf('function ipcSocketPath()'),
  source.indexOf('class PointerWindowResolver'));
vm.runInContext(constants + clientCode + '\nglobalThis.client = new SmoothScrollIpcClient("test");', context);
const client = context.client;

// A daemon that refuses the protocol version leaves every request unconfirmed.
const state = {magic: MAGIC, pid: 123, stateBits: 0, requested: 0, active: 7, offset: 0};
daemon = createDaemon(state, {rejectVersion: true});
assert.equal(client.setRequestedProfile(42), false);
assert.equal(state.requested, 0, 'a refused handshake must not deliver requests');
assert.equal(client.readSnapshot().valid, false);

// The normal flow: requests are acknowledged, the state block decodes, and the brake
// message is accepted.
daemon = createDaemon(state);
assert.equal(client.setRequestedProfile(42), true);
assert.equal(state.requested, 42);
state.offset = (456 << 16) | ((-123) & 0xffff);
const snapshot = client.readSnapshot();
assert.equal(snapshot.valid, true);
assert.equal(snapshot.pid, 123);
assert.equal(snapshot.requestedProfileId, 42);
assert.equal(snapshot.activeProfileId, 7);
assert.equal(snapshot.autoScrollOffsetX, -123);
assert.equal(snapshot.autoScrollOffsetY, 456);
assert.equal('wheelPassthrough' in snapshot, false);
assert.equal(client.requestStop(snapshot), true);
assert.equal(client.setRequestedProfile(0), true);

// A dead daemon invalidates the next exchange and the client reconnects to its restart.
daemon.kill();
assert.equal(client.readSnapshot().valid, false);
daemon = createDaemon({...state, active: 9});
assert.equal(client.readSnapshot().activeProfileId, 9);

// A stopping daemon (pid 0) and an incompatible state block both read as unavailable.
daemon.kill();
daemon = createDaemon({...state, pid: 0});
assert.equal(client.readSnapshot().valid, false);
daemon.kill();
daemon = createDaemon({...state, magic: 0x53530003});
assert.equal(client.readSnapshot().valid, false);

console.log('GNOME profile IPC handshake, state decode, and restart/rejection guards passed.');