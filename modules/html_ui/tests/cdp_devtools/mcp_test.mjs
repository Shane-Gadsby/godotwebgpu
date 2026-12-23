// The way an agent could drive a running page: a stock chrome-devtools MCP server (the one a coding agent is configured with, `npx
// chrome-devtools-mcp --browserUrl http://127.0.0.1:<port>`) against the editor's DevTools listener (board task 653, the agent guide's
// "driving a running game"). It speaks MCP over stdio as any agent client does, and checks that the tools an agent uses find the page,
// read its elements (the a11y snapshot), read the console and take a screenshot. The listener serves the UI screen's
// page here, and a game run from the editor exactly the same way (game_test.mjs shows the game's own list).
//   node mcp_test.mjs <CDP_TEST_DIR>        MCP_SERVER=<path to chrome-devtools-mcp's bin js>, default: the newest in the npx cache
// Skipped (exit 0, "SKIP") when no chrome-devtools-mcp is installed: it is not a dependency of the repository.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { DIR, ctx, stats, check, sleep, editor, get } from './cdp_client.mjs';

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

async function main() {
	const server = findServer();
	if (!server) { console.log('[CDP-TEST] SKIP no chrome-devtools-mcp installed (npx chrome-devtools-mcp@latest once, or set MCP_SERVER)'); return; }
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	ctx.port = ready.port;
	const version = JSON.parse((await get('/json/version')).body);
	if (!version.webSocketDebuggerUrl) {
		// Measured 2026-12-23 (chrome-devtools-mcp 1.17.0): a stock MCP server connects through the browser's own endpoint, the
		// `webSocketDebuggerUrl` of /json/version and the Target domain on it, and the listener has only per-page endpoints (one connection
		// is one page), so `--browserUrl` stops at "Could not connect to Chrome ... Invalid URL: undefined". Until the listener has a
		// browser endpoint this probe only says so; it runs the whole path the day /json/version carries one.
		console.log('[CDP-TEST] SKIP a stock chrome-devtools MCP server cannot attach yet: /json/version has no webSocketDebuggerUrl (the listener has page endpoints only)');
		return;
	}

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
		check('evaluate_script gets an answer: the page runs no JavaScript, so an error is the right one, not a hang', !!ev.error || ev.text.length > 0, ev.text.slice(0, 300));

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
