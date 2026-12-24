// webrun.mjs <outdir-with-web/> <result.json> [mode] : one baked web export in real-GPU headed Chrome (run under xvfb-run).
// Records: page start -> Bench._ready (window.__bootms), rAF callback cost of the first 150 frames, with the slow GL/WebGPU
// calls inside each slow frame, console FIRST_ lines, resource sizes.
import {createRequire} from 'module';
import {launchChrome} from '../lib/launch.mjs';
import http from 'http';
import fs from 'fs';
import path from 'path';
const B = process.env.BENCH_BASE || process.cwd();
const {chromium} = createRequire(B + '/package.json')('playwright-core');
const [,, root0, out, mode] = process.argv;
const root = root0.replace(/\/$/, '') + '/web/';
if (!process.env.DISPLAY || process.env.DISPLAY === ':0') throw new Error('need an isolated Xvfb DISPLAY');
const childEnv = {...process.env, PULSE_SINK: 'claude_silent'};
delete childEnv.WAYLAND_DISPLAY; delete childEnv.CI;
const isWebGPU = /webgpu|-gp-/.test(root0);
const types = {html: 'text/html', js: 'text/javascript', wasm: 'application/wasm', png: 'image/png'};
const sizes = {};
const srv = http.createServer((q, r) => {
	const f = root + (q.url.split('?')[0].slice(1) || 'index.html');
	if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
	const sz = fs.statSync(f).size; sizes[path.basename(f)] = sz;
	r.writeHead(200, {'content-type': types[f.split('.').pop()] || 'application/octet-stream', 'content-length': sz, ...(process.env.COI ? {'cross-origin-opener-policy': 'same-origin', 'cross-origin-embedder-policy': 'require-corp'} : {})}); // COI=1: cross-origin isolated, for a threaded export (task 799)
	fs.createReadStream(f).pipe(r);
}).listen(0, '127.0.0.1');
await new Promise(r => srv.on('listening', r));
const prof = fs.mkdtempSync(path.join(B, 'chrome-prof-'));
const args = ['--mute-audio', '--window-size=500,300'];
if (!isWebGPU) args.push('--use-angle=vulkan');
if (process.env.CHROME_EXTRA) args.push(...process.env.CHROME_EXTRA.split(' '));
if (process.env.CHROME_EXTRA_JSON) args.push(...JSON.parse(process.env.CHROME_EXTRA_JSON)); // an argument with spaces in it, e.g. ["--js-flags=--a --b"]
let c = null;
try {
	c = await launchChrome({pw: {chromium}, mode: 'real', webglOnGpu: !isWebGPU, userDataDir: prof, args, launchOptions: {env: childEnv, viewport: {width: 300, height: 181}}});
	async function runOnce(out) {
		const p = await c.newPage();
		let bench = null; const logs = []; const errs = [];
		p.on('console', m => { const t = m.text(); if (t.startsWith('BENCH ')) bench = JSON.parse(t.slice(6)); else if (t.startsWith('FIRST_')) logs.push(t); else if (m.type() === 'error') errs.push(t.slice(0, 200)); });
		p.on('pageerror', e => errs.push(e.message));
		await p.addInitScript(() => {
			const all = window.__allRaf = [];
			const calls = window.__calls = {}; // per current frame
			let frameCalls = {};
			// Whole-page totals of every wrapped call (from page start, before the first frame too), and the status reads that blocked 1 ms or more.
			const tot = window.__glTot = {}, slow = window.__glSlow = [];
			function wrap(proto, names) {
				for (const n of names) {
					const o = proto[n]; if (typeof o !== 'function') continue;
					proto[n] = function (...a) { const t = performance.now(); const r = o.apply(this, a); const d = performance.now() - t; const e = frameCalls[n] || (frameCalls[n] = [0, 0]); e[0]++; e[1] += d; const g = tot[n] || (tot[n] = [0, 0]); g[0]++; g[1] += d; if (d >= 1 && (n === 'getShaderParameter' || n === 'getProgramParameter') && slow.length < 300) slow.push([n, Math.round(t), Math.round(d * 100) / 100]); return r; };
				}
			}
			if (window.WebGL2RenderingContext) wrap(WebGL2RenderingContext.prototype, ['compileShader', 'linkProgram', 'getProgramParameter', 'getShaderParameter', 'useProgram', 'texImage2D', 'texSubImage2D', 'texStorage2D', 'bufferData', 'bufferSubData', 'createProgram', 'getUniformLocation', 'getActiveUniform', 'readPixels', 'finish', 'flush', 'drawElements', 'drawArrays', 'drawElementsInstanced', 'getProgramInfoLog', 'generateMipmap', 'createTexture', 'clear']);
			if (window.GPUDevice) { wrap(GPUDevice.prototype, ['createShaderModule', 'createRenderPipeline', 'createComputePipeline', 'createRenderPipelineAsync', 'createComputePipelineAsync', 'createTexture', 'createBindGroup', 'createBuffer', 'createBindGroupLayout', 'createPipelineLayout', 'createCommandEncoder', 'createSampler']);
				wrap(GPUQueue.prototype, ['submit', 'writeTexture', 'writeBuffer', 'copyExternalImageToTexture']); }
			window.__boot = () => { window.__bootms = performance.now(); window.__bootRaf = all.length; window.__glBoot = JSON.parse(JSON.stringify(window.__glTot)); };
			const P = window.__p = {}; let cur = null; window.__mark = n => { window.__cur = n; cur = n; if (n) P[n] = []; }; window.__done = () => { window.__fin = 1; };
			const raf = window.requestAnimationFrame.bind(window);
			window.requestAnimationFrame = f => raf(t => {
				frameCalls = {}; const a = performance.now(); f(t); const d = performance.now() - a;
				if (cur) P[cur].push(d); if (all.length < 400) all.push({t: Math.round(a), d: Math.round(d * 100) / 100, calls: d > 4 ? Object.fromEntries(Object.entries(frameCalls).map(([k, v]) => [k, [v[0], Math.round(v[1] * 100) / 100]])) : undefined});
			});
		});
		await p.goto('http://127.0.0.1:' + srv.address().port + '/');
		try { if (process.env.SHOTPHASE) { for (const ph of process.env.SHOTPHASE.split(',')) { await p.waitForFunction(x => window.__cur === x, ph, {timeout: 100000, polling: 200}); await p.waitForTimeout(2500); await p.screenshot({path: process.env.SHOTDIR + '/' + ph + '.png'}); } }
			if (process.env.EARLY) await p.waitForFunction(() => window.__bootRaf !== undefined && window.__allRaf.length > window.__bootRaf + 150, null, {timeout: 60000, polling: 200}); else await p.waitForFunction(() => window.__fin, null, {timeout: 150000, polling: 1000}); } catch (e) { errs.push('TIMEOUT'); }
		if (process.env.SHOT) { await p.waitForTimeout(1500); await p.screenshot({path: process.env.SHOT.replace(/\.png$/, '') + (/\.\d+$/.exec(out)?.[0] || '') + '.png'}); } // (a later launch adds its number)
		const d = await p.evaluate(() => ({cb: Object.fromEntries(Object.entries(window.__p).map(([k, v]) => { const a = v.slice().sort((x, y) => x - y); return [k, {n: a.length, mean: a.reduce((x, y) => x + y, 0) / a.length, p50: a[a.length >> 1], p99: a[Math.floor(a.length * 0.99)]}]; })), boot: window.__bootms, glBoot: window.__glBoot, glTot: window.__glTot, glSlow: window.__glSlow, bootRaf: window.__bootRaf, raf: window.__allRaf, nav: performance.getEntriesByType('navigation')[0].toJSON(), res: performance.getEntriesByType('resource').map(r => [r.name.split('/').pop(), r.startTime|0, r.responseEnd|0, r.transferSize, r.decodedBodySize])}));
		fs.writeFileSync(out, JSON.stringify({root0, mode, ...d, logs, bench, sizes, errs: errs.slice(0, 5)}));
		if (process.env.IDB_DUMP) { // the files the page kept in user:// (the browser's IndexedDB "/userfs"): name -> bytes, written to IDB_DUMP/<name with / as _>
			const files = await p.evaluate(() => new Promise(res => { const rq = indexedDB.open('/userfs'); rq.onerror = () => res([]); rq.onsuccess = () => { const db = rq.result; const st = db.transaction('FILE_DATA', 'readonly').objectStore('FILE_DATA'); const out = []; const cur = st.openCursor(); cur.onsuccess = () => { const c = cur.result; if (!c) { db.close(); return res(out); } if (c.value && c.value.contents) out.push([String(c.key), Array.from(c.value.contents)]); c.continue(); }; cur.onerror = () => res(out); }; }));
			fs.mkdirSync(process.env.IDB_DUMP, {recursive: true});
			for (const [k, bytes] of files) fs.writeFileSync(path.join(process.env.IDB_DUMP, k.replace(/\//g, '_')), Buffer.from(bytes));
		}
		await p.close().catch(() => {});
	}
	// LAUNCHES=2 (task 799): the same browser profile opens the page again after SETTLE_MS (the first run's IndexedDB writes are done by then), so
	// what the first run kept in user:// is there for the second; the second run's result goes to <out>.2 (and so on).
	const launches = parseInt(process.env.LAUNCHES || '1');
	for (let i = 1; i <= launches; i++) {
		if (i > 1) await new Promise(r => setTimeout(r, parseInt(process.env.SETTLE_MS || '6000')));
		await runOnce(i === 1 ? out : out + '.' + i);
	}
} finally { if (c) await c.close().catch(() => {}); srv.close(); fs.rmSync(prof, {recursive: true, force: true}); }
