#!/usr/bin/env node
// The 2D GI cost bench (bench/, run_bench_web.mjs) on the user's Android phone (Motorola Razr 60, Chrome) over USB, the way
// lighting_2d_gi_probe/run_phone.mjs does it: serve the export on a fixed port, `adb reverse` so http://localhost:<port>/ is a secure
// context, open each variant in the phone's Chrome through CDP (Target.createTarget), read window.__bench back, close only the tab it
// opened. The phone's Chrome is a "mobile" device, so every GI variant carries mobile=1 (rendering/2d/gi/allow_on_mobile).
//
//   1. webgpu_tests/lighting_2d_gi/export_bench_web.sh <folder>
//   2. node run_bench_phone.mjs --export <folder>/export [--serial ZY22LHCBJ6] [--port 8099] [--variants off,eighth,quarter,quarter_low,half]
// A variant is gi[_low|_high]; "off" runs the same scene with the passes off. Prints one BENCH line per variant; exit 0 with all of them.
import { createServer } from 'http';
import { readFileSync, existsSync, statSync } from 'fs';
import { join, extname } from 'path';
import { execFileSync } from 'child_process';

const args = process.argv.slice(2);
const opt = (name, def) => {
	const i = args.indexOf(`--${name}`);
	return i >= 0 && i + 1 < args.length ? args[i + 1] : def;
};
const dir = opt('export', null);
if (!dir || !existsSync(join(dir, 'index.html'))) {
	console.error('--export <folder with index.html> is required (see the header)');
	process.exit(1);
}
const serial = opt('serial', null);
const port = +opt('port', '8099');
const variants = opt('variants', 'off,eighth,quarter,quarter_low,half').split(',');
const adbBase = serial ? ['-s', serial] : [];
const adb = (...a) => execFileSync('adb', [...adbBase, ...a], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png', '.pck': 'application/octet-stream' };
const server = createServer((req, res) => {
	const path = join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
	if (!existsSync(path) || !statSync(path).isFile()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, { 'Content-Type': MIME[extname(path)] ?? 'application/octet-stream', 'Cache-Control': 'no-store' });
	res.end(readFileSync(path));
});
await new Promise((r) => server.listen(port, '127.0.0.1', r));

const devices = adb('devices').split('\n').slice(1).filter((l) => l.trim().endsWith('device'));
if (!devices.length) {
	console.error('no device attached (adb devices): connect the phone, unlock it, allow USB debugging');
	process.exit(1);
}
console.log(`device: ${devices[0].split('\t')[0]}`);
adb('reverse', `tcp:${port}`, `tcp:${port}`);
adb('shell', 'am start -n com.android.chrome/com.google.android.apps.chrome.Main');
let browserWs = null;
for (let attempt = 0; attempt < 30 && !browserWs; attempt++) {
	try {
		adb('forward', 'tcp:9222', 'localabstract:chrome_devtools_remote');
		browserWs = (await (await fetch('http://127.0.0.1:9222/json/version')).json()).webSocketDebuggerUrl;
	} catch (e) {
		await sleep(1000);
	}
}
if (!browserWs) {
	console.error("Chrome's devtools socket did not answer");
	process.exit(1);
}
const cdp = (wsUrl) => new Promise((resolve, reject) => {
	const ws = new WebSocket(wsUrl);
	let nextId = 1;
	const pending = new Map();
	ws.onerror = reject;
	ws.onmessage = (ev) => {
		const msg = JSON.parse(ev.data);
		if (msg.id && pending.has(msg.id)) {
			pending.get(msg.id)(msg);
			pending.delete(msg.id);
		}
	};
	const send = (method, params = {}) => new Promise((res) => {
		const id = nextId++;
		pending.set(id, res);
		ws.send(JSON.stringify({ id, method, params }));
	});
	ws.onopen = () => resolve({ send, close: () => ws.close() });
});

const lines = [];
for (const variant of variants) {
	const m = /^(off|full|half|quarter|eighth)(?:_(low|medium|high))?$/.exec(variant);
	if (!m) {
		console.error(`unknown variant ${variant}`);
		process.exit(1);
	}
	const url = `http://localhost:${port}/index.html?gi=${m[1]}&quality=${m[2] ?? 'medium'}&consume=1&mobile=1`;
	const browser = await cdp(browserWs);
	const created = await browser.send('Target.createTarget', { url });
	browser.close();
	if (created.error) {
		console.error(created.error.message);
		process.exit(1);
	}
	const id = created.result.targetId;
	let target = null;
	for (let attempt = 0; attempt < 20 && !target; attempt++) {
		target = (await (await fetch('http://127.0.0.1:9222/json/list')).json()).find((t) => t.id === id);
		if (!target) {
			await sleep(500);
		}
	}
	const page = await cdp(target.webSocketDebuggerUrl);
	const evaluate = async (expression) => {
		const r = await page.send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
		return r.result && r.result.result ? r.result.result.value : undefined;
	};
	const started = Date.now();
	let line;
	while (!line && Date.now() - started < 5 * 60 * 1000) {
		line = await evaluate('window.__bench');
		if (!line) {
			await sleep(2000);
		}
	}
	const adapter = await evaluate("navigator.gpu.requestAdapter().then((x) => x.info.vendor + ' ' + x.info.architecture + ' ' + x.info.description)");
	page.close();
	try {
		await fetch(`http://127.0.0.1:9222/json/close/${id}`);
	} catch (e) {
		// the user's own tabs are untouched either way
	}
	console.log(`${variant}: ${line ?? 'NO RESULT'}  [${adapter}]`);
	lines.push(line);
	await sleep(3000); // let the phone cool a moment between variants
}
server.close();
process.exit(lines.every(Boolean) ? 0 : 1);
