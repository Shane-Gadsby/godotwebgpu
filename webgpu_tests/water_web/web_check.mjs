// Open the water_web export in real-GPU Chrome, wait for a console marker and print the page's OCEAN / VERIFY lines, then
// the most sampled textures any render pipeline's fragment stage binds (the ocean material must stay inside the
// adapter's 48). Exit 0 when the marker appeared, 1 on a timeout, 2 when the adapter is not the real card.
//
//   node web_check.mjs --dir <export dir> --query "?q=2&mode=verify&beach=0" --wait "VERIFY q=" [--png file] [--timeout ms]
//   node web_check.mjs --dir <export dir> --query "?mode=dive&lockstep=1" --wait DIVE_DONE --frames-dir <dir> --frames 480
//       (the second form steps the scene one frame at a time and saves a screenshot of each: the underwater video's frames)
// Every run also prints GPU_ERRORS n: the device's uncaptured errors (validation errors, a failed pipeline), which the
// engine reports and carries on from; a run that has any is not a pass.
import { createServer } from 'http';
import { readFileSync, existsSync, statSync } from 'fs';
import { join, extname, resolve, dirname } from 'path';
import { fileURLToPath } from 'url';
import { launchBrowser, queryAdapter, isSoftwareAdapter } from '../lib/launch.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
void HERE;
const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
const DIR = resolve(arg('dir'));
const QUERY = arg('query', '');
const WAIT = arg('wait', 'FROZEN');
const PNG = arg('png', '');
const TIMEOUT = +arg('timeout', 120000);
const FRAMES_DIR = arg('frames-dir', '');
const FRAMES = +arg('frames', 0);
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
const context = await browser.newContext({ viewport: { width: 1280, height: 720 } });
await context.addInitScript(() => {
	const bgl = new WeakMap();
	const cbgl = GPUDevice.prototype.createBindGroupLayout;
	GPUDevice.prototype.createBindGroupLayout = function (d) { const l = cbgl.call(this, d); bgl.set(l, d.entries || []); return l; };
	const pls = new WeakMap();
	const cpl = GPUDevice.prototype.createPipelineLayout;
	GPUDevice.prototype.createPipelineLayout = function (d) { const l = cpl.call(this, d); pls.set(l, d.bindGroupLayouts || []); return l; };
	window.__gpuErrors = [];
	const rdev = GPUAdapter.prototype.requestDevice;
	GPUAdapter.prototype.requestDevice = async function (d) {
		const dev = await rdev.call(this, d);
		dev.addEventListener('uncapturederror', (e) => window.__gpuErrors.push(String(e.error && e.error.message).slice(0, 400)));
		return dev;
	};
	window.__pipes = [];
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
});
const page = await context.newPage();
const lines = [];
let hit = false;
page.on('console', (m) => { const t = m.text(); lines.push(t); if (t.includes(WAIT)) hit = true; });
await page.goto(`http://127.0.0.1:${port}/`);
const ad = await queryAdapter(page);
if (!ad || isSoftwareAdapter(ad) || ad.maxSampledTexturesPerShaderStage < 48) {
	console.log('FAIL adapter is not the real card: ' + JSON.stringify(ad));
	await browser.close(); server.close();
	process.exit(2);
}
await page.goto(`http://127.0.0.1:${port}/${QUERY}`);
const t0 = Date.now();
if (FRAMES_DIR) {
	const { mkdirSync } = await import('fs');
	mkdirSync(FRAMES_DIR, { recursive: true });
	for (let n = 1; n <= FRAMES; n++) {
		const want = `STEP ${n}`;
		const before = lines.length;
		await page.evaluate((v) => { window.__go = v; }, n);
		const ts = Date.now();
		while (!lines.slice(before).some((l) => l.trim() === want) && Date.now() - ts < 30000) await new Promise((r) => setTimeout(r, 10));
		// The water node reads the camera in its own process step, a frame later: let a few frames pass before looking.
		await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(() => requestAnimationFrame(() => requestAnimationFrame(r))))));
		await page.screenshot({ path: `${FRAMES_DIR}/f${String(n).padStart(4, '0')}.png`, clip: { x: 0, y: 0, width: 1280, height: 720 } });
	}
}
while (!hit && Date.now() - t0 < TIMEOUT) await new Promise((r) => setTimeout(r, 250));
await new Promise((r) => setTimeout(r, 1000));
if (PNG) await page.screenshot({ path: PNG });
const pipes = await page.evaluate(() => window.__pipes).catch(() => []);
const maxFrag = pipes.reduce((m, p) => Math.max(m, p.fragTex || 0), 0);
console.log(lines.filter((l) => /OCEAN|VERIFY|FROZEN|^UW |SUBMERGED|DIVE_DONE/.test(l)).join('\n'));
const gpuErrors = await page.evaluate(() => window.__gpuErrors).catch(() => []);
console.log(`GPU_ERRORS ${gpuErrors.length}`);
for (const e of gpuErrors.slice(0, 5)) console.log('  ' + e);
console.log(`max fragment sampled textures ${maxFrag} of ${ad.maxSampledTexturesPerShaderStage} in ${pipes.length} render pipelines`);
await browser.close(); server.close();
process.exit(hit ? 0 : 1);
