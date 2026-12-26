// DevTools on a RELEASE export (board task 655, the release half). inner.sh exported the project with the native release template four ways: `link`
// (html_ui/devtools/enable_in_release, the address of this editor's device link), `off` (the option off), `fake` (the address of a stand-in editor
// in this script) and `rogue` (made from a copy of the project this editor never saw, so the token is one it does not hold). A release template has
// no remote debugger: the game connects out to the editor over one WebSocket and proves the token, as the debug export does over the debugger.
import fs from 'node:fs';
import net from 'node:net';
import path from 'node:path';
import crypto from 'node:crypto';
import { spawn, spawnSync } from 'node:child_process';
import { DIR, ctx, stats, check, sleep, editor, get, wsConnect } from './cdp_client.mjs';

const PROJECT = process.env.CDP_TEST_PROJECT;
const OUT = process.env.LINK_OUT;
const LINK_PORT = Number(process.env.CDP_TEST_LINK_PORT);
const FAKE_PORT = Number(process.env.LINK_FAKE_PORT);
const css = () => fs.readFileSync(path.join(PROJECT, 'game.css'), 'utf8');
const list = async () => JSON.parse((await get('/json/list')).body);
const games = async () => (await list()).filter((t) => t.title.startsWith('Game:'));
async function until(f, ms = 15000) { const end = Date.now() + ms; for (;;) { const r = await f(); if (r) return r; if (Date.now() > end) return null; await sleep(100); } }
const walk = (n, f) => { if (f(n)) return n; for (const c of n.children || []) { const r = walk(c, f); if (r) return r; } return null; };
const attr = (n, name) => { const i = (n.attributes || []).indexOf(name); return i >= 0 && i % 2 === 0 ? n.attributes[i + 1] : undefined; };
async function byId(ws, id) { const d = await ws.rpc('DOM.getDocument', { depth: -1 }); return walk(d.result.root, (n) => attr(n, 'id') === id); }
const rule = async (ws, nodeId, selector) => (await ws.rpc('CSS.getMatchedStylesForNode', { nodeId })).result.matchedCSSRules.map((m) => m.rule).find((r) => r.selectorList.text === selector && r.origin === 'regular');
const setRule = (ws, r, text) => ws.rpc('CSS.setStyleTexts', { edits: [{ styleSheetId: r.style.styleSheetId, range: r.style.range, text }] });

const running = [];
// The game, as a release build runs: no debugger argument (it would abort), nothing but the pack's own say on where to connect.
function startGame(name, tag, prefix = []) {
	const dir = path.join(DIR, 'dev_' + tag);
	fs.mkdirSync(dir, { recursive: true });
	const log = fs.openSync(path.join(dir, 'log.txt'), 'w');
	const args = ['--rendering-driver', 'opengl3', '--resolution', '600x400'];
	const exe = path.join(OUT, name + '.x86_64');
	const p = prefix.length ? spawn(prefix[0], [...prefix.slice(1), exe, ...args, '--quit-after', '400'], { env: { ...process.env, CDP_TEST_DIR: dir }, stdio: ['ignore', log, log] })
		: spawn(exe, args, { env: { ...process.env, CDP_TEST_DIR: dir }, stdio: ['ignore', log, log] });
	running.push(p);
	return p;
}
const stopGames = async () => { running.forEach((p) => p.kill()); running.length = 0; await sleep(1500); };

// ---- A stand-in for the editor: a WebSocket server that speaks the link and holds a token the game does not ----
const GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11';
function textFrame(s) { // unmasked, as a server sends
	const p = Buffer.from(s);
	const head = p.length < 126 ? Buffer.from([0x81, p.length]) : Buffer.from([0x81, 126, p.length >> 8, p.length & 255]);
	return Buffer.concat([head, p]);
}
function parseFrames(state, chunk, onFrame) { // masked frames of the game
	state.buf = Buffer.concat([state.buf, chunk]);
	for (;;) {
		const b = state.buf;
		if (b.length < 2) return;
		let len = b[1] & 127, at = 2;
		if (len === 126) { if (b.length < 4) return; len = b.readUInt16BE(2); at = 4; } else if (len === 127) { if (b.length < 10) return; len = Number(b.readBigUInt64BE(2)); at = 10; }
		const masked = (b[1] & 128) !== 0;
		if (b.length < at + (masked ? 4 : 0) + len) return;
		const key = masked ? b.subarray(at, at + 4) : null;
		if (masked) at += 4;
		const payload = Buffer.from(b.subarray(at, at + len));
		if (key) for (let i = 0; i < payload.length; i++) payload[i] ^= key[i & 3];
		state.buf = b.subarray(at + len);
		onFrame(b[0] & 15, payload);
	}
}
function fakeEditor(port) {
	const log = { connections: 0, messages: [], closed: 0, paired: [], times: [] };
	const server = net.createServer((sock) => {
		log.connections++;
		log.times.push(Date.now());
		const mine = { names: [] };
		log.messages.push(mine.names);
		const state = { buf: Buffer.alloc(0), shaken: false, head: '' };
		sock.on('error', () => {});
		sock.on('close', () => { log.closed++; });
		sock.on('data', (chunk) => {
			if (!state.shaken) {
				state.head += chunk.toString('latin1');
				const end = state.head.indexOf('\r\n\r\n');
				if (end < 0) return;
				const key = /Sec-WebSocket-Key:\s*(\S+)/i.exec(state.head)?.[1];
				if (!key) { sock.destroy(); return; }
				state.shaken = true;
				const accept = crypto.createHash('sha1').update(key + GUID).digest('base64');
				sock.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
				sock.write(textFrame(JSON.stringify({ m: 'cdp_hello', a: [] })));
				chunk = Buffer.from(state.head.slice(end + 4), 'latin1');
				if (!chunk.length) return;
			}
			parseFrames(state, chunk, (op, payload) => {
				// A close frame is not answered: the game lets the connection go itself two seconds after it asked to close.
				if (op !== 1) return;
				const msg = JSON.parse(payload.toString());
				mine.names.push(msg.m);
				if (msg.m === 'cdp_challenge') sock.write(textFrame(JSON.stringify({ m: 'cdp_pair', a: ['f'.repeat(64)] }))); // a proof of a token the game does not hold
				if (msg.m === 'cdp_paired') log.paired.push(msg.a);
			});
		});
	});
	return new Promise((resolve) => server.listen(port, '127.0.0.1', () => resolve({ log, server })));
}

// What the game does with an editor that does not hold the token, five times over.
async function fakeEditorChecks() {
	const { log, server } = await fakeEditor(FAKE_PORT);
	startGame('fake', 'fake');
	const first = await until(() => log.paired.length > 0, 30000);
	check('a game that is given a wrong proof of the token says so', !!first && log.paired[0][0] === false, JSON.stringify(log.paired));
	check('it told the editor nothing but the challenge and its answer before it was believed (no pages, nothing)', JSON.stringify(log.messages[0]) === JSON.stringify(['cdp_challenge', 'cdp_paired']), JSON.stringify(log.messages));
	check('the connection ended at the game\'s say, though the editor did not answer its close', !!(await until(() => log.closed >= 1, 6000)), String(log.closed));
	// Five wrong proofs lock it: no sixth connection. The first retries come after 2, 4, 8 and 15 seconds.
	await until(() => log.connections >= 5, 55000);
	check('it tried five times and was given a wrong proof each time', log.connections === 5 && log.paired.length === 5, `${log.connections} connections, ${log.paired.length} proofs`);
	await sleep(22000);
	check('after the fifth wrong proof it connects no more', log.connections === 5, String(log.connections));
	await stopGames();
	server.close();
}

// ---- What the release template does not do ----
function networkOf(name, tag) {
	const trace = path.join(DIR, 'strace_' + tag + '.txt');
	// A game that runs for a few hundred frames and quits, every network call of it (all its threads) written down. Unix sockets (the display, the
	// sound server) are no business of the link, so what counts is the internet kinds.
	const p = startGame(name, 'trace_' + tag, ['strace', '-f', '-qq', '-e', 'trace=network', '-o', trace]);
	return new Promise((resolve) => p.on('exit', () => resolve(fs.existsSync(trace) ? fs.readFileSync(trace, 'utf8').split('\n') : [])));
}
const internet = (lines) => lines.filter((l) => /AF_INET6?\b/.test(l));

async function main() {
	ctx.port = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8')).port;
	const has = (n, text) => fs.existsSync(path.join(OUT, n + '.pck')) && fs.readFileSync(path.join(OUT, n + '.pck')).includes(text);
	check('the project exported four times', ['link', 'off', 'fake', 'rogue'].every((n) => fs.existsSync(path.join(OUT, n + '.x86_64'))), fs.existsSync(OUT) ? fs.readdirSync(OUT).join() : 'no output folder');
	check('the exports with the option carry the token file and the one without does not', has('link', 'html_ui_devtools.json') && has('rogue', 'html_ui_devtools.json') && has('fake', 'html_ui_devtools.json') && !has('off', 'html_ui_devtools.json'));
	ctx.target = (await list())[0].id;

	// The listener is off until the setting asks, and the template that was not asked makes no socket.
	const off = internet(await networkOf('off', 'off'));
	check('a release export made without the option opens no internet socket at all', off.length === 0, off.slice(0, 5).join('|'));
	const control = internet(await networkOf('link', 'link'));
	check('(control) the one made with it does: it connects to the editor\'s link, and never listens or binds', control.some((l) => /connect\(.*sin_port=htons\(\d+\)/.test(l)) && !control.some((l) => /^\d+\s+(listen|bind|accept)/.test(l) && /INET/.test(l)), control.slice(0, 6).join('|'));
	const logOff = fs.readFileSync(path.join(DIR, 'dev_trace_off', 'log.txt'), 'utf8');
	check('and says nothing of DevTools', !logOff.includes('DevTools'), logOff.slice(0, 300));
	await sleep(500);

	// The editor's listener: only while the editor setting is on.
	const reach = () => new Promise((resolve) => { const s = net.connect(LINK_PORT, '127.0.0.1'); s.on('connect', () => { s.destroy(); resolve(true); }); s.on('error', () => resolve(false)); });
	check('the editor listens on the link\'s port while its setting is on', await reach());
	await editor({ cmd: 'set_settings', settings: { 'network/html_ui_devtools/device_link_enable': false } });
	check('and not when it is off', !(await reach()));
	await editor({ cmd: 'set_settings', settings: { 'network/html_ui_devtools/device_link_enable': true } });
	check('and again when it is turned back on', await reach());

	// A game with a token this editor does not know is closed and not listed.
	startGame('rogue', 'rogue');
	await sleep(12000);
	check('a release export that holds a token this editor never made is not listed', (await games()).length === 0, JSON.stringify((await list()).map((t) => t.title)));
	const editorLog = fs.readFileSync(path.join(PROJECT, '..', 'editor.log'), 'utf8');
	check('the editor says it does not know that token', editorLog.includes('holds a token this editor does not know'), editorLog.split('\n').filter((l) => l.includes('DevTools')).join('|'));
	await stopGames();

	// The right one.
	startGame('link', 'game');
	const hud = await until(async () => (await games()).find((t) => t.title.includes('game.html')), 40000);
	check('the release export\'s page is listed once it has proved it holds the export\'s token', !!hud, JSON.stringify((await list()).map((t) => t.title)));
	if (!hud) throw new Error('the release export never showed up');
	const attach = async (id) => { const r = await wsConnect({ id }); if (!r.ws) return null; for (const d of ['DOM', 'CSS', 'Runtime', 'Log']) await r.ws.rpc(d + '.enable', {}); return r.ws; };
	const ws = await attach(hud.id);
	check('DevTools attaches and the DOM domain answers: the page\'s title element is read', !!ws && !!(await byId(ws, 'title')));
	if (!ws) throw new Error('no attach');
	const ev = await ws.rpc('Runtime.evaluate', { expression: "view.get_element_by_id('title').text_content" });
	check('the Runtime domain answers: an expression is run in the game', ev.result?.result?.value === 'HUD', JSON.stringify(ev));
	const sum = await ws.rpc('Runtime.evaluate', { expression: '40 + 2' });
	check('and arithmetic too', sum.result?.result?.value === 42, JSON.stringify(sum));

	// One game at a time: another release export is not listed beside it, and the first is undisturbed.
	const listed = (await games()).length;
	startGame('link', 'second');
	await sleep(9000);
	check('a second release export is not listed beside the first, which still answers', (await games()).length === listed && (await ws.rpc('Runtime.evaluate', { expression: '1 + 1' })).result?.result?.value === 2, JSON.stringify((await list()).map((t) => t.title)));

	// A rule edited in DevTools: written to the project's file by the editor, which is the one place a file is written.
	const use = await byId(ws, 'use');
	const r = await rule(ws, use.nodeId, '.slot');
	check('the rule is listed with its place', !!r && r.style.cssText.includes('#ff0000'), JSON.stringify(r));
	const before = css();
	const m = await setRule(ws, r, r.style.cssText.replace('#ff0000', '#00ff00'));
	check('the edit is answered', !m.error && m.result?.styles[0].cssText.includes('#00ff00'), JSON.stringify(m));
	check('the project\'s file has it, and only it', !!(await until(() => css().includes('color: #00ff00'), 6000)) && css() === before.replace('#ff0000', '#00ff00'), css());
	ws.end();
	await stopGames();
	check('when the game ends its page is no longer listed', !!(await until(async () => (await games()).length === 0, 10000)), JSON.stringify((await list()).map((t) => t.title)));

	// An editor that does not hold the token, as the game sees it (the longest part: the game backs off between tries).
	await fakeEditorChecks();
}

main().catch((e) => { check('link_test ran to the end', false, String(e)); }).finally(async () => {
	running.forEach((p) => p.kill());
	await editor({ cmd: 'stop' }).catch(() => {});
	await editor({ cmd: 'quit' }).catch(() => {});
	console.log(`[CDP-TEST] ${stats.passes} passed, ${stats.failures} failed`);
	process.exit(stats.failures);
});
