// The raw Chrome DevTools Protocol client the tests of the UI main screen's listener share: HTTP and WebSocket by hand over `net`, so it can
// also send what no library would (unmasked frames, oversized lengths, fragments, bad keys, a refused Host and Origin), and the editor's half
// (project/addons/cdp_test/plugin.gd) through files in CDP_TEST_DIR. Prints "[CDP-TEST] PASS|FAIL <name> <detail>" per check.
import net from 'node:net';
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';

export const DIR = process.argv[2];
// The port and target id of the listener the client talks to (set from ready.json by the test, and again when it moves).
export const ctx = { port: 0, target: '' };
export const stats = { passes: 0, failures: 0 };
export function check(name, ok, detail = '') {
	console.log(`[CDP-TEST] ${ok ? 'PASS' : 'FAIL'} ${name} ${ok ? '' : detail}`);
	if (ok) stats.passes++; else stats.failures++;
}
export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// ---- The editor's side ----
let seq = 0;
export async function editor(cmd) {
	const n = ++seq;
	const out = path.join(DIR, 'out.json');
	try { fs.unlinkSync(out); } catch (e) { /* none */ }
	const tmp = path.join(DIR, 'cmd.tmp');
	fs.writeFileSync(tmp, JSON.stringify({ ...cmd, seq: n }));
	fs.renameSync(tmp, path.join(DIR, 'cmd.json'));
	for (let i = 0; i < 400; i++) {
		await sleep(50);
		try {
			const r = JSON.parse(fs.readFileSync(out, 'utf8'));
			if (r.seq === n) return r;
		} catch (e) { /* not there yet */ }
	}
	throw new Error('the editor did not answer ' + JSON.stringify(cmd));
}

// ---- HTTP ----
// Sends raw bytes, collects everything until the server closes (or `wait` ms pass), parses one response.
export function rawHttp(bytes, { wait = 3000, port = ctx.port, keepOpen = false } = {}) {
	return new Promise((resolve) => {
		const s = net.connect(port, '127.0.0.1');
		const chunks = [];
		let closed = false;
		const done = () => {
			const buf = Buffer.concat(chunks);
			const text = buf.toString('latin1');
			const end = text.indexOf('\r\n\r\n');
			const head = end >= 0 ? text.slice(0, end) : text;
			const lines = head.split('\r\n');
			const headers = {};
			for (const l of lines.slice(1)) { const i = l.indexOf(':'); if (i > 0) headers[l.slice(0, i).toLowerCase()] = l.slice(i + 1).trim(); }
			const m = /^HTTP\/1\.1 (\d+)/.exec(lines[0] || '');
			resolve({ status: m ? +m[1] : 0, headers, body: end >= 0 ? text.slice(end + 4) : '', closed, raw: buf, socket: s });
		};
		s.on('data', (d) => chunks.push(d));
		s.on('close', () => { closed = true; clearTimeout(t); done(); });
		s.on('error', () => { /* a reset is a close */ });
		const t = setTimeout(() => { if (!keepOpen) s.destroy(); else done(); }, wait);
		s.on('connect', () => { s.write(bytes); });
	});
}
export function get(pathname, headers = {}, opts = {}) {
	const h = { Host: `127.0.0.1:${ctx.port}`, ...headers };
	let req = `GET ${pathname} HTTP/1.1\r\n`;
	for (const [k, v] of Object.entries(h)) if (v !== null) req += `${k}: ${v}\r\n`;
	req += '\r\n';
	return rawHttp(req, opts);
}

// ---- WebSocket ----
export function frame(opcode, payload, { fin = true, mask = true, rsv = 0, lenForm = 'auto' } = {}) {
	const p = Buffer.isBuffer(payload) ? payload : Buffer.from(payload);
	const head = [(fin ? 0x80 : 0) | (rsv << 4) | opcode];
	const mbit = mask ? 0x80 : 0;
	if (lenForm === 'auto') lenForm = p.length < 126 ? 'short' : p.length < 65536 ? '16' : '64';
	if (lenForm === 'short') head.push(mbit | p.length);
	else if (lenForm === '16') head.push(mbit | 126, p.length >> 8, p.length & 255);
	else { head.push(mbit | 127); const b = Buffer.alloc(8); b.writeBigUInt64BE(BigInt(p.length)); head.push(...b); }
	const key = crypto.randomBytes(4);
	const out = [Buffer.from(head)];
	if (mask) { out.push(key); out.push(Buffer.from(p.map((v, i) => v ^ key[i & 3]))); } else out.push(p);
	return Buffer.concat(out);
}
// A header claiming `length` bytes, with no payload behind it.
export function frameHeaderOnly(opcode, length64) {
	const b = Buffer.alloc(14);
	b[0] = 0x80 | opcode; b[1] = 0x80 | 127; b.writeBigUInt64BE(BigInt(length64), 2);
	b.writeUInt32BE(0x01020304, 10);
	return b;
}

export class Ws {
	constructor(socket, leftover) {
		this.socket = socket; this.buf = leftover || Buffer.alloc(0); this.frames = []; this.events = []; this.pending = new Map();
		this.nextId = 1; this.closeCode = null; this.closed = false; this.waiters = [];
		socket.on('data', (d) => { this.buf = Buffer.concat([this.buf, d]); this._parse(); });
		socket.on('close', () => { this.closed = true; this._wake(); });
		socket.on('error', () => {});
		this._parse();
	}
	_wake() { const w = this.waiters; this.waiters = []; for (const f of w) f(); }
	_parse() {
		for (;;) {
			if (this.buf.length < 2) break;
			let len = this.buf[1] & 0x7f, off = 2;
			if (len === 126) { if (this.buf.length < 4) break; len = this.buf.readUInt16BE(2); off = 4; }
			else if (len === 127) { if (this.buf.length < 10) break; len = Number(this.buf.readBigUInt64BE(2)); off = 10; }
			if (this.buf.length < off + len) break;
			const opcode = this.buf[0] & 0x0f;
			const payload = this.buf.subarray(off, off + len);
			this.buf = this.buf.subarray(off + len);
			if (opcode === 8) { this.closeCode = payload.length >= 2 ? payload.readUInt16BE(0) : 1005; }
			else if (opcode === 10) this.frames.push({ opcode, payload: Buffer.from(payload) });
			else if (opcode === 1) {
				const m = JSON.parse(payload.toString('utf8'));
				if (m.id !== undefined && this.pending.has(m.id)) { this.pending.get(m.id)(m); this.pending.delete(m.id); }
				else if (m.method) this.events.push(m);
				else this.frames.push({ opcode, message: m });
			}
		}
		this._wake();
	}
	send(buf) { this.socket.write(buf); }
	sendJson(obj) { this.send(frame(1, JSON.stringify(obj))); }
	rpc(method, params, timeout = 4000) {
		const id = this.nextId++;
		return new Promise((resolve, reject) => {
			const t = setTimeout(() => reject(new Error('no reply to ' + method)), timeout);
			this.pending.set(id, (m) => { clearTimeout(t); resolve(m); });
			this.sendJson({ id, method, params });
		});
	}
	async until(cond, timeout = 4000) {
		const end = Date.now() + timeout;
		while (!cond()) {
			if (Date.now() > end) return false;
			await new Promise((r) => { this.waiters.push(r); setTimeout(r, 100); });
		}
		return true;
	}
	async waitEvent(method, timeout = 4000, from = 0) {
		let found = null;
		const ok = await this.until(() => { found = this.events.slice(from).find((e) => e.method === method); return !!found; }, timeout);
		return ok ? found : null;
	}
	async waitClose(timeout = 4000) { await this.until(() => this.closed || this.closeCode !== null, timeout); return this.closeCode; }
	end() { this.socket.destroy(); }
}

export function handshakeRequest({ id = ctx.target, path = '', key = crypto.randomBytes(16).toString('base64'), headers = {}, version = '13' } = {}) {
	const h = { Host: `127.0.0.1:${ctx.port}`, Upgrade: 'websocket', Connection: 'Upgrade', 'Sec-WebSocket-Key': key, 'Sec-WebSocket-Version': version, ...headers };
	let req = `GET ${path || '/devtools/page/' + id} HTTP/1.1\r\n`;
	for (const [k, v] of Object.entries(h)) if (v !== null) req += `${k}: ${v}\r\n`;
	return req + '\r\n';
}
// Upgrades; returns {ws, status}. `after` bytes are sent in the same write as the request.
export async function wsConnect(opts = {}, after = Buffer.alloc(0)) {
	const key = opts.key ?? crypto.randomBytes(16).toString('base64');
	const req = handshakeRequest({ ...opts, key });
	return new Promise((resolve) => {
		const s = net.connect(ctx.port, '127.0.0.1');
		s.setNoDelay(true);
		let buf = Buffer.alloc(0);
		let settled = false;
		const finish = (r) => { if (!settled) { settled = true; resolve(r); } };
		s.on('error', () => {});
		s.on('close', () => finish({ status: 0, ws: null, closed: true, raw: buf }));
		const onData = (d) => {
			buf = Buffer.concat([buf, d]);
			const end = buf.indexOf('\r\n\r\n');
			if (end < 0) return;
			s.off('data', onData);
			const head = buf.subarray(0, end).toString('latin1');
			const status = +/^HTTP\/1\.1 (\d+)/.exec(head)[1];
			const rest = buf.subarray(end + 4);
			if (status === 101) {
				const accept = /sec-websocket-accept: (.*)/i.exec(head)?.[1]?.trim();
				const want = crypto.createHash('sha1').update(key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64');
				finish({ status, ws: new Ws(s, rest), acceptOk: accept === want, head });
			} else {
				finish({ status, ws: null, head, raw: buf, socket: s });
			}
		};
		s.on('data', onData);
		s.on('connect', () => s.write(Buffer.concat([Buffer.from(req), after])));
		setTimeout(() => finish({ status: -1, ws: null }), 6000);
	});
}
export async function open() {
	const r = await wsConnect();
	if (!r.ws) throw new Error('upgrade failed ' + r.status);
	return r.ws;
}
export async function alive(name) {
	const v = await get('/json/version');
	const ws = await open();
	const r = await ws.rpc('Browser.getVersion', {});
	ws.end();
	check(`still serving after: ${name}`, v.status === 200 && !!r.result?.product, `${v.status} ${JSON.stringify(r)}`);
}

// ---- Walks ----
export function find(node, pred) {
	if (pred(node)) return node;
	for (const c of node.children || []) { const f = find(c, pred); if (f) return f; }
	return null;
}
export const attr = (node, name) => { const a = node.attributes || []; for (let i = 0; i < a.length; i += 2) if (a[i] === name) return a[i + 1]; return undefined; };
export async function documentTree(ws) {
	const r = await ws.rpc('DOM.getDocument', { depth: -1 });
	return r.result.root;
}
export async function nodeIdOf(ws, id) {
	const root = await documentTree(ws);
	const n = find(root, (x) => attr(x, 'id') === id);
	return n ? n.nodeId : 0;
}
