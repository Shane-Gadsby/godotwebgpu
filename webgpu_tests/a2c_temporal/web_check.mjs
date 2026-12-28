// Open the a2c_temporal export in real-GPU Chrome in one mode (?mode=), wait for "READY" and screenshot a few frames of
// the still scene. Prints GPU_ERRORS n (the device's uncaptured errors) and the converter's failures. Exit 0 when READY
// appeared with neither, 1 otherwise, 2 when the adapter is not the real card.
//
//   node web_check.mjs --dir <export dir> --mode fsr3_a2c --out <dir> [--shots 6]
import { createServer } from 'http';
import { readFileSync, existsSync, statSync, mkdirSync } from 'fs';
import { join, extname, resolve } from 'path';
import { launchBrowser, queryAdapter, isSoftwareAdapter } from '../lib/launch.mjs';

const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
const DIR = resolve(arg('dir'));
const MODE = arg('mode', 'fsr3_a2c');
const OUT = resolve(arg('out', '.'));
const SHOTS = +arg('shots', 6);
mkdirSync(OUT, { recursive: true });
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
const server = createServer((q, r) => {
	const p = decodeURIComponent(q.url.split('?')[0]);
	const f = join(DIR, p === '/' ? 'index.html' : p);
	if (!existsSync(f) || !statSync(f).isFile()) { r.writeHead(404); r.end(); return; }
	r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	r.end(readFileSync(f));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const port = server.address().port;
const browser = await launchBrowser('chrome', { mode: 'real', headless: false });
const context = await browser.newContext({ viewport: { width: 1280, height: 720 } });
await context.addInitScript(() => {
	window.__gpuErrors = [];
	const rdev = GPUAdapter.prototype.requestDevice;
	GPUAdapter.prototype.requestDevice = async function (d) {
		const dev = await rdev.call(this, d);
		dev.addEventListener('uncapturederror', (e) => window.__gpuErrors.push(String(e.error && e.error.message).slice(0, 400)));
		return dev;
	};
});
const page = await context.newPage();
const lines = [];
page.on('console', (m) => lines.push(m.text()));
await page.goto(`http://127.0.0.1:${port}/`);
const adapter = await queryAdapter(page);
if (!adapter || isSoftwareAdapter(adapter) || adapter.maxSampledTexturesPerShaderStage < 48) {
	console.log('FAIL adapter is not the real card: ' + JSON.stringify(adapter));
	await browser.close(); server.close();
	process.exit(2);
}
await page.goto(`http://127.0.0.1:${port}/?mode=${MODE}`);
const start = Date.now();
while (!lines.some((l) => l.startsWith('READY')) && Date.now() - start < 120000) await new Promise((r) => setTimeout(r, 250));
const ready = lines.some((l) => l.startsWith('READY'));
for (let i = 0; i < SHOTS; i++) {
	await new Promise((r) => setTimeout(r, 137));
	await page.screenshot({ path: `${OUT}/${MODE}_${i}.png` });
}
const gpuErrors = await page.evaluate(() => window.__gpuErrors).catch(() => []);
const failures = lines.filter((l) => /^(SCRIPT )?ERROR|WGSL|failed to (convert|compile)/i.test(l));
console.log(`MODE ${MODE} ready=${ready} GPU_ERRORS ${gpuErrors.length} LOG_ERRORS ${failures.length}`);
for (const e of [...gpuErrors, ...failures].slice(0, 8)) console.log('  ' + e);
await browser.close(); server.close();
process.exit(ready && gpuErrors.length === 0 && failures.length === 0 ? 0 : 1);
