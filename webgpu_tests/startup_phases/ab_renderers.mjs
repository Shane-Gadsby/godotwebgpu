/**
 * The same game's start-up in two or more exports (a WebGPU one against a WebGL 2 one), measured by ONE tool: the time on the
 * page's own clock (performance.now(), zero at the navigation) of two marks the game itself writes, the first autoload's
 * _ready() and the first frame, so no export needs the engine's phase hooks (board task 511).
 *
 * The game must set `window.__markAutoload` and `window.__markFrame1` (the fixture does it from a first autoload through
 * JavaScriptBridge.eval). Rounds are interleaved (A B A B ...), each load in a fresh cold Chrome profile, headed on the real
 * card under Xvfb with `--use-angle=vulkan` so WebGL 2 is on the card too (it is llvmpipe without it, pb proc browser-gpu).
 * Files are served gzipped from loopback, as a static host would. Check the machine is idle first: pb proc gpu-preflight.
 *
 *   xvfb-run -a -s "-screen 0 1280x800x24" node ab_renderers.mjs --dirs webgpu=<dir>,webgl2=<dir> [--rounds 6] [--wait 60000] [--no-compress]
 */
import { createServer } from 'http';
import { gzipSync } from 'zlib';
import { readFileSync, existsSync, statSync } from 'fs';
import { join, extname, resolve } from 'path';
import * as launcher from '../lib/launch.mjs';

const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
const flag = (n) => process.argv.includes(`--${n}`);
const VARIANTS = (arg('dirs') || '').split(',').filter(Boolean).map((s) => { const [label, dir] = s.split('='); return { label, dir: resolve(dir) }; });
if (VARIANTS.length < 1) { console.error('usage: --dirs label=dir,label=dir [--rounds N] [--wait ms] [--no-compress]'); process.exit(2); }
const ROUNDS = +arg('rounds', 6), WAIT = +arg('wait', 60000), COMPRESS = !flag('no-compress');
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png', '.pck': 'application/octet-stream', '.json': 'application/json' };
const COMPRESSIBLE = /\.(wasm|pck|js|json|html|bin)$/i;
const gz = new Map();

function serve(root) {
	const server = createServer((req, res) => {
		const p = decodeURIComponent(req.url.split('?')[0]);
		const f = join(root, p === '/' ? 'index.html' : p);
		if (!existsSync(f) || !statSync(f).isFile()) { res.writeHead(404); res.end(); return; }
		const headers = { 'Content-Type': MIME[extname(f)] || 'application/octet-stream', 'Cache-Control': 'no-store' };
		let body = readFileSync(f);
		if (COMPRESS && COMPRESSIBLE.test(f)) {
			if (!gz.has(f)) { gz.set(f, gzipSync(body, { level: 6 })); }
			body = gz.get(f); headers['Content-Encoding'] = 'gzip';
		}
		headers['Content-Length'] = body.length;
		res.writeHead(200, headers); res.end(body);
	});
	return new Promise((r) => server.listen(0, '127.0.0.1', () => r(server)));
}

const servers = [];
for (const v of VARIANTS) { v.server = await serve(v.dir); v.port = v.server.address().port; v.runs = []; }

async function once(v) {
	const ctx = await launcher.launchChrome({ mode: 'real', headless: false, userDataDir: true,
		args: ['--use-angle=vulkan', '--disable-gpu-shader-disk-cache', ...launcher.ANTI_THROTTLING_ARGS], launchOptions: { viewport: { width: 1280, height: 720 } } });
	try {
		const page = await ctx.newPage();
		const log = [];
		page.on('response', (r) => { if (r.status() >= 400 && !r.url().endsWith('/favicon.ico')) { log.push(`${r.status()} ${r.url().replace(/^https?:\/\/[^/]+/, '')}`); } });
		page.on('console', (m) => { if (m.type() === 'error' && !/Failed to load resource/.test(m.text())) { log.push(m.text().slice(0, 160)); } });
		await page.goto(`http://127.0.0.1:${v.port}/index.html`, { waitUntil: 'commit' });
		const t0 = Date.now();
		let marks = null;
		while (Date.now() - t0 < WAIT) {
			marks = await page.evaluate(() => ({ a: window.__markAutoload, f: window.__markFrame1 })).catch(() => null);
			if (marks && marks.f !== undefined) { break; }
			await new Promise((r) => setTimeout(r, 25));
		}
		if (!marks || marks.f === undefined) { return { error: 'no first frame', log }; }
		return { autoload: marks.a, frame1: marks.f, log };
	} finally { await ctx.close(); }
}

const med = (a) => { const s = [...a].sort((x, y) => x - y); return s.length ? (s.length % 2 ? s[(s.length - 1) / 2] : (s[s.length / 2 - 1] + s[s.length / 2]) / 2) : NaN; };
for (let r = 0; r < ROUNDS; r++) {
	const order = r % 2 ? [...VARIANTS].reverse() : VARIANTS;
	for (const v of order) {
		const res = await once(v);
		v.runs.push(res);
		console.log(`round ${r + 1} ${v.label.padEnd(10)} ${res.error ? res.error : `autoload ${res.autoload.toFixed(0)} ms  first frame ${res.frame1.toFixed(0)} ms`}${res.log.length ? `  [${res.log.length} console errors: ${res.log[0]}]` : ''}`);
	}
}
console.log('\nlabel       n   autoload ms (median / min / max)      first frame ms (median / min / max)');
for (const v of VARIANTS) {
	const ok = v.runs.filter((x) => !x.error);
	const a = ok.map((x) => x.autoload), f = ok.map((x) => x.frame1);
	console.log(`${v.label.padEnd(10)} ${String(ok.length).padStart(2)}   ${med(a).toFixed(0).padStart(6)} / ${Math.min(...a).toFixed(0)} / ${Math.max(...a).toFixed(0)}`.padEnd(60) + `${med(f).toFixed(0).padStart(6)} / ${Math.min(...f).toFixed(0)} / ${Math.max(...f).toFixed(0)}`);
}
for (const v of VARIANTS) { v.server.close(); }
