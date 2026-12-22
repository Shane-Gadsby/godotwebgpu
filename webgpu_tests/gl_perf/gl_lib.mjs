// Shared by the gl_perf scripts: a static server for one web export, a launched Chrome on the real card with WebGL 2 on
// the card too (--use-angle=vulkan: without it a headed Chrome on Xvfb gives WebGL 2 on llvmpipe, pb proc browser-gpu),
// and a page open on the export with a scene query.
import { createServer } from 'http';
import { readFileSync, existsSync, statSync, readdirSync } from 'fs';
import { join, extname, resolve } from 'path';
import { execFileSync } from 'child_process';
import { launchChrome } from '../lib/launch.mjs';

export const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
export const flag = (n) => process.argv.includes(`--${n}`);
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };

export async function serve(dir) {
	const root = resolve(dir);
	const server = createServer((q, r) => {
		const p = decodeURIComponent(q.url.split('?')[0]); const f = join(root, p === '/' ? 'index.html' : p);
		if (!existsSync(f) || !statSync(f).isFile()) { r.writeHead(404); r.end(); return; }
		r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream', 'Content-Length': statSync(f).size, 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
		r.end(readFileSync(f));
	});
	await new Promise((r) => server.listen(0, '127.0.0.1', r));
	return { server, url: `http://127.0.0.1:${server.address().port}/` };
}

// The window is small on purpose: under Xvfb every presented frame is copied to the X server, ~22 ms for a 1280x720 window
// whatever the page draws (the GPU process spends it in SwapBuffers and the page's getParameter waits behind it), so a
// full-size window measures the copy, not WebGL (TASKS.md 3 trap 126). The canvas stays the project's 1280x720 (it is the
// page that sizes it, canvas_resize_policy=1); only the window it is shown in is small.
/** Launches Chrome (headed, real card, WebGL on the card), opens `dir`'s export with `?scene`, returns handles. */
export async function open(dir, scene, { uncapped = true, size = '', init = null, extraArgs = [] } = {}) {
	const { server, url } = await serve(dir);
	const browser = await launchChrome({ mode: 'real', headless: false, uncapped, webglOnGpu: !flag('default-gl'), args: extraArgs });
	const [w, h] = (size || process.env.GL_PERF_WINDOW || '320x180').split('x').map(Number);
	const page = await browser.newPage({ viewport: { width: w, height: h } });
	if (init) await page.addInitScript(init);
	if (flag('noscissorsync')) await page.addInitScript({ path: new URL('./gl_noscissorsync.js', import.meta.url).pathname });
	if (arg('skip', '')) { await page.addInitScript(`window.__glSkip = ${JSON.stringify(arg('skip', ''))};`); await page.addInitScript({ path: new URL('./gl_skip.js', import.meta.url).pathname }); }
	if (flag('filter')) { const only = arg('filter-only', ''); await page.addInitScript(`window.__glFilterOnly = ${JSON.stringify(only)};`); await page.addInitScript({ path: new URL('./gl_filter.js', import.meta.url).pathname }); }
	await page.addInitScript(() => {
		window.__frames = 0; const raf = window.requestAnimationFrame.bind(window);
		window.requestAnimationFrame = (cb) => raf((t) => { window.__frames++; cb(t); });
	});
	const logs = [];
	page.on('console', (m) => logs.push(m.text()));
	page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
	await page.goto(url + (scene ? '?' + scene : ''));
	const close = async () => { await browser.close(); server.close(); };
	return { page, browser, logs, close };
}

/** Waits until the page has printed the ramp's "fixed ramp=" line (the scene is built), then `extra` ms more. */
export async function ready(b, extra = 4000, timeout = 120000) {
	if (!/fixed_n/.test(b.page.url())) { await sleep(Math.max(extra, 8000)); return; } // not a ramp page: a fixed wait
	const t0 = Date.now();
	while (!b.logs.some((l) => l.includes('fixed ramp=')) && Date.now() - t0 < timeout) await sleep(250);
	if (!b.logs.some((l) => l.includes('fixed ramp='))) throw new Error('scene not ready: ' + b.logs.slice(-5).join(' | '));
	await sleep(extra);
}

export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
export const median = (a) => { const s = [...a].sort((x, y) => x - y); return s.length ? s[Math.floor(s.length / 2)] : NaN; };

/** CPU seconds per Chrome thread, by process type, for Chrome (and every child) started by `browser`: { 'gpu-process/CrGpuMain': s, ... }. */
export function threadCpu(browser) {
	const rows = execFileSync('ps', ['-eo', 'pid,ppid,args', '--no-headers'], { encoding: 'utf8' }).split('\n').filter(Boolean).map((l) => {
		const m = l.trim().match(/^(\d+)\s+(\d+)\s+(.*)$/); return m && { pid: +m[1], ppid: +m[2], args: m[3] };
	}).filter(Boolean);
	const kids = new Set(rows.filter((r) => /playwright_chromiumdev_profile|chrome-profile-/.test(r.args)).map((r) => r.pid)); let grew = true;
	while (grew) { grew = false; for (const r of rows) if (!kids.has(r.pid) && kids.has(r.ppid)) { kids.add(r.pid); grew = true; } }
	const out = {}; const tick = 100;
	for (const r of rows) {
		if (!kids.has(r.pid)) continue;
		const type = (r.args.match(/--type=([\w-]+)/) || [, 'browser'])[1];
		let tasks; try { tasks = readdirSync(`/proc/${r.pid}/task`); } catch { continue; }
		for (const t of tasks) {
			try {
				const st = readFileSync(`/proc/${r.pid}/task/${t}/stat`, 'utf8'); const i = st.lastIndexOf(')'); const comm = st.slice(st.indexOf('(') + 1, i);
				const f = st.slice(i + 2).split(' '); const cpu = (+f[11] + +f[12]) / tick;
				const key = `${type}/${comm.replace(/[0-9]+$/, '')}`; out[key] = (out[key] || 0) + cpu;
			} catch { /* thread gone */ }
		}
	}
	return out;
}

/** Difference of two threadCpu() samples, as the busiest `n` threads: [[name, cpu seconds]]. */
export function cpuDelta(a, b, n = 6) {
	return Object.entries(b).map(([k, v]) => [k, v - (a[k] || 0)]).sort((x, y) => y[1] - x[1]).slice(0, n);
}
