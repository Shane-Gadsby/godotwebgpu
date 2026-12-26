// DevTools on a RELEASE export for the web (board task 655, the release half). inner.sh exported the project with the web release template twice:
// `on` (html_ui/devtools/enable_in_release, the address of this editor's device link) and `off`. Each is served from a static server and run in
// headed Chrome on the real GPU (webgpu_tests/lib/launch.mjs, pb proc browser-gpu). The page connects out with the browser's own WebSocket, proves
// the token, and is listed and answered by the editor as the native release export is (link_test.mjs); the one made without the option opens no
// WebSocket at all.
import fs from 'node:fs';
import path from 'node:path';
import http from 'node:http';
import { DIR, ctx, stats, check, sleep, editor, get, wsConnect } from './cdp_client.mjs';
import { launchChrome } from '../../../../webgpu_tests/lib/launch.mjs';

const OUT = process.env.WEB_OUT;
const LINK_PORT = Number(process.env.CDP_TEST_LINK_PORT);
const list = async () => JSON.parse((await get('/json/list')).body);
const games = async () => (await list()).filter((t) => t.title.startsWith('Game:'));
async function until(f, ms = 15000) { const end = Date.now() + ms; for (;;) { const r = await f(); if (r) return r; if (Date.now() > end) return null; await sleep(100); } }
const walk = (n, f) => { if (f(n)) return n; for (const c of n.children || []) { const r = walk(c, f); if (r) return r; } return null; };
const attr = (n, name) => { const i = (n.attributes || []).indexOf(name); return i >= 0 && i % 2 === 0 ? n.attributes[i + 1] : undefined; };
async function byId(ws, id) { const d = await ws.rpc('DOM.getDocument', { depth: -1 }); return walk(d.result.root, (n) => attr(n, 'id') === id); }

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png', '.json': 'application/json' };
function serve(dir) {
	const server = http.createServer((req, res) => {
		const file = path.join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
		if (!file.startsWith(dir) || !fs.existsSync(file) || !fs.statSync(file).isFile()) { res.writeHead(404); res.end(); return; }
		res.writeHead(200, { 'Content-Type': MIME[path.extname(file)] ?? 'application/octet-stream' });
		res.end(fs.readFileSync(file));
	});
	return new Promise((resolve) => server.listen(0, '127.0.0.1', () => resolve(server)));
}

async function main() {
	ctx.port = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8')).port;
	check('the project exported twice for the web', fs.existsSync(path.join(OUT, 'on', 'index.html')) && fs.existsSync(path.join(OUT, 'off', 'index.html')), fs.existsSync(OUT) ? fs.readdirSync(OUT).join() : 'no output');
	const has = (n, text) => fs.readdirSync(path.join(OUT, n)).filter((f) => f.endsWith('.pck')).some((f) => fs.readFileSync(path.join(OUT, n, f)).includes(text));
	check('the export with the option carries the token file and the one without does not', has('on', 'html_ui_devtools.json') && !has('off', 'html_ui_devtools.json'));
	ctx.target = (await list())[0].id;

	const browser = await launchChrome({ mode: 'real', headless: false });
	try {
		// Without the option: the page makes no WebSocket.
		const offServer = await serve(path.join(OUT, 'off'));
		const offPage = await browser.newPage();
		const offSockets = [];
		offPage.on('websocket', (ws) => offSockets.push(ws.url()));
		const offMessages = [];
		offPage.on('console', (m) => offMessages.push(m.text()));
		await offPage.goto(`http://127.0.0.1:${offServer.address().port}/index.html`);
		await sleep(20000);
		check('(control) the game of the export made without the option started', offMessages.some((t) => t.includes('game ready')), offMessages.slice(-6).join(' | '));
		check('the web export made without the option opens no WebSocket in 20 seconds', offSockets.length === 0, offSockets.join());
		check('and the editor lists no game', (await games()).length === 0, JSON.stringify((await list()).map((t) => t.title)));
		await offPage.close();
		offServer.close();

		// With it.
		const onServer = await serve(path.join(OUT, 'on'));
		const page = await browser.newPage();
		const sockets = [];
		page.on('websocket', (ws) => sockets.push(ws.url()));
		const messages = [];
		page.on('console', (m) => messages.push(m.text()));
		await page.goto(`http://127.0.0.1:${onServer.address().port}/index.html`);
		const hud = await until(async () => (await games()).find((t) => t.title.includes('game.html')), 90000);
		check('the web export\'s page is listed once it has proved it holds the export\'s token', !!hud, JSON.stringify((await list()).map((t) => t.title)) + ' ' + messages.slice(-8).join(' | '));
		check('it connected to the editor\'s link with the browser\'s WebSocket and to nothing else', sockets.length >= 1 && sockets.every((u) => u === `ws://127.0.0.1:${LINK_PORT}/`), sockets.join());
		if (hud) {
			const r = await wsConnect({ id: hud.id });
			const ws = r.ws;
			check('DevTools attaches', !!ws);
			if (ws) {
				for (const d of ['DOM', 'CSS', 'Runtime']) await ws.rpc(d + '.enable', {});
				check('the DOM domain answers: the page\'s title element is read', !!(await byId(ws, 'title')));
				const ev = await ws.rpc('Runtime.evaluate', { expression: "view.get_element_by_id('title').text_content" });
				check('the Runtime domain answers: an expression is run in the game', ev.result?.result?.value === 'HUD', JSON.stringify(ev));
				const sum = await ws.rpc('Runtime.evaluate', { expression: '40 + 2' });
				check('and arithmetic too', sum.result?.result?.value === 42, JSON.stringify(sum));
				ws.end();
			}
		}
		await page.close();
		onServer.close();
		check('when the page is closed its game is no longer listed', !!(await until(async () => (await games()).length === 0, 15000)), JSON.stringify((await list()).map((t) => t.title)));
	} finally {
		await browser.close();
	}
}

main().catch((e) => { check('web_link_test ran to the end', false, String(e)); }).finally(async () => {
	await editor({ cmd: 'stop' }).catch(() => {});
	await editor({ cmd: 'quit' }).catch(() => {});
	console.log(`[CDP-TEST] ${stats.passes} passed, ${stats.failures} failed`);
	process.exit(stats.failures);
});
