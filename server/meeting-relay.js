'use strict';

// videocapture 远程会议轻量中继（无第三方依赖，Node 18+ 即可运行）
// 职责：房间管理、成员列表、文字聊天转发、远端语音（G.711 μ-law 16k）与摄像头 JPEG 帧转发。
// 媒体流本身仍由 MediaMTX 提供（浏览器通过 8886 会议页观看 HLS），不经过本服务。

const http = require('http');
const crypto = require('crypto');

const PORT = Number(process.env.PORT || 8765);
const MAX_GUESTS = 6;
const MAX_PAYLOAD = 200 * 1024;
const WS_GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11';

const rooms = new Map();

const server = http.createServer((req, res) => {
  if (req.url === '/health') {
    res.writeHead(200, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('ok');
    return;
  }
  res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
  res.end('videocapture meeting relay');
});

function log(...args) {
  const t = new Date().toISOString();
  console.log(`[${t}]`, ...args);
}

function sendFrame(conn, opcode, payload) {
  if (!conn || conn.closed || !conn.socket || conn.socket.destroyed) {
    return;
  }
  const len = payload.length;
  let header;
  if (len < 126) {
    header = Buffer.alloc(2);
    header[0] = 0x80 | opcode;
    header[1] = len;
  } else if (len < 65536) {
    header = Buffer.alloc(4);
    header[0] = 0x80 | opcode;
    header[1] = 126;
    header.writeUInt16BE(len, 2);
  } else {
    header = Buffer.alloc(10);
    header[0] = 0x80 | opcode;
    header[1] = 127;
    header.writeUInt32BE(0, 2);
    header.writeUInt32BE(len, 6);
  }
  try {
    conn.socket.write(Buffer.concat([header, payload]));
  } catch (e) {
    // 写失败时由 close/error 事件清理
  }
}

function sendText(conn, obj) {
  sendFrame(conn, 0x1, Buffer.from(JSON.stringify(obj), 'utf8'));
}

function closeConn(conn, code) {
  if (!conn || conn.closed) {
    return;
  }
  const body = Buffer.alloc(2);
  body.writeUInt16BE(code || 1000, 0);
  sendFrame(conn, 0x8, body);
  conn.closed = true;
  try { conn.socket.end(); } catch (e) { /* ignore */ }
  cleanup(conn);
}

function roomMembers(room) {
  const list = [];
  if (room.host) {
    list.push({ id: 0, name: room.host.name || '主持人', role: 'host' });
  }
  for (const guest of room.guests.values()) {
    list.push({ id: guest.id, name: guest.name, role: 'guest' });
  }
  return list;
}

function forEachMember(room, fn) {
  if (room.host) {
    fn(room.host);
  }
  for (const guest of room.guests.values()) {
    fn(guest);
  }
}

function broadcastText(room, obj) {
  const payload = Buffer.from(JSON.stringify(obj), 'utf8');
  forEachMember(room, (member) => sendFrame(member, 0x1, payload));
}

function broadcastRoster(room) {
  broadcastText(room, { type: 'roster', participants: roomMembers(room) });
}

function broadcastBinary(room, from, frame) {
  forEachMember(room, (member) => {
    if (member !== from) {
      sendFrame(member, 0x2, frame);
    }
  });
}

function cleanup(conn) {
  if (!conn || conn.cleaned) {
    return;
  }
  conn.cleaned = true;
  if (conn.room && rooms.has(conn.room)) {
    const room = rooms.get(conn.room);
    if (conn.role === 'host' && room.host === conn) {
      room.host = null;
      broadcastText(room, { type: 'hostLeft' });
    } else if (conn.role === 'guest' && room.guests.get(conn.id) === conn) {
      room.guests.delete(conn.id);
      broadcastRoster(room);
    }
    if (!room.host && room.guests.size === 0) {
      rooms.delete(conn.room);
    }
  }
  conn.room = null;
}

function sanitizeName(value, fallback) {
  let name = String(value == null ? '' : value).replace(/[\u0000-\u001f\u007f]/g, '').trim();
  if (!name) {
    name = fallback;
  }
  return Array.from(name).slice(0, 24).join('');
}

function handleJoin(conn, msg) {
  const roomKey = String(msg.room || '').trim().toUpperCase();
  if (!/^[A-Z0-9]{4,40}$/.test(roomKey)) {
    sendText(conn, { type: 'error', message: '会议密钥格式不正确' });
    return;
  }
  const role = msg.role === 'host' ? 'host' : 'guest';
  let room = rooms.get(roomKey);
  if (!room) {
    room = { host: null, guests: new Map(), nextId: 1 };
    rooms.set(roomKey, room);
  }
  if (role === 'host') {
    if (room.host && room.host !== conn && !room.host.closed) {
      sendText(conn, { type: 'error', message: '该会议房间已有主持人，请重新发起会议' });
      return;
    }
    conn.room = roomKey;
    conn.role = 'host';
    conn.id = 0;
    conn.name = sanitizeName(msg.name, '主播');
    room.host = conn;
    sendText(conn, { type: 'joined', id: 0, role: 'host', name: conn.name, room: roomKey });
    broadcastRoster(room);
    log(`room ${roomKey}: host joined (${conn.name})`);
    return;
  }

  if (room.guests.size >= MAX_GUESTS) {
    sendText(conn, { type: 'error', message: '会议人数已满，暂时无法加入' });
    return;
  }
  let id = room.nextId++;
  if (room.nextId > 65000) {
    room.nextId = 1;
  }
  while (room.guests.has(id)) {
    id = room.nextId++;
  }
  conn.room = roomKey;
  conn.role = 'guest';
  conn.id = id;
  conn.name = sanitizeName(msg.name, `访客${id}`);
  room.guests.set(id, conn);
  sendText(conn, { type: 'joined', id, role: 'guest', name: conn.name, room: roomKey });
  broadcastRoster(room);
  log(`room ${roomKey}: guest #${id} joined (${conn.name}); guests=${room.guests.size}`);
}

function handleText(conn, payload) {
  let msg;
  try {
    msg = JSON.parse(payload.toString('utf8'));
  } catch (e) {
    return;
  }
  if (!msg || typeof msg !== 'object') {
    return;
  }
  if (!conn.room) {
    if (msg.type === 'join') {
      handleJoin(conn, msg);
    }
    return;
  }
  if (msg.type === 'chat') {
    const text = String(msg.text == null ? '' : msg.text).trim().slice(0, 500);
    if (!text) {
      return;
    }
    const room = rooms.get(conn.room);
    if (room) {
      broadcastText(room, { type: 'chat', from: conn.name, id: conn.id, text, ts: Date.now() });
    }
  } else if (msg.type === 'media') {
    // 参会者麦克风/摄像头开关状态（用于成员列表和画面显示）
    if (conn.role !== 'guest') {
      return;
    }
    const room = rooms.get(conn.room);
    if (room) {
      broadcastText(room, { type: 'media', id: conn.id, audio: !!msg.audio, video: !!msg.video });
    }
  } else if (msg.type === 'rtc-offer' || msg.type === 'rtc-answer' || msg.type === 'rtc-ice') {
    // 浏览器参会者之间的 WebRTC 信令，点对点转发，不经过主持人
    if (conn.role !== 'guest') {
      return;
    }
    const to = Number(msg.to);
    if (!Number.isInteger(to) || to <= 0 || to === conn.id) {
      return;
    }
    const room = rooms.get(conn.room);
    if (!room) {
      return;
    }
    const target = room.guests.get(to);
    if (!target) {
      return;
    }
    const out = Object.assign({}, msg, { from: conn.id });
    sendText(target, out);
  } else if (msg.type === 'leave') {
    closeConn(conn, 1000);
  }
}

function handleBinary(conn, payload) {
  if (!conn.room || conn.role !== 'guest' || payload.length < 2) {
    return;
  }
  const room = rooms.get(conn.room);
  if (!room) {
    return;
  }
  const kind = payload[0];
  if (kind !== 1 && kind !== 2) {
    return;
  }
  // 浏览器发送 [kind][payload]；中继转发时补上发送者 id：[kind][idHi][idLo][payload]
  const out = Buffer.alloc(payload.length + 2);
  out[0] = kind;
  out.writeUInt16BE(conn.id, 1);
  payload.copy(out, 3, 1);
  broadcastBinary(room, conn, out);
}

function handleFrame(conn, fin, opcode, payload) {
  if (opcode === 0x8) {
    closeConn(conn, 1000);
    return;
  }
  if (opcode === 0x9) {
    sendFrame(conn, 0xA, payload);
    return;
  }
  if (opcode === 0xA) {
    return;
  }
  if (opcode === 0x1 || opcode === 0x2) {
    if (fin) {
      if (opcode === 0x1) {
        handleText(conn, payload);
      } else {
        handleBinary(conn, payload);
      }
      return;
    }
    conn.fragments = [payload];
    conn.fragOpcode = opcode;
    return;
  }
  if (opcode === 0x0) {
    if (!conn.fragments.length) {
      return;
    }
    conn.fragments.push(payload);
    const total = conn.fragments.reduce((n, b) => n + b.length, 0);
    if (total > MAX_PAYLOAD) {
      closeConn(conn, 1009);
      return;
    }
    if (fin) {
      const full = Buffer.concat(conn.fragments);
      const op = conn.fragOpcode;
      conn.fragments = [];
      conn.fragOpcode = 0;
      if (op === 0x1) {
        handleText(conn, full);
      } else if (op === 0x2) {
        handleBinary(conn, full);
      }
    }
  }
}

function processFrames(conn) {
  try {
    while (!conn.closed) {
      const buf = conn.buffer;
      if (buf.length < 2) {
        return;
      }
      const b0 = buf[0];
      const b1 = buf[1];
      const fin = (b0 & 0x80) !== 0;
      const opcode = b0 & 0x0f;
      const masked = (b1 & 0x80) !== 0;
      const len0 = b1 & 0x7f;
      let offset = 2;
      let len = len0;
      if (len0 === 126) {
        if (buf.length < 4) {
          return;
        }
        len = buf.readUInt16BE(2);
        offset = 4;
      } else if (len0 === 127) {
        if (buf.length < 10) {
          return;
        }
        const hi = buf.readUInt32BE(2);
        const lo = buf.readUInt32BE(6);
        if (hi !== 0) {
          closeConn(conn, 1009);
          return;
        }
        len = lo;
        offset = 10;
      }
      if (len > MAX_PAYLOAD) {
        closeConn(conn, 1009);
        return;
      }
      if (!masked) {
        closeConn(conn, 1002);
        return;
      }
      if (buf.length < offset + 4) {
        return;
      }
      const maskOffset = offset;
      offset += 4;
      if (buf.length < offset + len) {
        return;
      }
      const payload = Buffer.from(buf.subarray(offset, offset + len));
      for (let i = 0; i < payload.length; i++) {
        payload[i] ^= buf[maskOffset + (i % 4)];
      }
      conn.buffer = buf.subarray(offset + len);
      handleFrame(conn, fin, opcode, payload);
    }
  } catch (e) {
    log('frame error:', e.message);
    closeConn(conn, 1011);
  }
}

server.on('upgrade', (req, socket) => {
  if (!req.url || (!req.url.startsWith('/ws') && req.url !== '/')) {
    socket.write('HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\n');
    socket.destroy();
    return;
  }
  const key = req.headers['sec-websocket-key'];
  if (!key || String(req.headers.upgrade || '').toLowerCase() !== 'websocket') {
    socket.write('HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n');
    socket.destroy();
    return;
  }
  const accept = crypto.createHash('sha1').update(key + WS_GUID).digest('base64');
  socket.write(
    'HTTP/1.1 101 Switching Protocols\r\n' +
    'Upgrade: websocket\r\n' +
    'Connection: Upgrade\r\n' +
    'Sec-WebSocket-Accept: ' + accept + '\r\n\r\n'
  );
  socket.setNoDelay(true);

  const conn = {
    socket,
    buffer: Buffer.alloc(0),
    fragments: [],
    fragOpcode: 0,
    room: null,
    role: null,
    id: 0,
    name: '',
    closed: false,
    cleaned: false,
  };
  socket.on('data', (chunk) => {
    if (conn.closed) {
      return;
    }
    conn.buffer = conn.buffer.length ? Buffer.concat([conn.buffer, chunk]) : chunk;
    if (conn.buffer.length > MAX_PAYLOAD * 4) {
      closeConn(conn, 1009);
      return;
    }
    processFrames(conn);
  });
  socket.on('close', () => cleanup(conn));
  socket.on('error', () => cleanup(conn));
});

// 每 30 秒清理一次空房间（防御性；正常关闭时已即时清理）
setInterval(() => {
  for (const [key, room] of rooms) {
    if (!room.host && room.guests.size === 0) {
      rooms.delete(key);
    }
  }
}, 30000).unref();

server.listen(PORT, '0.0.0.0', () => {
  log(`videocapture meeting relay listening on :${PORT}`);
});
