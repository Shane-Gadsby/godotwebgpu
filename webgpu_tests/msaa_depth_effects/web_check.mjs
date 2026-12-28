// Run the export in real-GPU Chrome until it prints MSAA_DEPTH_DONE and print its M lines and the device's GPU errors.
// and write the pictures it prints (IMG <name> <base64 PNG>) into <picture dir>.
//   node web_check.mjs <export dir> <picture dir>
import { createServer } from 'http';
import { readFileSync, existsSync, statSync, writeFileSync } from 'fs';
import { join, extname, resolve } from 'path';
import { launchBrowser, queryAdapter, isSoftwareAdapter } from '../lib/launch.mjs';

const DIR = resolve(process.argv[2]);
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png' };
const server = createServer((q, r) => {
	const p = decodeURIComponent(q.url.split('?')[0]);
	const f = join(DIR, p === '/' ? 'index.html' : p);
	if (!f.startsWith(DIR) || !existsSync(f) || !statSync(f).isFile()) {
		r.writeHead(404);
		r.end();
		return;
	}
	r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	// Verbose, so that the driver says when it gives a depth binding a blank texture.
	r.end(f.endsWith('index.html') ? readFileSync(f, 'utf8').replace('"args":[]', '"args":["--verbose"]') : readFileSync(f));
});
await new Promise((ok) => server.listen(0, '127.0.0.1', ok));
const url = `http://127.0.0.1:${server.address().port}/`;
const browser = await launchBrowser('chrome', { mode: 'real', headless: false });
const context = await browser.newContext({ viewport: { width: 1280, height: 720 } });
await context.addInitScript(() => {
	window.__gpuErrors = [];
	const request = GPUAdapter.prototype.requestDevice;
	GPUAdapter.prototype.requestDevice = async function (d) {
		const device = await request.call(this, d);
		device.addEventListener('uncapturederror', (e) => window.__gpuErrors.push(String(e.error && e.error.message).slice(0, 400)));
		return device;
	};
});
const page = await context.newPage();
const lines = [];
page.on('console', (m) => lines.push(m.text()));
await page.goto(url);
const adapter = await queryAdapter(page);
let code = 2;
if (!adapter || isSoftwareAdapter(adapter) || adapter.maxSampledTexturesPerShaderStage < 48) {
	console.log('FAIL adapter is not the real card: ' + JSON.stringify(adapter));
} else {
	const start = Date.now();
	while (!lines.some((l) => l.includes('MSAA_DEPTH_DONE')) && Date.now() - start < 240000) {
		await new Promise((r) => setTimeout(r, 250));
	}
	code = lines.some((l) => l.includes('MSAA_DEPTH_DONE')) ? 0 : 1;
	for (const line of lines.filter((l) => l.startsWith('IMG '))) {
		const [, name, data] = line.split(' ');
		writeFileSync(join(process.argv[3], `web_${name}.png`), Buffer.from(data, 'base64'));
	}
	console.log(lines.filter((l) => /^M |^VIEWPORT|MSAA_DEPTH_DONE|ERROR|declares a depth texture/.test(l)).join('\n'));
	const errors = await page.evaluate(() => window.__gpuErrors);
	console.log(`GPU_ERRORS ${errors.length}`);
	for (const e of errors.slice(0, 5)) {
		console.log('  ' + e);
	}
}
await browser.close();
server.close();
process.exit(code);
