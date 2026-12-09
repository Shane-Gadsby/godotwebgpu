// A web export of project_plain/ (no atmosphere anywhere in the project): its scene shader must be the one the web had
// before the aerial perspective, and the many-textures material must draw. Prints the injected setting.
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node verify_plain.mjs --dir <export dir> --out <png>
//
// Hold the GPU lock. Exits 1 on an engine error, a validation error, or a setting other than 0.
import { createServer } from 'http';
import { readFileSync, existsSync, statSync } from 'fs';
import { join, extname, resolve } from 'path';
import { launchBrowser, assertRealAdapter } from '../lib/launch.mjs';

const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
const DIR = resolve(arg('dir'));
const OUT = resolve(arg('out'));
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
const server = createServer((q, r) => {
	const p = decodeURIComponent(q.url.split('?')[0]); const f = join(DIR, p === '/' ? 'index.html' : p);
	if (!existsSync(f) || !statSync(f).isFile()) { r.writeHead(404); r.end(); return; }
	r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	r.end(readFileSync(f));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const base = `http://127.0.0.1:${server.address().port}/`;
const browser = await launchBrowser('chrome', { mode: 'real', headless: false });
const page = await browser.newPage({ viewport: { width: 1280, height: 720 }, deviceScaleFactor: 1 });
const problems = [];
page.on('console', (m) => {
	const t = m.text();
	if (m.type() === 'error' || /SHADER ERROR|validation/i.test(t)) { problems.push(t.slice(0, 300)); console.log('[console]', t.slice(0, 300)); }
});
page.on('pageerror', (e) => { problems.push(String(e)); console.log('[pageerror]', String(e).slice(0, 300)); });
await page.goto(base, { waitUntil: 'load' });
console.log('adapter', JSON.stringify(await assertRealAdapter(page, { minSampledTextures: 48, label: 'verify_plain' })));
await page.goto(base + 'index.html', { waitUntil: 'load' });
await page.waitForFunction(() => window.plainReady === true, null, { timeout: 120000 });
const setting = await page.evaluate(() => window.plainSetting);
console.log('scene_feature_textures setting in the running project:', setting);
await page.waitForFunction(() => window.plainDraws > 90, null, { timeout: 60000 });
await page.locator('canvas').first().screenshot({ path: OUT });
// Shaders the engine had to translate at load time instead of finding them baked: a gap in the export-time bake.
const stats = await page.evaluate(() => { const s = globalThis.godotWebGPUShaderStats; return s ? { baked: s.baked, translated: s.translated, names: s.translatedShaders } : null; });
console.log('shader sources:', JSON.stringify(stats));
await browser.close();
server.close();
if (setting !== 0) { console.log('FAIL: the setting should be 0 for a project without the atmosphere'); process.exit(1); }
if (problems.length) { console.log(`FAIL: ${problems.length} problem(s) logged`); process.exit(1); }
console.log('PLAIN_OK');
