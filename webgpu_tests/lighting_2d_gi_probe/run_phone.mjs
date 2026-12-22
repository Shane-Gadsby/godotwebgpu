#!/usr/bin/env node
// 2D lighting phase 7 (board task 544): the GI probe on the user's Android phone (Motorola Razr 60, Chrome) over USB, the
// webgpu_tests/raytracing_probe/run_probe_phone.mjs way: serve the export on a fixed port, `adb reverse` so
// http://localhost:<port>/ is a secure context, open it in the phone's Chrome through CDP (Target.createTarget), read
// window.__giprobe_result back, close only the tab it opened. The memory note project_android_phone_profiling.md has the traps
// (re-run the adb forward after a Chrome stop; the foldable has two displays: screencap -d 4627039422300187648).
//
//   1. Export once, no lock needed:  EXPORT_ONLY=1 OUT=/some/folder ./run_web.sh   (prints "export in <folder>")
//   2. node run_phone.mjs --export <folder>/export [--serial ZY22LHCBJ6] [--port 8099] [--query "rounds=5&reps=4&only=quarter_c4,quarter_c4_sdf"]
//
// Default query: the phone tier configurations only (quarter resolution, plus half C5 for scale), 5 rounds, reps 4 so the
// timestamps are above Chrome's 100 us rounding. Prints the same tables as run_web.sh and keeps result-phone.json next to this file's OUT.
// Exit 0 with a result, 1 otherwise.
import { createServer } from 'http';
import { readFileSync, existsSync, statSync, writeFileSync, mkdirSync } from 'fs';
import { join, extname, dirname } from 'path';
import { fileURLToPath } from 'url';
import { execFileSync } from 'child_process';

const here = dirname(fileURLToPath(import.meta.url));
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
const query = opt('query', 'rounds=5&reps=4&meas=30&only=quarter_c3,quarter_c4,quarter_c5,quarter_c4_fix,quarter_c4_s16,quarter_c4_sdf,quarter_c4_sdf_fix,half_c5,half_c5_sdf');
const outDir = opt('out', join(here, 'phone-results'));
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
	res.writeHead(200, { 'Content-Type': MIME[extname(path)] ?? 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp', 'Cache-Control': 'no-store' });
	res.end(readFileSync(path));
});
await new Promise((r) => server.listen(port, '127.0.0.1', r));
const url = `http://localhost:${port}/index.html?${query}`;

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
const createdId = await new Promise((resolve, reject) => {
	const bws = new WebSocket(browserWs);
	bws.onerror = reject;
	bws.onopen = () => bws.send(JSON.stringify({ id: 1, method: 'Target.createTarget', params: { url } }));
	bws.onmessage = (ev) => {
		const msg = JSON.parse(ev.data);
		if (msg.id === 1) {
			bws.close();
			msg.error ? reject(new Error(msg.error.message)) : resolve(msg.result.targetId);
		}
	};
});
console.log(`opened ${url} (target ${createdId})`);
let target = null;
for (let attempt = 0; attempt < 20 && !target; attempt++) {
	const list = await (await fetch('http://127.0.0.1:9222/json/list')).json();
	target = list.find((t) => t.id === createdId);
	if (!target) {
		await sleep(500);
	}
}
if (!target) {
	console.error('the created tab never showed up in /json/list');
	process.exit(1);
}
const ws = new WebSocket(target.webSocketDebuggerUrl);
await new Promise((resolve, reject) => {
	ws.onopen = resolve;
	ws.onerror = reject;
});
let nextId = 1;
const pending = new Map();
ws.onmessage = (ev) => {
	const msg = JSON.parse(ev.data);
	if (msg.id && pending.has(msg.id)) {
		pending.get(msg.id)(msg);
		pending.delete(msg.id);
	}
};
const send = (method, params = {}) => new Promise((resolve) => {
	const id = nextId++;
	pending.set(id, resolve);
	ws.send(JSON.stringify({ id, method, params }));
});
const evaluate = async (expression) => {
	const r = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
	return r.result && r.result.result ? r.result.result.value : undefined;
};
const started = Date.now();
let done = false;
while (!done && Date.now() - started < 20 * 60 * 1000) {
	done = (await evaluate('window.__giprobe_done === true')) === true;
	if (!done) {
		await sleep(3000);
	}
}
if (!done) {
	console.error('timed out waiting for the probe');
	process.exit(1);
}
const result = JSON.parse(await evaluate('window.__giprobe_result'));
const a = await evaluate("navigator.gpu.requestAdapter().then((x) => JSON.stringify({ vendor: x.info.vendor, architecture: x.info.architecture, description: x.info.description, isFallbackAdapter: x.info.isFallbackAdapter, features: [...x.features] }))");
result.info.adapter = JSON.parse(a);
result.info.phone = true;
result.info.chrome = await evaluate('navigator.userAgent');
try {
	await fetch(`http://127.0.0.1:9222/json/close/${target.id}`);
} catch (e) {
	// the user's own tabs are untouched either way
}
ws.close();
server.close();
mkdirSync(outDir, { recursive: true });
const file = join(outDir, 'result-phone.json');
writeFileSync(file, JSON.stringify(result, null, '\t'));
console.log(`wrote ${file}`);
console.log(execFileSync('python3', ['-I', join(here, 'summarize.py'), file], { encoding: 'utf8' }));
process.exit(0);
