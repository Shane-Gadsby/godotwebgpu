// profrun.mjs <export dir> <out.json> : CPU-profile the frames after Bench._ready (V8 sampling, wasm names if the template keeps them)
import {createRequire} from 'module';
import {launchChrome} from '../lib/launch.mjs';
import http from 'http';
import fs from 'fs';
import path from 'path';
const B = process.env.BENCH_BASE || process.cwd();
const {chromium} = createRequire(B + '/package.json')('playwright-core');
const [,, root0, out] = process.argv;
const root = root0.replace(/\/$/, '') + '/web/';
const secs = +(process.env.SECS || 1.2);
const childEnv = {...process.env, PULSE_SINK: 'claude_silent'}; delete childEnv.WAYLAND_DISPLAY; delete childEnv.CI;
const isWebGPU = /webgpu|-gp-/.test(root0);
const types = {html: 'text/html', js: 'text/javascript', wasm: 'application/wasm', png: 'image/png'};
const srv = http.createServer((q, r) => { const f = root + (q.url.split('?')[0].slice(1) || 'index.html'); if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
	r.writeHead(200, {'content-type': types[f.split('.').pop()] || 'application/octet-stream', 'content-length': fs.statSync(f).size}); fs.createReadStream(f).pipe(r); }).listen(0, '127.0.0.1');
await new Promise(r => srv.on('listening', r));
const prof = fs.mkdtempSync(path.join(B, 'chrome-prof-'));
const args = ['--mute-audio', '--window-size=500,300'];
if (!isWebGPU) args.push('--use-angle=vulkan');
if (process.env.CHROME_EXTRA) args.push(...process.env.CHROME_EXTRA.split(' '));
if (process.env.CHROME_EXTRA_JSON) args.push(...JSON.parse(process.env.CHROME_EXTRA_JSON)); // an argument with spaces in it, e.g. ["--js-flags=--a --b"]
let c = null;
try {
	c = await launchChrome({pw: {chromium}, mode: 'real', webglOnGpu: !isWebGPU, userDataDir: prof, args, launchOptions: {env: childEnv, viewport: {width: 300, height: 181}}});
	const p = await c.newPage();
	const cdp = await c.newCDPSession(p);
	await cdp.send('Profiler.enable'); await cdp.send('Profiler.setSamplingInterval', {interval: +(process.env.INTERVAL||100)}); await cdp.send('Profiler.start');
	let started = false;
	await p.exposeFunction('__bootNode', async () => { started = true; });
	await p.addInitScript(() => { window.__boot = function __bootmarker() { window.__bootms = performance.now(); console.log('BOOTED ' + Date.now()); window.__bootNode(); }; window.__mark = () => {}; window.__done = () => {};
		const raf = window.requestAnimationFrame.bind(window); let fn = 0; window.requestAnimationFrame = f => { const nm = '__frame' + (++fn); return raf(new Function('f', 'return function ' + nm + '(t){ const a = Date.now(), pa = performance.now(); f(t); const d = performance.now() - pa; if (d > 6) console.log("MARKF " + a + " " + d.toFixed(1) + " ' + nm + '"); }')(f)); }; });
	await p.goto('http://127.0.0.1:' + srv.address().port + '/');
	await p.waitForFunction(() => window.__bootms !== undefined, null, {timeout: 60000, polling: 100});
	await p.waitForTimeout(secs * 1000);
	const {profile} = await cdp.send('Profiler.stop');
	fs.writeFileSync(out, JSON.stringify(profile));
} finally { if (c) await c.close().catch(() => {}); srv.close(); fs.rmSync(prof, {recursive: true, force: true}); }
