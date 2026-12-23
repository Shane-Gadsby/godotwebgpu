// The way an agent could drive a running page: a stock chrome-devtools MCP server (the one a coding agent is configured with, `npx
// chrome-devtools-mcp --browserUrl http://127.0.0.1:<port>`) against the editor's DevTools listener (board task 653, the agent guide's
// "driving a running game"). It speaks MCP over stdio as any agent client does, and checks that the tools an agent uses find the page,
// read its elements (the a11y snapshot), read the console and take a screenshot. The listener serves the UI screen's
// page here, and a game run from the editor exactly the same way (game_test.mjs shows the game's own list).
//   node mcp_test.mjs <CDP_TEST_DIR>        MCP_SERVER=<path to chrome-devtools-mcp's bin js>, default: the newest in the npx cache
// The browser endpoint (/devtools/browser/<id>, board task 744) is checked by hand first, always; the MCP part is skipped ("SKIP") when no
// chrome-devtools-mcp is installed: it is not a dependency of the repository.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { DIR, ctx, stats, check, sleep, editor, get, rawHttp, frame, handshakeRequest, wsConnect, open, alive } from './cdp_client.mjs';

function findServer() {
	if (process.env.MCP_SERVER) return process.env.MCP_SERVER;
	const base = path.join(os.homedir(), '.npm', '_npx');
	if (!fs.existsSync(base)) return '';
	for (const d of fs.readdirSync(base)) {
		const bin = path.join(base, d, 'node_modules', 'chrome-devtools-mcp', 'out', 'Default', 'gen', 'src', 'bin', 'chrome-devtools-mcp.js');
		if (fs.existsSync(bin)) return bin;
	}
	return '';
}

class Mcp {
	constructor(server, port) {
		this.proc = spawn('node', [server, '--browserUrl', `http://127.0.0.1:${port}`, '--no-usage-statistics', '--no-performance-crux'], { stdio: ['pipe', 'pipe', 'pipe'], env: { ...process.env, CHROME_DEVTOOLS_MCP_NO_USAGE_STATISTICS: '1' } });
		this.id = 0;
		this.waiting = new Map();
		this.errors = '';
		let buf = '';
		this.proc.stdout.on('data', (d) => {
			buf += d.toString();
			for (let i = buf.indexOf('\n'); i >= 0; i = buf.indexOf('\n')) {
				const line = buf.slice(0, i);
				buf = buf.slice(i + 1);
				try { const m = JSON.parse(line); const w = this.waiting.get(m.id); if (w) { this.waiting.delete(m.id); w(m); } } catch (e) { /* a log line */ }
			}
		});
		this.proc.stderr.on('data', (d) => { this.errors += d.toString(); });
	}
	rpc(method, params = {}, ms = 30000) {
		const id = ++this.id;
		this.proc.stdin.write(JSON.stringify({ jsonrpc: '2.0', id, method, params }) + '\n');
		return new Promise((resolve) => {
			const t = setTimeout(() => { this.waiting.delete(id); resolve({ error: { message: 'timed out: ' + method } }); }, ms);
			this.waiting.set(id, (m) => { clearTimeout(t); resolve(m); });
		});
	}
	notify(method, params = {}) { this.proc.stdin.write(JSON.stringify({ jsonrpc: '2.0', method, params }) + '\n'); }
	async tool(name, args = {}, ms) {
		const r = await this.rpc('tools/call', { name, arguments: args }, ms);
		const content = (r.result?.content || []);
		return { error: r.error || (r.result?.isError ? { message: content.map((c) => c.text).join('\n') } : null), text: content.filter((c) => c.type === 'text').map((c) => c.text).join('\n'), images: content.filter((c) => c.type === 'image').length };
	}
	close() { try { this.proc.kill(); } catch (e) { /* gone */ } }
}

// The browser endpoint by hand: what a stock tool does when it connects, one message at a time.
async function browserEndpoint(ready) {
	ctx.target = JSON.parse((await get('/json/list')).body)[0].id;
	const version = JSON.parse((await get('/json/version')).body);
	const url = version.webSocketDebuggerUrl || '';
	const m = new RegExp(`^ws://127\\.0\\.0\\.1:${ready.port}/devtools/browser/[0-9a-f]{32}$`).exec(url);
	check('/json/version names the browser endpoint (webSocketDebuggerUrl)', !!m, url);
	if (!m) return;
	const browserPath = url.slice(url.indexOf('/devtools/browser/'));
	const wrong = await rawHttp(Buffer.from(handshakeRequest({ path: '/devtools/browser/' + '0'.repeat(32) })));
	check('a browser endpoint with another id is a 404', wrong.status === 404, String(wrong.status));
	const foreign = await wsConnect({ path: browserPath, headers: { Origin: 'http://evil.example' } });
	check('a web page cannot open the browser endpoint (Origin)', foreign.status === 403, String(foreign.status));
	const guest = await wsConnect({ path: browserPath, headers: { Host: 'evil.com' } });
	check('the browser endpoint is refused under another Host', guest.status === 403, String(guest.status));

	const r = await wsConnect({ path: browserPath });
	check('the browser endpoint upgrades', r.status === 101 && r.acceptOk, JSON.stringify(r.status));
	const ws = r.ws;
	let n = 0;
	const send = (method, params = {}, sessionId) => {
		const id = 1000 + ++n;
		return new Promise((resolve) => {
			const t = setTimeout(() => { ws.pending.delete(id); resolve({ timedOut: method }); }, 4000);
			ws.pending.set(id, (x) => { clearTimeout(t); resolve(x); });
			ws.sendJson(sessionId ? { id, method, params, sessionId } : { id, method, params });
		});
	};
	const v = await send('Browser.getVersion');
	check('Browser.getVersion answers on the browser endpoint', !!v.result?.product && v.result.protocolVersion === '1.3', JSON.stringify(v));
	const targets = await send('Target.getTargets');
	const infos = targets.result?.targetInfos || [];
	check('Target.getTargets lists the page with its title and url', infos.some((i) => i.targetId === ctx.target && i.type === 'page' && i.url.length > 0), JSON.stringify(targets));

	const from = ws.events.length;
	const disc = await send('Target.setDiscoverTargets', { discover: true });
	check('Target.setDiscoverTargets answers and tells of the page first (targetCreated)', !disc.error && ws.events.slice(from).some((e) => e.method === 'Target.targetCreated' && e.params.targetInfo.targetId === ctx.target), JSON.stringify(disc));

	const unflat = await send('Target.attachToTarget', { targetId: ctx.target, flatten: false });
	check('attachToTarget without flatten is an error that says why', !!unflat.error && /flat/i.test(unflat.error.message), JSON.stringify(unflat));
	const nope = await send('Target.attachToTarget', { targetId: 'nothing', flatten: true });
	check('attachToTarget of a target that is not there is an error', !!nope.error, JSON.stringify(nope));
	const att = await send('Target.attachToTarget', { targetId: ctx.target, flatten: true });
	const sid = att.result?.sessionId;
	check('attachToTarget with flatten gives a session id, and the event came first', !!sid && ws.events.some((e) => e.method === 'Target.attachedToTarget' && e.params.sessionId === sid && e.params.targetInfo.targetId === ctx.target), JSON.stringify(att));

	const tree = await send('Page.getFrameTree', {}, sid);
	check('a message with the session id reaches the page session (Page.getFrameTree), and the answer carries it', tree.sessionId === sid && tree.result?.frameTree?.frame?.id === ctx.target, JSON.stringify(tree).slice(0, 300));
	const doc = await send('DOM.getDocument', { depth: 2 }, sid);
	check('DOM.getDocument through the session', !!doc.result?.root, JSON.stringify(doc).slice(0, 200));
	const enable = await send('Runtime.enable', {}, sid);
	check('Runtime.enable through the session, and its executionContextCreated event carries the session id', !enable.error && ws.events.some((e) => e.method === 'Runtime.executionContextCreated' && e.sessionId === sid), JSON.stringify(enable));
	const js = await send('Runtime.callFunctionOn', { functionDeclaration: '() => document.title', executionContextId: 1 }, sid);
	check('JavaScript is an error that says there is none, not a hang', !!(js.error || js.result?.exceptionDetails) && /runs no javascript/i.test(JSON.stringify(js)), JSON.stringify(js).slice(0, 300));
	const bad = await send('Page.noSuchThing', {}, sid);
	check('an unknown method in a session is an error, not a hang', bad.error?.code === -32601 && bad.sessionId === sid, JSON.stringify(bad));
	const unknown = await send('Browser.noSuchThing');
	check('an unknown method on the browser is an error, not a hang', unknown.error?.code === -32601, JSON.stringify(unknown));
	const lost = await send('Page.getFrameTree', {}, 'ABCDEF');
	check('a session id nobody has is the error Chrome gives', lost.error?.code === -32001 && lost.sessionId === 'ABCDEF', JSON.stringify(lost));
	const created = await send('Target.createTarget', { url: 'about:blank' });
	check('Target.createTarget says the listener opens no pages', !!created.error && /open/i.test(created.error.message), JSON.stringify(created));
	check('the editor counts the session', (await editor({ cmd: 'state' })).state.devtools.sessions === 1);

	const mark = ws.events.length;
	const det = await send('Target.detachFromTarget', { sessionId: sid });
	check('detachFromTarget ends the session and says so', !det.error && ws.events.slice(mark).some((e) => e.method === 'Target.detachedFromTarget' && e.params.sessionId === sid), JSON.stringify(det));
	const gone = await send('Page.getFrameTree', {}, sid);
	check('a detached session is not found', gone.error?.code === -32001, JSON.stringify(gone));

	const mark2 = ws.events.length;
	const auto = await send('Target.setAutoAttach', { autoAttach: true, waitForDebuggerOnStart: true, flatten: true });
	const attached = ws.events.slice(mark2).find((e) => e.method === 'Target.attachedToTarget' && e.params.targetInfo.targetId === ctx.target);
	check('setAutoAttach attaches the page at once', !auto.error && !!attached, JSON.stringify(auto));
	const wait = await send('Runtime.runIfWaitingForDebugger', {}, attached?.params.sessionId);
	check('the attached session answers runIfWaitingForDebugger', !wait.error, JSON.stringify(wait));
	check('the page endpoint and the browser endpoint are sessions of one page', (await editor({ cmd: 'state' })).state.devtools.sessions === 1);
	const page = await open();
	check('a page endpoint works beside it', !(await page.rpc('Browser.getVersion', {})).error);
	page.end();

	ws.end();
	let st = null;
	for (let i = 0; i < 40; i++) {
		st = (await editor({ cmd: 'state' })).state.devtools;
		if (st.sessions === 0) break;
		await sleep(100);
	}
	check('a closed browser connection takes its sessions with it', st.sessions === 0, JSON.stringify(st));
	// Garbage on the browser endpoint ends that connection and nothing else.
	const hostile = await wsConnect({ path: browserPath });
	hostile.ws.send(frame(1, 'not json'));
	hostile.ws.send(frame(1, '{"id":"x"}'));
	hostile.ws.send(frame(1, '{"id":1,"method":"Target.attachToTarget","params":5}'));
	check('a browser connection that sends garbage is answered, not dropped at once', await hostile.ws.until(() => hostile.ws.frames.length >= 2 || hostile.ws.events.length > 0, 2000));
	hostile.ws.end();
	await alive('the browser endpoint was fed garbage');
}

async function main() {
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	ctx.port = ready.port;
	await browserEndpoint(ready);

	const server = findServer();
	if (!server) { console.log('[CDP-TEST] SKIP a stock chrome-devtools MCP server is not installed (npx chrome-devtools-mcp@latest once, or set MCP_SERVER)'); return; }
	const mcp = new Mcp(server, ready.port);
	try {
		const init = await mcp.rpc('initialize', { protocolVersion: '2025-03-26', capabilities: {}, clientInfo: { name: 'html-ui-test', version: '1' } });
		check('the MCP server starts and says what it is', !!init.result?.serverInfo, JSON.stringify(init).slice(0, 300) + mcp.errors.slice(0, 300));
		mcp.notify('notifications/initialized');

		const pages = await mcp.tool('list_pages');
		check('list_pages finds the page of the UI screen', !pages.error && /page\.html|Inventory|localhost|127\.0\.0\.1/.test(pages.text), pages.text + JSON.stringify(pages.error) + mcp.errors.slice(0, 400));
		await mcp.tool('select_page', { pageId: 1 });
		const on = { pageId: 1 }; // chrome-devtools-mcp 1.17 names the page in every call

		const snap = await mcp.tool('take_snapshot', on);
		check('take_snapshot reads the elements: the heading and the cards', !snap.error && snap.text.includes('Inventory') && snap.text.includes('Sword'), snap.text.slice(0, 500) + JSON.stringify(snap.error));

		const ev = await mcp.tool('evaluate_script', { ...on, function: '() => document.title' });
		check('evaluate_script is an error that says a page runs no JavaScript, not a hang', /runs no javascript/i.test(ev.text + JSON.stringify(ev.error || '')), ev.text.slice(0, 300) + JSON.stringify(ev.error));

		const consoleMessages = await mcp.tool('list_console_messages', on);
		check('list_console_messages answers (the page console, empty or not)', !consoleMessages.error, JSON.stringify(consoleMessages.error) + consoleMessages.text.slice(0, 300));

		const shot = await mcp.tool('take_screenshot', on);
		check('take_screenshot returns a picture', !shot.error && shot.images >= 1, JSON.stringify(shot.error) + shot.text.slice(0, 300));
	} finally {
		mcp.close();
	}
}

main().then(async () => {
	console.log(`[CDP-TEST] SUMMARY ${stats.passes} passed, ${stats.failures} failed`);
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(stats.failures);
}).catch(async (e) => {
	console.log('[CDP-TEST] FAIL the test itself broke: ' + (e.stack || e));
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(99);
});
