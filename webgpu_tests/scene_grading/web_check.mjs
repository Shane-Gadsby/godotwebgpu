// Open the scene grading export in real-GPU Chrome, step it through every case of cases.json (window.sgCase, answered by
// window.sgShown) and screenshot the canvas for model.py check-png. Exit 0 when every case was shown with no GPU or
// engine error, 2 when the adapter is not the real card.
//
//   node web_check.mjs --dir <export dir> --renderer webgpu|webgl --cases <cases.json> --out <dir>
import { createServer } from 'http';
import { readFileSync, existsSync, statSync, mkdirSync } from 'fs';
import { join, extname, resolve } from 'path';
import { launchBrowser, queryAdapter, isSoftwareAdapter } from '../lib/launch.mjs';

const arg = (n) => process.argv[process.argv.indexOf(`--${n}`) + 1];
const DIR = resolve(arg('dir'));
const RENDERER = arg('renderer');
const CASES = JSON.parse(readFileSync(arg('cases'))).cases.length;
const OUT = resolve(arg('out'));
mkdirSync(OUT, { recursive: true });
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
const server = createServer((q, r) => {
	const p = decodeURIComponent(q.url.split('?')[0]);
	const f = join(DIR, p === '/' ? 'index.html' : p);
	if (!existsSync(f) || !statSync(f).isFile()) {
		r.writeHead(404);
		r.end();
		return;
	}
	r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	r.end(readFileSync(f));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const url = `http://127.0.0.1:${server.address().port}/`;
const browser = await launchBrowser('chrome', { mode: 'real', headless: false });
const finish = async (code) => {
	await browser.close();
	server.close();
	process.exit(code);
};
const context = await browser.newContext({ viewport: { width: 480, height: 240 }, deviceScaleFactor: 1 });
await context.addInitScript(() => {
	window.__gpuErrors = [];
	if (!window.GPUAdapter) {
		return;
	}
	const requestDevice = GPUAdapter.prototype.requestDevice;
	GPUAdapter.prototype.requestDevice = async function (d) {
		const device = await requestDevice.call(this, d);
		device.addEventListener('uncapturederror', (e) => window.__gpuErrors.push(String(e.error && e.error.message).slice(0, 400)));
		return device;
	};
});
const page = await context.newPage();
const lines = [];
page.on('console', (m) => lines.push(m.text()));
await page.goto(url);
const adapter = await queryAdapter(page);
if (!adapter || isSoftwareAdapter(adapter) || adapter.maxSampledTexturesPerShaderStage < 48) {
	console.log('FAIL adapter is not the real card: ' + JSON.stringify(adapter));
	await finish(2);
}
// Warm up: the first frames can be on screen before the renderer has drawn anything (its shaders are still compiling).
await page.evaluate(() => {
	window.sgCase = 1;
});
await page.waitForFunction(() => window.sgShown === 1, null, { timeout: 90000 }).catch(() => {});
await new Promise((r) => setTimeout(r, 3000));
let shown = 0;
for (let i = 0; i < CASES; i++) {
	await page.evaluate((n) => {
		window.sgCase = n;
	}, i);
	try {
		await page.waitForFunction((n) => window.sgShown === n, i, { timeout: 90000 });
	} catch {
		break;
	}
	await page.locator('canvas').screenshot({ path: `${OUT}/case_${i}.png` });
	shown++;
}
const gpuErrors = await page.evaluate(() => window.__gpuErrors);
const failures = lines.filter((l) => /^(USER |SCRIPT |SHADER )?ERROR|WGSL|failed to (convert|compile)/i.test(l));
const api = lines.find((l) => /WebGPU|WebGL|OpenGL/.test(l)) || '';
console.log(`${RENDERER}: shown ${shown}/${CASES} GPU_ERRORS ${gpuErrors.length} LOG_ERRORS ${failures.length} ${api}`);
for (const e of [...gpuErrors, ...failures].slice(0, 8)) {
	console.log('  ' + e);
}
await finish(shown === CASES && gpuErrors.length === 0 && failures.length === 0 ? 0 : 1);
