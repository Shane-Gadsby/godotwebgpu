/**
 * Loads the export of project/ in headed real-GPU Chrome (webgpu_tests/lib/launch.mjs: system Chrome, the Vulkan flags, headless set
 * explicitly), waits for main.gd to run every case and writes result.json into OUT_DIR. Usage (from run_web.sh): node run_web.mjs
 * with EXPORT_DIR and OUT_DIR set. Exit 0 with a result, 2 when the adapter is a software one (the numbers would be swiftshader's,
 * and the renderer a Mobile one), 1 otherwise.
 */
import { createServer } from 'http';
import { existsSync, mkdirSync, readFileSync, statSync, writeFileSync } from 'fs';
import { extname, join } from 'path';
import { launchChrome } from '../lib/launch.mjs';

const dir = process.env.EXPORT_DIR;
const outDir = process.env.OUT_DIR;
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png', '.pck': 'application/octet-stream' };
const server = createServer((req, res) => {
	const path = join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
	if (!existsSync(path) || !statSync(path).isFile()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, { 'Content-Type': MIME[extname(path)] ?? 'application/octet-stream' });
	res.end(readFileSync(path));
});
await new Promise((resolve) => {
	server.listen(0, '127.0.0.1', resolve);
});

const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: !!process.env.WEBGL });
const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
const errors = [];
page.on('console', (msg) => {
	const text = msg.text();
	if (msg.type() === 'error' && !/Failed to load resource/.test(text)) {
		errors.push(text.split('\n')[0]);
	}
});
page.on('pageerror', (e) => errors.push(`pageerror: ${e.message}`));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
const webgl = !!process.env.WEBGL;
const adapter = await page.evaluate(async (useWebgl) => {
	if (useWebgl) {
		const gl = document.createElement('canvas').getContext('webgl2');
		const info = gl.getExtension('WEBGL_debug_renderer_info');
		const renderer = gl.getParameter(info ? info.UNMASKED_RENDERER_WEBGL : gl.RENDERER);
		return { renderer, isFallbackAdapter: /swiftshader|llvmpipe|software/i.test(renderer) };
	}
	const a = await navigator.gpu.requestAdapter();
	const i = a.info;
	return { vendor: i.vendor, architecture: i.architecture, isFallbackAdapter: i.isFallbackAdapter ?? a.isFallbackAdapter };
}, webgl);
let timedOut = false;
try {
	await page.waitForFunction(() => window.__gi_done === true, null, { timeout: 300000, polling: 250 });
} catch (e) {
	timedOut = true;
}
if (timedOut) {
	console.log(`no result; first errors: ${errors.slice(0, 3).join(' | ')}`);
	await browser.close();
	server.close();
	process.exit(1);
}
const result = await page.evaluate(() => window.__gi_result);
mkdirSync(outDir, { recursive: true });
writeFileSync(join(outDir, 'result.json'), result);
writeFileSync(join(outDir, 'console.json'), JSON.stringify({ errors, adapter }));
await browser.close();
server.close();
console.log(`adapter ${JSON.stringify(adapter)}; ${errors.length} console errors${errors.length ? `, first: ${errors[0]}` : ''}`);
process.exit(adapter.isFallbackAdapter ? 2 : 0);
