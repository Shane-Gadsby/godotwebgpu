// webcalls.mjs <outdir-with-web/> <result.json> : one baked web export (names-kept template for readable stacks) in real-GPU headed Chrome
// (run under xvfb-run). Counts what the WebGPU frames after `_ready` (window.__boot()) ask of the browser: every queue.writeBuffer /
// writeTexture, createBuffer, createTexture, createShaderModule, pipeline and bind group call with its size, the frame it fell in
// (0 = the rest of `_ready` itself, 1 = the first frame after) and, for the uploads and shader modules, the wasm call stack.
// Counts need no quiet machine, timings in it are those of a slowed (wrapped) run: read them as ratios.
import {createRequire} from 'module';
import {launchChrome} from '../lib/launch.mjs';
import http from 'http';
import fs from 'fs';
import path from 'path';
const B = process.env.BENCH_BASE || process.cwd();
const {chromium} = createRequire(B + '/package.json')('playwright-core');
const [,, root0, out] = process.argv;
const root = root0.replace(/\/$/, '') + '/web/';
if (!process.env.DISPLAY || process.env.DISPLAY === ':0') throw new Error('need an isolated Xvfb DISPLAY');
const childEnv = {...process.env, PULSE_SINK: 'claude_silent'};
delete childEnv.WAYLAND_DISPLAY; delete childEnv.CI;
const types = {html: 'text/html', js: 'text/javascript', wasm: 'application/wasm', png: 'image/png'};
const srv = http.createServer((q, r) => {
	const f = root + (q.url.split('?')[0].slice(1) || 'index.html');
	if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
	const sz = fs.statSync(f).size;
	r.writeHead(200, {'content-type': types[f.split('.').pop()] || 'application/octet-stream', 'content-length': sz});
	fs.createReadStream(f).pipe(r);
}).listen(0, '127.0.0.1');
await new Promise(r => srv.on('listening', r));
const prof = fs.mkdtempSync(path.join(B, 'chrome-prof-'));
let c = null;
try {
	c = await launchChrome({pw: {chromium}, mode: 'real', webglOnGpu: false, userDataDir: prof, args: ['--mute-audio', '--window-size=500,300'], launchOptions: {env: childEnv, viewport: {width: 300, height: 181}}});
	const p = await c.newPage();
	const errs = [];
	p.on('pageerror', e => errs.push(e.message));
	if (process.env.ALL) await p.addInitScript(() => { window.__ALL = 1; });
	await p.addInitScript(() => {
		Error.stackTraceLimit = 14;
		const ev = window.__ev = []; let nraf = 0; window.__nraf = () => nraf; let booted = !!window.__ALL;
		const sizeOf = d => d == null ? 0 : (d.byteLength !== undefined ? d.byteLength : 0);
		function wrap(proto, names, info) {
			for (const n of names) {
				const o = proto[n]; if (typeof o !== 'function') continue;
				proto[n] = function (...a) {
					const t = performance.now(); const r = o.apply(this, a); const d = performance.now() - t;
					if (booted) { const e = {n, t: Math.round(t * 1000) / 1000, f: window.__bootRaf === undefined ? -1 : nraf - window.__bootRaf, d: Math.round(d * 1000) / 1000, i: info ? info(n, this, a, r) : undefined};
						if (n !== 'submit' && n !== 'createCommandEncoder') e.s = new Error().stack.split('\n').slice(2).map(l => l.trim().replace(/^at /, '').replace(/ \(.*$/, '')).join(' < ');
						ev.push(e); }
					return r; };
			}
		}
		const info = (n, th, a, r) => {
			if (n === 'writeBuffer') { const sz = a[4] !== undefined ? a[4] : (sizeOf(a[2]) - (a[3] || 0)); return {label: a[0].label || '', size: a[0].size, off: a[1], bytes: sz * (ArrayBuffer.isView(a[2]) && a[2].BYTES_PER_ELEMENT > 1 && a[4] !== undefined ? a[2].BYTES_PER_ELEMENT : 1), usage: a[0].usage}; }
			if (n === 'writeTexture') return {label: a[0].texture.label || '', bytes: sizeOf(a[1]), w: a[3] && (a[3].width || a[3][0]), h: a[3] && (a[3].height || a[3][1])};
			if (n === 'createBuffer') return {label: a[0].label || '', size: a[0].size, usage: a[0].usage, mapped: !!a[0].mappedAtCreation};
			if (n === 'createTexture') return {label: a[0].label || '', size: a[0].size, fmt: a[0].format, usage: a[0].usage};
			if (n === 'createShaderModule') return {label: a[0].label || '', len: a[0].code.length};
			return undefined;
		};
		if (window.GPUDevice) { wrap(GPUDevice.prototype, ['createShaderModule', 'createRenderPipeline', 'createComputePipeline', 'createRenderPipelineAsync', 'createComputePipelineAsync', 'createTexture', 'createBindGroup', 'createBuffer', 'createBindGroupLayout', 'createPipelineLayout', 'createSampler', 'createCommandEncoder'], info);
			wrap(GPUQueue.prototype, ['submit', 'writeTexture', 'writeBuffer', 'copyExternalImageToTexture'], info); }
		// Heap growth (every WebAssembly.Memory.grow): the page commit of a big new allocation shows up here, not in any WebGPU call.
		if (window.WebAssembly && WebAssembly.Memory) { const og = WebAssembly.Memory.prototype.grow; WebAssembly.Memory.prototype.grow = function (n) { const t = performance.now(); const r = og.call(this, n); const d = performance.now() - t; if (booted) ev.push({n: 'memory.grow', t, f: window.__bootRaf === undefined ? -1 : nraf - window.__bootRaf, d: Math.round(d * 1000) / 1000, i: {pages: n, bytes: n * 65536}, s: new Error().stack.split('\n').slice(2, 10).map(l => l.trim().replace(/^at /, '').replace(/ \(.*$/, '')).join(' < ')}); return r; }; }
		window.__boot = () => { window.__bootms = performance.now(); window.__bootRaf = nraf; booted = true; ev.push({n: 'BOOT', t: window.__bootms, f: 0, d: 0}); };
		const raf = window.requestAnimationFrame.bind(window);
		window.requestAnimationFrame = f => raf(t => { nraf++; if (booted) ev.push({n: 'RAF_START', t: performance.now(), f: nraf - window.__bootRaf, d: 0}); f(t); if (booted) ev.push({n: 'RAF_END', t: performance.now(), f: nraf - window.__bootRaf, d: 0}); });
	});
	await p.goto('http://127.0.0.1:' + srv.address().port + '/');
	try { await p.waitForFunction(() => window.__bootRaf !== undefined && window.__nraf() > window.__bootRaf + 12, null, {timeout: 60000, polling: 200}); } catch (e) { errs.push('TIMEOUT'); }
	const ev = await p.evaluate(() => window.__ev);
	fs.writeFileSync(out, JSON.stringify({root0, ev, errs: errs.slice(0, 5)}));
} finally { if (c) await c.close().catch(() => {}); srv.close(); fs.rmSync(prof, {recursive: true, force: true}); }
