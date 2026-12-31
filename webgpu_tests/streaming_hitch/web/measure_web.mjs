// Board task 158 (TASKS.md 2.74): do web exports hitch when a streamed section's textures and meshes upload, and is
// the time in the upload calls themselves (what a per-frame byte budget on writeBuffer/writeTexture would spread)?
//
// Serves a web export of the streaming rig (export.sh), flies it in real-GPU Chrome and records, per animation frame:
// the interval since the last frame, how long the page's rAF callback (Godot's main loop, nothreads) ran, and the bytes
// and milliseconds spent inside GPUQueue.writeTexture / writeBuffer / submit. Prints a summary and writes the frames
// as JSON.
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node measure_web.mjs --dir <export dir> --out <frames.json> \
//       [--query "mode=threaded&dir=sec2k&nsec=10&secs=30&ahead=2"] [--uncapped]
//
// Hold the GPU lock for the run (pb proc gpu-preflight).
import { createServer } from 'http';
import { readFileSync, existsSync, statSync, writeFileSync } from 'fs';
import { join, extname, resolve } from 'path';
import { launchBrowser, assertRealAdapter } from '../../lib/launch.mjs';

const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
const DIR = resolve(arg('dir'));
const OUT = arg('out', null);
const QUERY = arg('query', 'mode=threaded&dir=sec2k&nsec=10&secs=30&ahead=2&subvp=1');
const UNCAPPED = process.argv.includes('--uncapped');
// A small page (gpu-under-xvfb: a full-size window on Xvfb costs ~70 ms a frame in copies); the rig renders 1920x1080
// in a SubViewport (subvp=1 in the query).
const [VW, VH] = arg('view', '480x270').split('x').map(Number);

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
const server = createServer((q, r) => {
	const p = decodeURIComponent(q.url.split('?')[0]); const f = join(DIR, p === '/' ? 'index.html' : p);
	if (!existsSync(f) || !statSync(f).isFile()) { r.writeHead(404); r.end(); return; }
	r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	r.end(readFileSync(f));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const base = `http://127.0.0.1:${server.address().port}`;

const browser = await launchBrowser('chrome', { mode: 'real', headless: false, uncapped: UNCAPPED });
const page = await browser.newPage({ viewport: { width: VW, height: VH }, deviceScaleFactor: 1 });
const problems = [];
page.on('console', (m) => {
	const t = m.text();
	if (/^STATS|instance/.test(t)) console.log('[console]', t.slice(0, 400));
	if (m.type() === 'error' || /SHADER ERROR|validation/i.test(t)) { problems.push(t.slice(0, 300)); console.log('[console]', t.slice(0, 300)); }
});
page.on('pageerror', (e) => { problems.push(String(e)); console.log('[pageerror]', String(e).slice(0, 300)); });

await page.addInitScript(() => {
	const frames = [];
	let lastQueue = null;
	let cur = { wtB: 0, wtMs: 0, wtN: 0, wbB: 0, wbMs: 0, wbN: 0, subMs: 0, subN: 0, outMs: 0 };
	window.__stream = { frames, recording: false };
	const wrap = (proto, name, key) => {
		const orig = proto[name];
		proto[name] = function (...a) {
			const t0 = performance.now();
			const r = orig.apply(this, a);
			const d = performance.now() - t0;
			if (key === 'wt') {
				const data = a[1];
				cur.wtB += data.byteLength ?? 0;
				cur.wtMs += d; cur.wtN++;
			} else if (key === 'wb') {
				const data = a[2];
				const size = a[4] !== undefined ? a[4] : (data.byteLength ?? data.length ?? 0) - (a[3] || 0);
				cur.wbB += size * (data.BYTES_PER_ELEMENT || 1);
				cur.wbMs += d; cur.wbN++;
			} else {
				lastQueue = this;
				cur.subMs += d; cur.subN++;
			}
			return r;
		};
	};
	// Textures of 2048 and up created: tells "two textures" from "one texture uploaded twice".
	window.__bigTextures = 0;
	const ct = GPUDevice.prototype.createTexture;
	GPUDevice.prototype.createTexture = function (d) {
		const w = d && d.size ? (d.size.width ?? d.size[0]) : 0;
		if (w >= 2048) window.__bigTextures++;
		return ct.call(this, d);
	};
	wrap(GPUQueue.prototype, 'writeTexture', 'wt');
	wrap(GPUQueue.prototype, 'writeBuffer', 'wb');
	wrap(GPUQueue.prototype, 'submit', 'sub');
	const raf = window.requestAnimationFrame.bind(window);
	let last = 0;
	window.requestAnimationFrame = (cb) => raf((ts) => {
		const t0 = performance.now();
		// Work done outside rAF callbacks since the last one (timers, fetch callbacks) lands in this frame's bucket too.
		const pre = cur;
		cur = { wtB: 0, wtMs: 0, wtN: 0, wbB: 0, wbMs: 0, wbN: 0, subMs: 0, subN: 0, outMs: 0 };
		try { cb(ts); } finally {
			const t1 = performance.now();
			if (window.__stream.recording) {
				const f = { t: t0, end: t1, dt: last ? t0 - last : 0, cb: t1 - t0, ...cur,
					preWtB: pre.wtB, preWtMs: pre.wtMs, preWbB: pre.wbB, preWbMs: pre.wbMs, done: 0 };
				frames.push(f);
				// When the GPU finishes everything submitted up to this frame: its GPU time is done minus the later of the
				// previous frame's done and this frame's submit.
				if (cur.subN && lastQueue) lastQueue.onSubmittedWorkDone().then(() => { f.done = performance.now(); });
			}
			last = t0;
			cur = { wtB: 0, wtMs: 0, wtN: 0, wbB: 0, wbMs: 0, wbN: 0, subMs: 0, subN: 0, outMs: 0 };
		}
	});
});

await page.goto(base + '/', { waitUntil: 'load' });
const info = await assertRealAdapter(page, { minSampledTextures: 48, label: 'streaming_hitch web' });
console.log('adapter', JSON.stringify(info));
await page.goto(`${base}/index.html?${QUERY}`, { waitUntil: 'load' });
// Start recording once the engine draws (the first rAF callbacks are the boot).
await page.waitForFunction(() => window.flyMarks && window.flyMarks.length >= 1, null, { timeout: 180000 });
await page.evaluate(() => { window.__stream.recording = true; });
await page.waitForFunction(() => window.flyDone === true, null, { timeout: 300000, polling: 500 });
const frames = await page.evaluate(() => window.__stream.frames);
const bigTextures = await page.evaluate(() => window.__bigTextures);
const marks = await page.evaluate(() => window.flyMarks);
const stats = await page.evaluate(() => { const s = globalThis.godotWebGPUShaderStats; return s ? { baked: s.baked, translated: s.translated } : null; });
await browser.close();
server.close();

for (let i = 0; i < frames.length; i++) {
	const f = frames[i];
	let prevDone = 0;
	for (let j = i - 1; j >= 0; j--) { if (frames[j].done) { prevDone = frames[j].done; break; } }
	f.gpu = f.done ? f.done - Math.max(prevDone, f.end) : 0;
}
// Summary: skip the first two seconds (startup sections, pipelines).
const t0 = frames.length ? frames[0].t : 0;
const steady = frames.filter((f) => f.t - t0 > 2000);
const pct = (a, p) => { const s = [...a].sort((x, y) => x - y); return s.length ? s[Math.min(s.length - 1, Math.floor(p * s.length))] : 0; };
const MB = 1048576;
const up = (f) => f.wtB + f.wbB + f.preWtB + f.preWbB;
const big = steady.filter((f) => up(f) > 1 * MB);
const quiet = steady.filter((f) => up(f) < 0.25 * MB);
const line = (name, set) => {
	const dt = set.map((f) => f.dt), cb = set.map((f) => f.cb), w = set.map((f) => f.wtMs + f.wbMs + f.preWtMs + f.preWbMs);
	const g = set.map((f) => f.gpu);
	console.log(`${name.padEnd(22)} n=${String(set.length).padStart(5)}  dt p50 ${pct(dt, 0.5).toFixed(2)} p99 ${pct(dt, 0.99).toFixed(2)} max ${Math.max(0, ...dt).toFixed(2)}` +
		`  gpu p50 ${pct(g, 0.5).toFixed(2)} p99 ${pct(g, 0.99).toFixed(2)} max ${Math.max(0, ...g).toFixed(2)}` +
		`  cb p50 ${pct(cb, 0.5).toFixed(2)} max ${Math.max(0, ...cb).toFixed(2)}  write ms p50 ${pct(w, 0.5).toFixed(2)} max ${Math.max(0, ...w).toFixed(2)}`);
};
if (UNCAPPED) {
	console.log('uncapped: the frame intervals above and below are the queue in Chrome, not stutter; compare fps and GPU ms (task 1217)');
}
console.log(`query: ${QUERY}  uncapped: ${UNCAPPED}  frames: ${frames.length}  sections instanced: ${marks.length}`);
line('all (after 2 s)', steady);
line('frames > 1 MB uploaded', big);
line('frames < 256 KB', quiet);
const totB = steady.reduce((s, f) => s + up(f), 0);
console.log(`uploaded ${(totB / MB).toFixed(1)} MB in ${steady.length} frames; writeTexture ${steady.reduce((s, f) => s + f.wtN, 0)} calls, writeBuffer ${steady.reduce((s, f) => s + f.wbN, 0)}`);
// The worst frames, with what they uploaded and the frames right after (the GPU process digesting the copies).
const worst = [...steady].sort((a, b) => b.dt - a.dt).slice(0, 12);
for (const f of worst) {
	const i = frames.indexOf(f);
	const next = frames.slice(i + 1, i + 4).map((g) => g.dt.toFixed(1)).join(',');
	const prevUp = frames.slice(Math.max(0, i - 3), i).map((g) => (up(g) / MB).toFixed(1)).join(',');
	console.log(`  worst dt ${f.dt.toFixed(1)} ms gpu ${f.gpu.toFixed(1)} next-gpu ${frames.slice(i + 1, i + 4).map((g) => g.gpu.toFixed(1)).join(',')} cb ${f.cb.toFixed(1)} up ${(up(f) / MB).toFixed(1)} MB (wt ${f.wtMs.toFixed(1)} ms/${f.wtN}, wb ${f.wbMs.toFixed(1)} ms/${f.wbN}, sub ${f.subMs.toFixed(1)}) prev-up ${prevUp} next-dt ${next}`);
}
console.log('textures of 2048 and up created:', bigTextures);
console.log('shader sources:', JSON.stringify(stats));
if (OUT) writeFileSync(OUT, JSON.stringify({ query: QUERY, uncapped: UNCAPPED, frames, marks }));
if (problems.length) { console.log(`problems: ${problems.length}`); }
console.log('MEASURE_DONE');
