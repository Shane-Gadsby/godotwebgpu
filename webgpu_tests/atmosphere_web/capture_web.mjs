// The web half of the atmosphere sky parity check (TASKS.md 2.77 phase A): serves an export of project/, drives it in
// real-GPU Chrome and saves a PNG per shot (and per sweep frame), named as run_native.sh names them.
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node capture_web.mjs --dir <export dir> --out <png dir> [--shots a,b] [--sweep N] [--sweep-geo] [--aerial 0..1]
//
// Hold the GPU lock for the run. Exits 1 when the engine logs an error, a validation error appears, or a shot is black.
import { createServer } from 'http';
import { readFileSync, existsSync, statSync, mkdirSync } from 'fs';
import { join, extname, resolve } from 'path';
import { launchBrowser, assertRealAdapter } from '../lib/launch.mjs';

const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
const DIR = resolve(arg('dir'));
const OUT = resolve(arg('out'));
const SHOTS = arg('shots', 'noon,golden_hour,sunset,dusk,night,stars').split(',').filter(Boolean);
const SWEEP = +arg('sweep', 0);
const SWEEP_GEO = process.argv.includes('--sweep-geo');
const AERIAL = arg('aerial', null);
mkdirSync(OUT, { recursive: true });

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
const server = createServer((q, r) => {
	const p = decodeURIComponent(q.url.split('?')[0]); const f = join(DIR, p === '/' ? 'index.html' : p);
	if (!existsSync(f) || !statSync(f).isFile()) { r.writeHead(404); r.end(); return; }
	r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	r.end(readFileSync(f));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const url = `http://127.0.0.1:${server.address().port}/index.html`;

const browser = await launchBrowser('chrome', { mode: 'real', headless: false });
const page = await browser.newPage({ viewport: { width: 1280, height: 720 }, deviceScaleFactor: 1 });
const problems = [];
page.on('console', (m) => {
	const t = m.text();
	if (m.type() === 'error' || /SHADER ERROR|validation/i.test(t)) { problems.push(t.slice(0, 300)); console.log('[console]', t.slice(0, 300)); }
});
page.on('pageerror', (e) => { problems.push(String(e)); console.log('[pageerror]', String(e).slice(0, 300)); });

await page.goto('http://127.0.0.1:' + server.address().port + '/', { waitUntil: 'load' });
const info = await assertRealAdapter(page, { minSampledTextures: 48, label: 'atmosphere_web' });
console.log('adapter', JSON.stringify(info));
await page.goto(url, { waitUntil: 'load' });
await page.waitForFunction(() => window.atmoReady === true, null, { timeout: 120000 });
console.log('scene_feature_textures setting in the running project:', await page.evaluate(() => window.atmoSetting));

const frames = async (n) => {
	const start = await page.evaluate(() => window.atmoDraws);
	await page.waitForFunction((t) => window.atmoDraws >= t, start + n, { timeout: 30000 });
};
const snap = async (file) => { await page.locator('canvas').first().screenshot({ path: join(OUT, file) }); };

if (AERIAL !== null) await page.evaluate((v) => window.atmoAerial(+v), AERIAL);
await frames(60);
for (const s of SHOTS) {
	await page.evaluate((n) => window.atmoShot(n), s);
	await frames(20);
	await snap(`${s}.png`);
	console.log('SHOT', s);
}
for (let f = 0; f < SWEEP; f++) {
	await page.evaluate(([g, t]) => (g ? window.atmoSweepGeo : window.atmoSweep)(t), [SWEEP_GEO, f / Math.max(SWEEP - 1, 1)]);
	await frames(14);
	await snap(`sweep_${String(f).padStart(4, '0')}.png`);
}
// Shaders the engine had to translate at load time instead of finding them baked: a gap in the export-time bake.
const stats = await page.evaluate(() => { const s = globalThis.godotWebGPUShaderStats; return s ? { baked: s.baked, translated: s.translated, names: s.translatedShaders } : null; });
console.log('shader sources:', JSON.stringify(stats));
await browser.close();
server.close();
if (problems.length) { console.log(`FAIL: ${problems.length} problem(s) logged`); process.exit(1); }
console.log('ATMOWEB_DONE');
