// Open the shadow_clipmap_web export in real-GPU Chrome, wait for a console marker and print the page's SHADOWCLIPMAP / FROZEN lines,
// the most sampled textures any render pipeline's fragment stage binds, and every WebGPU validation error or console
// error the page reported. Exit 0 when the marker appeared with no validation error, 1 on a timeout or an error, 2 when
// the adapter is not the real card.
//
//   node web_check.mjs --dir <export dir> --query "?mode=near" --wait FROZEN [--png file] [--video dir] [--seconds 9]
//   --ua <user agent> sets the page's navigator.userAgent (the phone cap: web_android, web_ios).
//   --video records the page (Playwright's screencast, webm) for --seconds after the marker; the caller encodes H.264.
import { createServer } from 'http';
import { readFileSync, existsSync, statSync } from 'fs';
import { join, extname, resolve } from 'path';
import { launchBrowser, queryAdapter, isSoftwareAdapter } from '../lib/launch.mjs';

const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
const DIR = resolve(arg('dir'));
const QUERY = arg('query', '');
const WAIT = arg('wait', 'FROZEN');
const PNG = arg('png', '');
const VIDEO = arg('video', '');
const SECONDS = +arg('seconds', 9);
const TIMEOUT = +arg('timeout', 120000);
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png', '.bin': 'application/octet-stream' };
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
const ctxOpts = { viewport: { width: 1280, height: 720 } };
// --ua <string>: the page's navigator.userAgent, which is what OS.has_feature("web_android") / ("web_ios") read.
if (arg('ua', '')) ctxOpts.userAgent = arg('ua', '');
if (VIDEO) ctxOpts.recordVideo = { dir: VIDEO, size: { width: 1280, height: 720 } };
const ctxStart = Date.now();
const context = await browser.newContext(ctxOpts);
await context.addInitScript(() => {
	const bgl = new WeakMap();
	const cbgl = GPUDevice.prototype.createBindGroupLayout;
	GPUDevice.prototype.createBindGroupLayout = function (d) { const l = cbgl.call(this, d); bgl.set(l, d.entries || []); return l; };
	const pls = new WeakMap();
	const cpl = GPUDevice.prototype.createPipelineLayout;
	GPUDevice.prototype.createPipelineLayout = function (d) { const l = cpl.call(this, d); pls.set(l, d.bindGroupLayouts || []); return l; };
	window.__pipes = [];
	window.__gpuErrors = [];
	const frag = (layout) => {
		let tex = 0;
		for (const g of pls.get(layout) || []) for (const e of bgl.get(g) || []) if ((e.visibility & 2) && e.texture) tex++;
		return tex;
	};
	for (const name of ['createRenderPipeline', 'createRenderPipelineAsync']) {
		const o = GPUDevice.prototype[name];
		GPUDevice.prototype[name] = function (d) {
			try { window.__pipes.push({ label: d.label || '', fragTex: frag(d.layout) }); } catch (e) { /* counting only */ }
			return o.call(this, d);
		};
	}
	const rd = GPUAdapter.prototype.requestDevice;
	GPUAdapter.prototype.requestDevice = async function (d) {
		const dev = await rd.call(this, d);
		dev.addEventListener('uncapturederror', (e) => window.__gpuErrors.push(String(e.error && e.error.message || e.error)));
		return dev;
	};
});
const page = await context.newPage();
const lines = [];
const errors = [];
let hit = false;
let hitAt = 0;
page.on('console', (m) => {
	const t = m.text();
	lines.push(t);
	if (t.includes(WAIT) && !hit) { hit = true; hitAt = Date.now() - ctxStart; }
	if (/Failed to load resource/.test(t)) return;
	if (m.type() === 'error' || /validation|Invalid |error:/i.test(t)) errors.push(t.slice(0, 300));
});
page.on('pageerror', (e) => errors.push('pageerror: ' + String(e).slice(0, 300)));
await page.goto(`http://127.0.0.1:${port}/`);
const ad = await queryAdapter(page);
if (!ad || isSoftwareAdapter(ad) || ad.maxSampledTexturesPerShaderStage < 48) {
	console.log('FAIL adapter is not the real card: ' + JSON.stringify(ad));
	await browser.close(); server.close();
	process.exit(2);
}
await page.goto(`http://127.0.0.1:${port}/${QUERY}`);
const t0 = Date.now();
while (!hit && Date.now() - t0 < TIMEOUT) await new Promise((r) => setTimeout(r, 250));
await new Promise((r) => setTimeout(r, 1000));
if (VIDEO) await new Promise((r) => setTimeout(r, SECONDS * 1000));
if (PNG) await page.screenshot({ path: PNG });
const pipes = await page.evaluate(() => window.__pipes).catch(() => []);
const gpuErrors = await page.evaluate(() => window.__gpuErrors).catch(() => []);
const maxFrag = pipes.reduce((m, p) => Math.max(m, p.fragTex || 0), 0);
console.log(lines.filter((l) => /^Godot Engine v|SHADOWCLIPMAP|CLIPMAP_INFO|FROZEN/.test(l)).join('\n'));
console.log(`max fragment sampled textures ${maxFrag} of ${ad.maxSampledTexturesPerShaderStage} in ${pipes.length} render pipelines`);
for (const e of errors) console.log('CONSOLE ERROR: ' + e);
for (const e of gpuErrors) console.log('GPU ERROR: ' + e);
console.log(`errors ${errors.length + gpuErrors.length}`);
if (VIDEO) console.log(`marker_at_ms ${hitAt}`);
await context.close();
await browser.close(); server.close();
process.exit(hit && errors.length + gpuErrors.length === 0 ? 0 : 1);
