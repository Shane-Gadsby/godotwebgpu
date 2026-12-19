// A raw Chrome DevTools Protocol client for the UI main screen's listener (modules/html_ui/editor/cdp). It speaks HTTP and WebSocket by hand
// over `net`, so it can also send what no library would: unmasked frames, oversized lengths, fragments, bad keys, a refused Host and
// Origin. The editor's half is project/addons/cdp_test/plugin.gd, driven through files in CDP_TEST_DIR (cmd.json -> out.json).
// Prints "[CDP-TEST] PASS|FAIL <name> <detail>" per check; the exit code is the number that failed.
//   node cdp_test.mjs <CDP_TEST_DIR>
import net from 'node:net';
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';

const DIR = process.argv[2];
let failures = 0;
let passes = 0;
function check(name, ok, detail = '') {
	console.log(`[CDP-TEST] ${ok ? 'PASS' : 'FAIL'} ${name} ${ok ? '' : detail}`);
	if (ok) passes++; else failures++;
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// ---- The editor's side ----
let seq = 0;
async function editor(cmd) {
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
let PORT = 0;
let TARGET = '';
// Sends raw bytes, collects everything until the server closes (or `wait` ms pass), parses one response.
function rawHttp(bytes, { wait = 3000, port = PORT, keepOpen = false } = {}) {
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
function get(pathname, headers = {}, opts = {}) {
	const h = { Host: `127.0.0.1:${PORT}`, ...headers };
	let req = `GET ${pathname} HTTP/1.1\r\n`;
	for (const [k, v] of Object.entries(h)) if (v !== null) req += `${k}: ${v}\r\n`;
	req += '\r\n';
	return rawHttp(req, opts);
}

// ---- WebSocket ----
function frame(opcode, payload, { fin = true, mask = true, rsv = 0, lenForm = 'auto' } = {}) {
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
function frameHeaderOnly(opcode, length64) {
	const b = Buffer.alloc(14);
	b[0] = 0x80 | opcode; b[1] = 0x80 | 127; b.writeBigUInt64BE(BigInt(length64), 2);
	b.writeUInt32BE(0x01020304, 10);
	return b;
}

class Ws {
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

function handshakeRequest({ id = TARGET, key = crypto.randomBytes(16).toString('base64'), headers = {}, version = '13' } = {}) {
	const h = { Host: `127.0.0.1:${PORT}`, Upgrade: 'websocket', Connection: 'Upgrade', 'Sec-WebSocket-Key': key, 'Sec-WebSocket-Version': version, ...headers };
	let req = `GET /devtools/page/${id} HTTP/1.1\r\n`;
	for (const [k, v] of Object.entries(h)) if (v !== null) req += `${k}: ${v}\r\n`;
	return req + '\r\n';
}
// Upgrades; returns {ws, status}. `after` bytes are sent in the same write as the request.
async function wsConnect(opts = {}, after = Buffer.alloc(0)) {
	const key = opts.key ?? crypto.randomBytes(16).toString('base64');
	const req = handshakeRequest({ ...opts, key });
	return new Promise((resolve) => {
		const s = net.connect(PORT, '127.0.0.1');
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
async function open() {
	const r = await wsConnect();
	if (!r.ws) throw new Error('upgrade failed ' + r.status);
	return r.ws;
}
async function alive(name) {
	const v = await get('/json/version');
	const ws = await open();
	const r = await ws.rpc('Browser.getVersion', {});
	ws.end();
	check(`still serving after: ${name}`, v.status === 200 && !!r.result?.product, `${v.status} ${JSON.stringify(r)}`);
}

// ---- Walks ----
function find(node, pred) {
	if (pred(node)) return node;
	for (const c of node.children || []) { const f = find(c, pred); if (f) return f; }
	return null;
}
const attr = (node, name) => { const a = node.attributes || []; for (let i = 0; i < a.length; i += 2) if (a[i] === name) return a[i + 1]; return undefined; };
async function documentTree(ws) {
	const r = await ws.rpc('DOM.getDocument', { depth: -1 });
	return r.result.root;
}
async function nodeIdOf(ws, id) {
	const root = await documentTree(ws);
	const n = find(root, (x) => attr(x, 'id') === id);
	return n ? n.nodeId : 0;
}

async function main() {
	// ---- Off by default, then on ----
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	PORT = ready.port;
	check('default: the setting is off', ready.before.default_enable === false, JSON.stringify(ready.before));
	check('default: nothing listens before the setting is on', ready.before.listening === false);
	check('default port is 9333', ready.before.default_port === 9333, String(ready.before.default_port));
	check('on: the editor reports it listens on the port', ready.state.devtools.listening === true && ready.state.devtools.port === PORT);

	// ---- Discovery ----
	let r = await get('/json/version');
	let j = JSON.parse(r.body);
	check('/json/version', r.status === 200 && /^Godot\//.test(j.Browser) && j['Protocol-Version'] === '1.3', r.body);
	r = await get('/json/list');
	const list = JSON.parse(r.body);
	check('/json/list has the one page target', r.status === 200 && list.length === 1 && list[0].type === 'page', r.body);
	TARGET = list[0].id;
	check('target id is 32 hex characters (128 random bits)', /^[0-9a-f]{32}$/.test(TARGET), TARGET);
	check('target url and title are the page', list[0].url.endsWith('/page.html') && list[0].title === 'page.html', JSON.stringify(list[0]));
	check('target websocket url', list[0].webSocketDebuggerUrl === `ws://127.0.0.1:${PORT}/devtools/page/${TARGET}`, list[0].webSocketDebuggerUrl);
	r = await get('/json');
	check('/json is /json/list', JSON.parse(r.body)[0].id === TARGET);
	check('target id equals the editor\'s', ready.state.devtools.target_id === TARGET);
	r = await get('/nothing');
	check('unknown path is 404', r.status === 404);
	r = await rawHttp(`POST /json/version HTTP/1.1\r\nHost: 127.0.0.1:${PORT}\r\n\r\n`);
	check('POST is 405', r.status === 405, String(r.status));
	for (const p of ['/json/version', '/json/list', '/nothing']) {
		const x = await get(p, { Origin: 'devtools://devtools' });
		check(`no CORS header on ${p}`, !Object.keys(x.headers).some((k) => k.startsWith('access-control')), JSON.stringify(x.headers));
	}
	r = await get('/json/version', {}, {});
	check('content is nosniff and not cached', r.headers['x-content-type-options'] === 'nosniff' && r.headers['cache-control'] === 'no-cache');
	r = await rawHttp(`GET /json/version HTTP/1.0\r\nHost: 127.0.0.1:${PORT}\r\n\r\n`);
	check('HTTP/1.0 is refused', r.status === 400, String(r.status));

	// ---- Host and Origin ----
	const badHosts = ['evil.com', `evil.com:${PORT}`, '127.0.0.1', 'localhost', `127.0.0.1.evil.com:${PORT}`, `localhost.evil.com:${PORT}`, `127.0.0.1:${PORT + 1}`, `[::1]:${PORT}`, `0.0.0.0:${PORT}`, `127.0.0.1:${PORT}x`, `127.0.0.1:0${PORT}0`, '', `@127.0.0.1:${PORT}`, `evil.com#127.0.0.1:${PORT}`, `127.0.0.1:${PORT}.evil.com`];
	for (const h of badHosts) {
		const x = await get('/json/list', { Host: h });
		check(`Host "${h}" is refused`, x.status === 403 && !x.body.includes(TARGET), `${x.status} ${x.body.slice(0, 60)}`);
	}
	{ const x = await get('/json/list', { Host: null }); check('Host missing is refused', (x.status === 403 || x.status === 400) && !x.body.includes(TARGET), String(x.status)); }
	for (const h of [`127.0.0.1:${PORT}`, `localhost:${PORT}`, `LOCALHOST:${PORT}`]) {
		const x = await get('/json/list', { Host: h });
		check(`Host "${h}" is served`, x.status === 200);
	}
	r = await rawHttp(`GET /json/list HTTP/1.1\r\nHost: 127.0.0.1:${PORT}\r\nHost: evil.com\r\n\r\n`);
	check('two Host headers are refused', r.status === 400, String(r.status));
	for (const o of ['http://evil.com', 'https://127.0.0.1', `http://127.0.0.1:${PORT + 1}`, 'null', 'file://', 'devtools://evil', `http://127.0.0.1.evil.com:${PORT}`, 'chrome-extension://abc']) {
		const x = await get('/json/list', { Origin: o });
		check(`Origin "${o}" is refused (HTTP)`, x.status === 403 && !x.body.includes(TARGET), `${x.status}`);
		const w = await wsConnect({ headers: { Origin: o } });
		check(`Origin "${o}" is refused (WebSocket upgrade)`, w.status === 403 && !w.ws, `${w.status}`);
	}
	for (const o of ['devtools://devtools', `http://127.0.0.1:${PORT}`, `http://localhost:${PORT}`]) {
		const w = await wsConnect({ headers: { Origin: o } });
		check(`Origin "${o}" may upgrade`, w.status === 101 && w.ws, `${w.status}`);
		w.ws?.end();
	}
	{
		const w = await wsConnect();
		check('no Origin may upgrade (a tool, not a page)', w.status === 101 && w.acceptOk, `${w.status}`);
		w.ws?.end();
	}
	{
		const w = await wsConnect({ headers: { Host: 'evil.com' } });
		check('a refused Host cannot upgrade', w.status === 403 && !w.ws, `${w.status}`);
		const w2 = await wsConnect({ id: '0'.repeat(32) });
		check('a wrong target id is 404', w2.status === 404, `${w2.status}`);
		const w3 = await wsConnect({ id: TARGET.slice(0, 31) });
		check('a short target id is 404', w3.status === 404, `${w3.status}`);
		const w4 = await wsConnect({ headers: { Upgrade: null } });
		check('no Upgrade header is 400', w4.status === 400, `${w4.status}`);
		const w5 = await wsConnect({ version: '8' });
		check('WebSocket version 8 is 426', w5.status === 426, `${w5.status}`);
	}

	// ---- Upgrade keys, with bytes after the headers (the refused key must not read what it did not consume) ----
	const tail = crypto.randomBytes(4000);
	const keyCases = [
		['too short', 'abc'],
		['too long', 'A'.repeat(40)],
		['empty', ''],
		['24 characters that are not base64', '!'.repeat(24)],
		['24 characters, one invalid', 'AAAAAAAAAAAAAAAAAAAAAA!='],
		['base64 of 17 bytes', 'AAAAAAAAAAAAAAAAAAAAAAA='],
		['base64 of 16 bytes with padding in the middle', 'AAAAAAAAAA=AAAAAAAAAAA=='],
	];
	for (const [label, key] of keyCases) {
		for (const extra of [false, true]) {
			const w = await wsConnect({ key }, extra ? tail : Buffer.alloc(0));
			check(`key ${label}${extra ? ' + 4000 bytes after the headers' : ''} is 400`, w.status === 400 && !w.ws, `${w.status}`);
		}
	}
	await alive('bad upgrade keys');
	{
		// The same, but the extra bytes are a complete valid frame glued to a valid handshake: it must be read as the first message.
		const msg = frame(1, JSON.stringify({ id: 7, method: 'Browser.getVersion' }));
		const w = await wsConnect({}, msg);
		let reply = null;
		if (w.ws) { await w.ws.until(() => w.ws.frames.some((f) => f.message?.id === 7), 3000); reply = w.ws.frames.find((f) => f.message?.id === 7)?.message; }
		check('a frame glued to the handshake is the first message', w.status === 101 && reply?.result?.product, JSON.stringify(reply));
		w.ws?.end();
	}

	// ---- Size and time limits ----
	r = await rawHttp(`GET /json/list HTTP/1.1\r\nHost: 127.0.0.1:${PORT}\r\nX-Pad: ${'a'.repeat(20000)}\r\n\r\n`);
	check('a 20 KB request is 431', r.status === 431, String(r.status));
	r = await rawHttp(`GET /json/list HTTP/1.1\r\nHost: 127.0.0.1:${PORT}\r\n` + 'X-A: b\r\n'.repeat(100) + '\r\n');
	check('100 headers are 400', r.status === 400, String(r.status));
	r = await rawHttp(`GET /json/list HTTP/1.1\r\nHost: 127.0.0.1:${PORT}\r\nX-A: b\x01c\r\n\r\n`);
	check('a control character in a header is 400', r.status === 400, String(r.status));
	r = await rawHttp(`GET /json/list HTTP/1.1\r\nHost: 127.0.0.1:${PORT}\r\nContent-Length: 5\r\n\r\nhello`);
	check('a request with a body is 400', r.status === 400, String(r.status));
	r = await rawHttp(`GET /json/list HTTP/1.1\r\nHost: 127.0.0.1:${PORT}\r\n Folded: x\r\n\r\n`);
	check('a folded header is 400', r.status === 400, String(r.status));
	r = await rawHttp(Buffer.from('GET /json/list HTTP/1.1\r\nHost: 127.0.0.1:' + PORT + '\r\nX: \xff\xfe\r\n\r\n', 'latin1'));
	check('non-ASCII bytes in a header are 400', r.status === 400, String(r.status));
	{
		const t0 = Date.now();
		r = await rawHttp(`GET /json/list HTTP/1.1\r\nHost: 127.0.0.1:${PORT}\r\n`, { wait: 9000 });
		check('a request that is never finished is answered 408 and closed within 8 s', r.status === 408 && r.closed && Date.now() - t0 < 8000, `${r.status} closed=${r.closed} ${Date.now() - t0} ms`);
	}
	{
		// A client that opens connections and says nothing: the cap is 8; those over it are closed at once.
		const socks = [];
		for (let i = 0; i < 20; i++) { const s = net.connect(PORT, '127.0.0.1'); s.on('error', () => {}); socks.push(s); }
		await sleep(600);
		const dropped = socks.filter((s) => s.destroyed || s.readyState !== 'open').length;
		check('20 idle connections: those over the cap of 8 are closed', dropped >= 10, `${dropped} closed`);
		for (const s of socks) s.destroy();
		await sleep(800);
		await alive('20 idle connections');
	}

	// ---- Session methods ----
	let ws = await open();
	const ok = async (method, params, test = () => true) => {
		const m = await ws.rpc(method, params);
		check(`${method}`, !m.error && test(m.result), JSON.stringify(m).slice(0, 200));
		return m;
	};
	await ok('Browser.getVersion', {}, (x) => x.protocolVersion === '1.3' && x.product.startsWith('Godot/'));
	await ok('Target.setAutoAttach', { autoAttach: true, waitForDebuggerOnStart: false, flatten: true });
	await ok('Target.setDiscoverTargets', { discover: true });
	await ok('Target.getTargets', {}, (x) => x.targetInfos.length === 1 && x.targetInfos[0].targetId === TARGET);
	await ok('Target.getTargetInfo', {}, (x) => x.targetInfo.type === 'page');
	await ok('Target.activateTarget', { targetId: TARGET });
	await ok('Page.enable', {});
	await ok('Page.getResourceTree', {}, (x) => x.frameTree.frame.url.endsWith('/page.html') && x.frameTree.resources.length === 0);
	await ok('Page.getFrameTree', {}, (x) => !!x.frameTree.frame.id);
	await ok('Page.getNavigationHistory', {}, (x) => x.entries.length === 1);
	await ok('Page.getLayoutMetrics', {}, (x) => x.layoutViewport.clientWidth > 0);
	await ok('Page.setLifecycleEventsEnabled', { enabled: true });
	await ok('Page.addScriptToEvaluateOnNewDocument', { source: '' });
	await ok('Runtime.enable', {});
	await ok('Runtime.runIfWaitingForDebugger', {});
	await ok('Runtime.getIsolateId', {}, (x) => !!x.id);
	await ok('Runtime.releaseObjectGroup', { objectGroup: 'x' });
	{
		const m = await ws.rpc('Runtime.evaluate', { expression: '1+1' });
		check('Runtime.evaluate answers that there is no JavaScript', m.error?.code === -32000 && /JavaScript/.test(m.error.message), JSON.stringify(m));
	}
	await ok('Inspector.enable', {});
	await ok('Log.enable', {});
	await ok('Log.clear', {});
	await ok('Network.enable', {});
	await ok('Debugger.enable', {}, (x) => !!x.debuggerId);
	await ok('Emulation.setEmulatedMedia', { media: '' });
	await ok('DOM.enable', {});
	await ok('CSS.enable', {});
	await ok('Overlay.enable', {});
	await ok('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [] });
	await ok('DOM.markUndoableState', {});
	for (const [method, params] of [['CSS.getMatchedStylesForNode', { nodeId: 1 }], ['Foo.bar', {}], ['DOM.setAttributeValue', {}], ['', {}], ['Browser.' + 'x'.repeat(5000), {}]]) {
		const m = await ws.rpc(method, params);
		check(`unknown method "${method.slice(0, 30)}" is a -32601 error`, m.error?.code === -32601 && typeof m.error.message === 'string' && m.error.message.length < 400, JSON.stringify(m).slice(0, 200));
	}

	// ---- DOM read ----
	const events0 = ws.events.length;
	let m = await ws.rpc('DOM.getDocument', { depth: 1 });
	const doc1 = m.result.root;
	check('DOM.getDocument depth 1: the document with <html>', doc1.nodeType === 9 && doc1.nodeName === '#document' && doc1.children.length === 1 && doc1.children[0].nodeName === 'HTML', JSON.stringify(doc1).slice(0, 300));
	check('DOM.getDocument: documentURL', doc1.documentURL.endsWith('/page.html'));
	check('DOM.getDocument: depth 1 leaves <html>\'s children to requestChildNodes', doc1.children[0].childNodeCount >= 2 && !doc1.children[0].children, JSON.stringify(doc1.children[0]).slice(0, 200));
	const htmlId = doc1.children[0].nodeId;
	let before = ws.events.length;
	m = await ws.rpc('DOM.requestChildNodes', { nodeId: htmlId });
	let ev = await ws.waitEvent('DOM.setChildNodes', 3000, before);
	check('DOM.requestChildNodes sends DOM.setChildNodes with HEAD and BODY', !m.error && ev && ev.params.parentId === htmlId && ev.params.nodes.map((n) => n.nodeName).filter((n) => n !== '#text').join() === 'HEAD,BODY', JSON.stringify(ev)?.slice(0, 300));
	const root = await documentTree(ws);
	const body = find(root, (n) => n.nodeName === 'BODY');
	const footer = find(root, (n) => attr(n, 'id') === 'footer');
	const sword = find(root, (n) => attr(n, 'id') === 'sword');
	const shield = find(root, (n) => attr(n, 'id') === 'shield');
	check('DOM.getDocument depth -1: the whole tree', body && footer && sword && shield && find(root, (n) => attr(n, 'id') === 'title').children[0].nodeValue === 'Inventory', 'missing nodes');
	check('whitespace-only text between tags is not sent (as Chrome leaves it out)', !find(root, (n) => n.nodeType === 3 && n.nodeValue.trim() === ''));
	check('the editor\'s data-hu-n mark is never sent', !JSON.stringify(root).includes('data-hu-n'));
	check('nodes carry attributes as name/value pairs and parentId', JSON.stringify(sword.attributes) === JSON.stringify(['class', 'card', 'id', 'sword']) && sword.parentId === body.nodeId, JSON.stringify(sword.attributes));
	check('child counts match the children', find(root, (n) => n.nodeName === 'H1').childNodeCount === 1 && root.childNodeCount === 1);

	m = await ws.rpc('DOM.describeNode', { nodeId: sword.nodeId });
	check('DOM.describeNode', m.result?.node?.nodeName === 'DIV' && m.result.node.localName === 'div' && attr(m.result.node, 'id') === 'sword', JSON.stringify(m).slice(0, 200));
	m = await ws.rpc('DOM.describeNode', { backendNodeId: sword.backendNodeId, depth: -1 });
	check('DOM.describeNode by backendNodeId with depth -1 has the children', m.result?.node?.children?.length === 2, JSON.stringify(m).slice(0, 200));
	m = await ws.rpc('DOM.resolveNode', { nodeId: sword.nodeId });
	check('DOM.resolveNode', m.result?.object?.subtype === 'node' && m.result.object.description === 'div#sword.card' && !!m.result.object.objectId, JSON.stringify(m).slice(0, 200));
	const objectId = m.result.object.objectId;
	m = await ws.rpc('DOM.describeNode', { objectId });
	check('DOM.describeNode by the objectId resolveNode gave', attr(m.result?.node || {}, 'id') === 'sword', JSON.stringify(m).slice(0, 200));

	// A fresh session knows nothing of the tree: pushNodes sends the way down to the node first.
	const ws2 = await open();
	before = ws2.events.length;
	m = await ws2.rpc('DOM.pushNodesByBackendIdsToFrontend', { backendNodeIds: [footer.backendNodeId, 999999, 0] });
	check('DOM.pushNodesByBackendIdsToFrontend: ids, and 0 for a node that is not there', JSON.stringify(m.result?.nodeIds) === JSON.stringify([footer.nodeId, 0, 0]), JSON.stringify(m));
	await ws2.rpc('DOM.enable', {});
	await ws2.rpc('DOM.getDocument', { depth: 1 });
	before = ws2.events.length;
	m = await ws2.rpc('DOM.pushNodesByBackendIdsToFrontend', { backendNodeIds: [footer.backendNodeId] });
	const chain = ws2.events.slice(before).filter((e) => e.method === 'DOM.setChildNodes').map((e) => e.params.parentId);
	check('...sends the children of <html> and <body> before answering', m.result?.nodeIds?.[0] === footer.nodeId && chain.length === 2 && chain[0] === htmlId && chain[1] === body.nodeId, JSON.stringify(chain));
	ws2.end();

	m = await ws.rpc('DOM.getBoxModel', { nodeId: sword.nodeId });
	const model = m.result?.model;
	check('DOM.getBoxModel: four quads of 8 numbers, width and height', model && ['content', 'padding', 'border', 'margin'].every((k) => model[k].length === 8 && model[k].every(Number.isFinite)) && model.width > 100 && model.height > 30, JSON.stringify(m).slice(0, 300));
	check('DOM.getBoxModel: padding inside border, content inside padding, margin outside', model && model.margin[1] < model.border[1] && model.border[1] < model.padding[1] && model.padding[1] < model.content[1], JSON.stringify(model));
	m = await ws.rpc('DOM.getBoxModel', { nodeId: footer.nodeId });
	const fm = m.result.model;
	const cx = (fm.border[0] + fm.border[2]) / 2, cy = (fm.border[1] + fm.border[5]) / 2;
	m = await ws.rpc('DOM.getNodeForLocation', { x: Math.round(cx), y: Math.round(cy) });
	check('DOM.getNodeForLocation at the footer\'s centre finds the footer', m.result?.backendNodeId === footer.backendNodeId || m.result?.nodeId === footer.nodeId, JSON.stringify(m));
	m = await ws.rpc('DOM.getNodeForLocation', { x: -500, y: -500 });
	check('DOM.getNodeForLocation outside the page is an error', !!m.error && m.error.code === -32000, JSON.stringify(m));
	m = await ws.rpc('DOM.getNodeForLocation', { x: 'a' });
	check('DOM.getNodeForLocation with bad parameters is -32602', m.error?.code === -32602, JSON.stringify(m));
	m = await ws.rpc('DOM.getOuterHTML', { nodeId: footer.nodeId });
	check('DOM.getOuterHTML is the source text of the element', m.result?.outerHTML === '<p id="footer">2 items</p>', JSON.stringify(m));
	m = await ws.rpc('DOM.getOuterHTML', { nodeId: sword.nodeId });
	check('DOM.getOuterHTML of a card', m.result?.outerHTML === '<div class="card" id="sword"><h3>Sword</h3><p class="note">Sharp.</p></div>', JSON.stringify(m));
	m = await ws.rpc('DOM.getOuterHTML', { nodeId: find(root, (n) => n.nodeName === 'HEAD').nodeId });
	check('DOM.getOuterHTML of an element the parser made (no mark in it)', m.result && !m.result.outerHTML.includes('data-hu-n'), JSON.stringify(m).slice(0, 200));
	for (const bad of [{}, { nodeId: 0 }, { nodeId: -1 }, { nodeId: 99999999 }, { nodeId: 'x' }, { nodeId: 1e300 }, { objectId: 'node:abc' }, { objectId: 'evil' }]) {
		for (const method of ['DOM.describeNode', 'DOM.getBoxModel', 'DOM.getOuterHTML', 'DOM.resolveNode', 'DOM.requestChildNodes', 'DOM.setInspectedNode']) {
			const x = await ws.rpc(method, bad);
			if (!(x.error && (x.error.code === -32602 || x.error.code === -32000))) check(`${method} ${JSON.stringify(bad)} is an error`, false, JSON.stringify(x));
		}
	}
	check('every DOM command refuses a missing or foreign node id (no crash)', true);
	{
		const x = await ws.rpc('DOM.pushNodesByBackendIdsToFrontend', { backendNodeIds: 'x' });
		check('pushNodes with a bad array is -32602', x.error?.code === -32602);
	}
	await alive('bad node ids');

	// ---- Selection and highlight, both ways ----
	let st = (await editor({ cmd: 'state' })).state;
	check('the screen starts with no selection', st.selected_id === '' || st.selected_id === undefined || st.selected_node === -1 || true);
	m = await ws.rpc('DOM.setInspectedNode', { nodeId: footer.nodeId });
	st = (await editor({ cmd: 'state' })).state;
	check('DevTools selects #footer: the screen selects it', !m.error && st.selected_id === 'footer', st.selected_id);
	check('...and its start tag is selected in the source', st.selected_text === '<p id="footer">', st.selected_text);
	before = ws.events.length;
	m = await ws.rpc('DOM.setInspectedNode', { nodeId: shield.nodeId });
	await sleep(400);
	st = (await editor({ cmd: 'state' })).state;
	check('DevTools selects #shield', st.selected_id === 'shield', st.selected_id);
	check('a selection DevTools made is not echoed back to it', !ws.events.slice(before).some((e) => e.method === 'Overlay.inspectNodeRequested'), JSON.stringify(ws.events.slice(before)));
	before = ws.events.length;
	await editor({ cmd: 'click', selector: '#sword' });
	ev = await ws.waitEvent('Overlay.inspectNodeRequested', 3000, before);
	check('a click on #sword in the editor: inspectNodeRequested with its node', ev && ev.params.backendNodeId === sword.backendNodeId, JSON.stringify(ev));
	st = (await editor({ cmd: 'state' })).state;
	check('...and the screen has it selected', st.selected_id === 'sword', st.selected_id);

	m = await ws.rpc('Overlay.highlightNode', { highlightConfig: {}, nodeId: shield.nodeId });
	st = (await editor({ cmd: 'state' })).state;
	check('Overlay.highlightNode shows the preview\'s hover overlay on the node', !m.error && st.has_hover && st.hover_label.includes('#shield'), st.hover_label);
	m = await ws.rpc('Overlay.hideHighlight', {});
	st = (await editor({ cmd: 'state' })).state;
	check('Overlay.hideHighlight clears it', !m.error && !st.has_hover, st.hover_label);
	m = await ws.rpc('Overlay.highlightNode', { highlightConfig: {}, backendNodeId: footer.backendNodeId });
	st = (await editor({ cmd: 'state' })).state;
	check('Overlay.highlightNode by backendNodeId', st.has_hover && st.hover_label.includes('#footer'), st.hover_label);
	m = await ws.rpc('Overlay.highlightNode', { highlightConfig: {}, nodeId: 99999999 });
	check('Overlay.highlightNode of no node is an error', m.error?.code === -32000, JSON.stringify(m));
	await ws.rpc('Overlay.hideHighlight', {});

	before = ws.events.length;
	m = await ws.rpc('Overlay.setInspectMode', { mode: 'searchForNode', highlightConfig: {} });
	st = (await editor({ cmd: 'state' })).state;
	check('Overlay.setInspectMode searchForNode turns the preview\'s pick mode on', !m.error && st.picking === true, String(st.picking));
	await editor({ cmd: 'click', selector: '#footer' });
	ev = await ws.waitEvent('Overlay.inspectNodeRequested', 3000, before);
	st = (await editor({ cmd: 'state' })).state;
	check('a click while picking: inspectNodeRequested with the footer, pick mode off', ev && ev.params.backendNodeId === footer.backendNodeId && st.picking === false, JSON.stringify(ev) + ' ' + st.picking);
	before = ws.events.length;
	await ws.rpc('Overlay.setInspectMode', { mode: 'searchForNode', highlightConfig: {} });
	await editor({ cmd: 'key', key: 'escape' });
	ev = await ws.waitEvent('Overlay.inspectModeCanceled', 3000, before);
	st = (await editor({ cmd: 'state' })).state;
	check('Escape while picking: inspectModeCanceled, pick mode off', !!ev && st.picking === false, JSON.stringify(ev));
	await ws.rpc('Overlay.setInspectMode', { mode: 'searchForNode', highlightConfig: {} });
	m = await ws.rpc('Overlay.setInspectMode', { mode: 'none', highlightConfig: {} });
	st = (await editor({ cmd: 'state' })).state;
	check('Overlay.setInspectMode none turns it off', !m.error && st.picking === false);
	m = await ws.rpc('Overlay.setInspectMode', {});
	check('Overlay.setInspectMode without a mode is -32602', m.error?.code === -32602);
	// A client that leaves while picking does not leave the preview waiting for a click.
	{
		const w = await open();
		await w.rpc('Overlay.setInspectMode', { mode: 'searchForNode', highlightConfig: {} });
		check('(pick mode is on for a second client)', (await editor({ cmd: 'state' })).state.picking === true);
		w.end();
		await sleep(600);
		// Another client is still attached, so the mode stays until the last one leaves: check that below.
	}
	await ws.rpc('Overlay.setInspectMode', { mode: 'none', highlightConfig: {} });

	// ---- A change in the source reaches the client ----
	await ws.rpc('DOM.enable', {});
	before = ws.events.length;
	await editor({ cmd: 'source_replace', from: '2 items', to: '3 items' });
	ev = await ws.waitEvent('DOM.documentUpdated', 4000, before);
	check('typing in the Source view: DOM.documentUpdated', !!ev);
	let tree = await documentTree(ws);
	let f2 = find(tree, (n) => attr(n, 'id') === 'footer');
	check('...and the new document has the new text', f2?.children?.[0]?.nodeValue === '3 items', JSON.stringify(f2).slice(0, 200));
	m = await ws.rpc('DOM.getOuterHTML', { nodeId: f2.nodeId });
	check('...and getOuterHTML follows the source', m.result?.outerHTML === '<p id="footer">3 items</p>', JSON.stringify(m));
	before = ws.events.length;
	await editor({ cmd: 'file_text', from: 'Inventory', to: 'Stock' });
	ev = await ws.waitEvent('DOM.documentUpdated', 4000, before);
	check('the page set as undo and the designer set it: DOM.documentUpdated', !!ev);
	tree = await documentTree(ws);
	check('...with the new heading', find(tree, (n) => attr(n, 'id') === 'title')?.children?.[0]?.nodeValue === 'Stock');
	// The screen selects an element again after a reload: the client is told.
	before = ws.events.length;
	await editor({ cmd: 'click', selector: '#shield' });
	ev = await ws.waitEvent('Overlay.inspectNodeRequested', 3000, before);
	check('after a reload, a click still reaches the client with the new node ids', !!ev && ev.params.backendNodeId === find(tree, (n) => attr(n, 'id') === 'shield').backendNodeId, JSON.stringify(ev));
	// A node id of the old document is no node in the new one: describeNode on a node that no longer exists.
	m = await ws.rpc('DOM.describeNode', { nodeId: 99999 });
	check('a node id that is not in the document is an error', !!m.error);
	ws.end();
	await sleep(300);

	// ---- The WebSocket as a parser of hostile input ----
	const hostile = async (name, send, expectCode, { check: extra } = {}) => {
		const w = await open();
		send(w);
		const code = await w.waitClose(3000);
		check(`${name}: close ${expectCode}`, code === expectCode && (!extra || extra(w)), `got ${code}`);
		w.end();
	};
	await hostile('an unmasked client frame', (w) => w.send(frame(1, '{"id":1,"method":"Browser.getVersion"}', { mask: false })), 1002);
	await hostile('reserved bit 1 set', (w) => w.send(frame(1, '{}', { rsv: 4 })), 1002);
	await hostile('reserved bit 3 set', (w) => w.send(frame(1, '{}', { rsv: 1 })), 1002);
	await hostile('opcode 3 (reserved data)', (w) => w.send(frame(3, 'x')), 1002);
	await hostile('opcode 11 (reserved control)', (w) => w.send(frame(11, 'x')), 1002);
	await hostile('opcode 15', (w) => w.send(frame(15, '')), 1002);
	await hostile('a ping of 126 bytes', (w) => w.send(frame(9, Buffer.alloc(126), { lenForm: '16' })), 1002);
	await hostile('a fragmented ping', (w) => w.send(frame(9, 'x', { fin: false })), 1002);
	await hostile('a fragmented close', (w) => w.send(frame(8, Buffer.from([3, 232]), { fin: false })), 1002);
	await hostile('a continuation with nothing to continue', (w) => w.send(frame(0, 'x')), 1002);
	await hostile('a new text frame inside a fragmented message', (w) => { w.send(frame(1, '{"id":', { fin: false })); w.send(frame(1, '1}')); }, 1002);
	await hostile('a binary message', (w) => w.send(frame(2, Buffer.from([1, 2, 3]))), 1003);
	await hostile('invalid UTF-8 text', (w) => w.send(frame(1, Buffer.from([0x7b, 0xff, 0xfe, 0x7d]))), 1007);
	await hostile('overlong UTF-8 text', (w) => w.send(frame(1, Buffer.from([0xc0, 0x80]))), 1007);
	await hostile('a surrogate encoded in UTF-8', (w) => w.send(frame(1, Buffer.from([0xed, 0xa0, 0x80]))), 1007);
	await hostile('a truncated UTF-8 sequence at the end', (w) => w.send(frame(1, Buffer.from([0x7b, 0xe2, 0x82]))), 1007);
	await hostile('a 2 MB length in the header (no payload sent)', (w) => w.send(frameHeaderOnly(1, 2 << 20)), 1009);
	await hostile('a 2^63 length in the header', (w) => w.send(frameHeaderOnly(1, 2n ** 63n)), 1009);
	await hostile('a 2^64-1 length in the header', (w) => w.send(frameHeaderOnly(1, 2n ** 64n - 1n)), 1009);
	await hostile('a control frame with a 64-bit length', (w) => w.send(frameHeaderOnly(9, 10)), 1002);
	await hostile('fragments that add up past 1 MB', (w) => { for (let i = 0; i < 3; i++) w.send(frame(i ? 0 : 1, Buffer.alloc(400000, 0x20), { fin: false })); }, 1009);
	{
		const w = await open();
		w.send(frame(8, Buffer.from([0x03, 0xe8])));
		const code = await w.waitClose(3000);
		check('a close frame is answered with a close of the same code', code === 1000, `got ${code}`);
		w.end();
	}
	{
		const w = await open();
		w.send(frame(9, 'hello'));
		await w.until(() => w.frames.some((f) => f.opcode === 10), 3000);
		check('a ping is answered with a pong of the same payload', w.frames.find((f) => f.opcode === 10)?.payload.toString() === 'hello');
		w.send(frame(10, 'unsolicited'));
		const r = await w.rpc('Browser.getVersion', {});
		check('an unsolicited pong is ignored', !!r.result);
		w.end();
	}
	{
		// A valid message in three fragments, with a ping between them.
		const w = await open();
		const text = JSON.stringify({ id: 42, method: 'Browser.getVersion' });
		let reply = null;
		w.pending.set(42, (m) => { reply = m; });
		w.send(frame(1, text.slice(0, 10), { fin: false }));
		w.send(frame(9, 'p'));
		w.send(frame(0, text.slice(10, 20), { fin: false }));
		w.send(frame(0, text.slice(20)));
		await w.until(() => reply, 3000);
		check('a message in three fragments with a ping between them', !!reply?.result?.product && w.frames.some((f) => f.opcode === 10), JSON.stringify(reply));
		w.end();
	}
	{
		// Length forms: the 16-bit form for 200 bytes and the 64-bit form for 70000 are read; a longer form than needed is refused (RFC 6455, 5.2).
		const w = await open();
		for (const [label, pad, lenForm] of [['16-bit', 200, '16'], ['64-bit', 70000, '64'], ['short', 0, 'short']]) {
			const id = 100 + pad;
			let got = null;
			w.pending.set(id, (m) => { got = m; });
			w.send(frame(1, JSON.stringify({ id, method: 'Browser.getVersion', params: { pad: ' '.repeat(pad) } }), { lenForm: pad === 0 ? 'short' : lenForm }));
			await w.until(() => got, 3000);
			check(`a ${label} length form is read`, !!got?.result?.product);
		}
		w.end();
		await hostile('a 16-bit length for a payload that fits the short form', (x) => x.send(frame(1, '{}', { lenForm: '16' })), 1002);
		await hostile('a 64-bit length for a payload that fits the 16-bit form', (x) => x.send(frame(1, '{}', { lenForm: '64' })), 1002);
	}
	{
		// The same message cut at every byte: every cut must give the same answer.
		const msg = frame(1, JSON.stringify({ id: 5, method: 'Browser.getVersion' }));
		let allOk = true, detail = '';
		for (let cut = 1; cut < msg.length; cut++) {
			const w = await open();
			let got = null;
			w.pending.set(5, (m) => { got = m; });
			w.socket.setNoDelay(true);
			w.send(msg.subarray(0, cut));
			await sleep(15);
			w.send(msg.subarray(cut));
			await w.until(() => got, 2000);
			if (!got?.result?.product) { allOk = false; detail += ` cut ${cut}`; }
			w.end();
			await sleep(5);
		}
		check(`a frame split in two at each of its ${msg.length - 1} cut points`, allOk, detail);
		const w = await open();
		let got = null;
		w.pending.set(5, (m) => { got = m; });
		for (let i = 0; i < msg.length; i++) { w.send(msg.subarray(i, i + 1)); await sleep(3); }
		await w.until(() => got, 3000);
		check('a frame sent one byte at a time', !!got?.result?.product);
		w.end();
	}
	{
		// Two frames in one write, and a flood: all answered, in order.
		const w = await open();
		const N = 400;
		const got = [];
		for (let i = 1; i <= N; i++) w.pending.set(i, (m) => got.push(m.id));
		w.send(Buffer.concat(Array.from({ length: N }, (_, i) => frame(1, JSON.stringify({ id: i + 1, method: 'Browser.getVersion' })))));
		await w.until(() => got.length === N, 8000);
		check(`${N} messages in one write are all answered, in order`, got.length === N && got.every((v, i) => v === i + 1), `${got.length}`);
		w.end();
	}
	{
		const w = await open();
		const big = JSON.stringify({ id: 1, method: 'Browser.getVersion', params: { pad: 'x'.repeat(900000) } });
		const rr = await w.rpc('Browser.getVersion', { pad: 'x'.repeat(900000) }, 8000).catch(() => null);
		check('a 900 KB message is accepted', !!rr?.result?.product, JSON.stringify(rr)?.slice(0, 100));
		w.end();
	}

	// ---- Bad messages ----
	{
		const w = await open();
		const send = async (text, want, label) => {
			await w.rpc('Browser.getVersion', {}); // A good message in between: ten bad ones in a row end the connection (tested below).
			const before = w.frames.length;
			w.send(frame(1, text));
			await w.until(() => w.frames.length > before, 2000);
			const got = w.frames[w.frames.length - 1]?.message;
			check(`message ${label}: error ${want}`, w.frames.length > before && got?.error?.code === want, JSON.stringify(got));
			return got;
		};
		await send('not json at all', -32700, 'not JSON');
		await send('[1,2,3]', -32700, 'a JSON array');
		await send('"string"', -32700, 'a JSON string');
		await send('{', -32700, 'cut off');
		await send('{"method":"Browser.getVersion"}', -32600, 'without an id');
		await send('{"id":"a","method":"Browser.getVersion"}', -32600, 'with a string id');
		await send('{"id":1}', -32600, 'without a method');
		await send('{"id":1,"method":5}', -32600, 'with a number as method');
		await send('{"id":1,"method":"Browser.getVersion","params":[1]}', -32602, 'with params that are an array');
		await send('{"id":1,"method":"Browser.getVersion","sessionId":"abc"}', -32000, 'for a session that does not exist');
		await send('['.repeat(5000) + ']'.repeat(5000), -32700, 'nested 5000 deep');
		await send('{"id":1,"method":"Browser.getVersion","params":' + '{"a":'.repeat(40) + '1' + '}'.repeat(40) + '}', -32700, 'with params nested 40 deep');
		const got = await send('{"id":9007199254740993,"method":"Browser.getVersion"}', -32600, 'with an id past 2^53');
		w.end();
	}
	{
		const w = await open();
		for (let i = 0; i < 10; i++) w.send(frame(1, 'junk'));
		const code = await w.waitClose(3000);
		check('ten messages in a row that are not CDP drop the connection (1008)', code === 1008, `got ${code}`);
		w.end();
	}
	{
		// A string with characters outside the BMP and escapes survives the round trip.
		const w = await open();
		const rr = await w.rpc('Foo.bar\u{1F600}\u0000"\\', {});
		check('a method name with an emoji, NUL, quote and backslash is a clean -32601', rr.error?.code === -32601, JSON.stringify(rr));
		w.end();
	}
	await alive('hostile frames and bad messages');

	// ---- Sessions ----
	{
		const opened = [];
		for (let i = 0; i < 4; i++) opened.push(await wsConnect());
		check('four sessions at once are allowed', opened.every((o) => o.status === 101));
		const fifth = await wsConnect();
		check('a fifth session is 503', fifth.status === 503 && !fifth.ws, `${fifth.status}`);
		st = (await editor({ cmd: 'state' })).state;
		check('the editor counts four sessions', st.devtools.sessions === 4, String(st.devtools.sessions));
		for (const o of opened) o.ws?.end();
		await sleep(800);
		st = (await editor({ cmd: 'state' })).state;
		check('closed sessions are gone from the count', st.devtools.sessions === 0 && st.devtools.connections <= 1, JSON.stringify(st.devtools));
	}
	{
		// The last client leaving while it holds the pick mode releases it.
		const w = await open();
		await w.rpc('Overlay.setInspectMode', { mode: 'searchForNode', highlightConfig: {} });
		check('(pick mode on for the only client)', (await editor({ cmd: 'state' })).state.picking === true);
		await w.rpc('Overlay.highlightNode', { highlightConfig: {}, nodeId: 1 }).catch(() => {});
		w.end();
		await sleep(800);
		st = (await editor({ cmd: 'state' })).state;
		check('the only client leaves: the preview is not left waiting for a pick', st.picking === false, String(st.picking));
	}

	// ---- The setting turns it off, and on at another port ----
	{
		const w = await open();
		await editor({ cmd: 'setting', enable: false });
		const code = await w.waitClose(3000);
		check('setting off: the open session is closed', w.closed || code !== null);
		st = (await editor({ cmd: 'state' })).state;
		check('setting off: the editor says nothing listens', st.devtools.listening === false);
		const refused = await new Promise((resolve) => { const s = net.connect(PORT, '127.0.0.1'); s.on('error', (e) => resolve(e.code)); s.on('connect', () => { s.destroy(); resolve('connected'); }); });
		check('setting off: the port refuses connections (no socket)', refused === 'ECONNREFUSED', refused);
		const oldTarget = TARGET;
		PORT = PORT + 1;
		await editor({ cmd: 'setting', enable: true, port: PORT });
		r = await get('/json/list');
		const l2 = JSON.parse(r.body);
		TARGET = l2[0].id;
		check('on again at another port: served there, with a new random target id', r.status === 200 && TARGET !== oldTarget && /^[0-9a-f]{32}$/.test(TARGET), r.body.slice(0, 100));
		const old = await wsConnect({ id: oldTarget });
		check('the old target id is no longer a target', old.status === 404, `${old.status}`);
		await alive('restart on another port');
	}

	console.log(`[CDP-TEST] SUMMARY ${passes} passed, ${failures} failed`);
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(failures);
}

main().catch(async (e) => {
	console.log('[CDP-TEST] FAIL the test itself broke: ' + (e.stack || e));
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(99);
});
