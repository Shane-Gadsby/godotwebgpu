/**
 * Loads the export of project/ in headed real-GPU Chrome (webgpu_tests/lib/launch.mjs: system Chrome, the Vulkan flags, headless set
 * explicitly), waits for the probe's GIPROBE_DONE and writes result.json and canvas.png into OUT_DIR. Usage (from run_web.sh): node
 * run_web.mjs with EXPORT_DIR, OUT_DIR and QUERY ("rounds=5&reps=8") set. Exit 0 with a result, 2 when the adapter is the
 * fallback one (the numbers would be swiftshader's), 1 otherwise.
 */
import { createServer } from 'http';
import { existsSync, mkdirSync, readFileSync, statSync, writeFileSync } from 'fs';
import { extname, join } from 'path';
import { launchChrome } from '../lib/launch.mjs';

const dir = process.env.EXPORT_DIR;
const outDir = process.env.OUT_DIR;
const query = process.env.QUERY ?? '';
const timeoutMs = Number(process.env.TIMEOUT_MS ?? 600000);
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png', '.pck': 'application/octet-stream' };
const server = createServer((req, res) => {
	const path = join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
	if (!existsSync(path) || !statSync(path).isFile()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, { 'Content-Type': MIME[extname(path)] ?? 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	res.end(readFileSync(path));
});
await new Promise((resolve) => server.listen(Number(process.env.PORT ?? 0), '127.0.0.1', resolve));
if (process.env.SERVE_ONLY) {
	console.log(`serving ${dir} on http://127.0.0.1:${server.address().port}/index.html`);
	await new Promise(() => {});
}

const browser = await launchChrome({ mode: 'real', headless: false, devFeatures: !process.env.QUANTISED, uncapped: !!process.env.UNCAPPED });
const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
let result = null;
let done = false;
const errors = [];
page.on('console', (msg) => {
	const text = msg.text();
	if (text.startsWith('GIPROBE_RESULT ')) {
		result = text.slice('GIPROBE_RESULT '.length);
	} else if (text.startsWith('GIPROBE_DONE')) {
		done = true;
	} else if (text.startsWith('GIPROBE_')) {
		console.log(text);
	} else if (process.env.DEBUG_CONSOLE) {
		console.log(`[${msg.type()}] ${text.split('\n')[0]}`);
	} else if (msg.type() === 'error' && !/Failed to load resource/.test(text)) {
		errors.push(text.split('\n')[0]);
	}
});
page.on('pageerror', (e) => errors.push(`pageerror: ${e.message}`));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html${query ? `?${query}` : ''}`);
const adapterInfo = await page.evaluate(async () => {
	const a = await navigator.gpu.requestAdapter();
	const i = a.info;
	return { vendor: i.vendor, architecture: i.architecture, device: i.device, description: i.description, isFallbackAdapter: i.isFallbackAdapter ?? a.isFallbackAdapter, features: [...a.features].filter((f) => /timestamp|subgroup|float16|texture/.test(f)) };
});
console.log(`adapter: ${JSON.stringify(adapterInfo)}`);
const t0 = Date.now();
while (!done && Date.now() - t0 < timeoutMs) {
	await new Promise((r) => setTimeout(r, 500));
}
if (!done || !result) {
	console.log(`no result after ${(Date.now() - t0) / 1000} s; first errors: ${errors.slice(0, 3).join(' | ')}`);
	await browser.close();
	server.close();
	process.exit(1);
}
mkdirSync(outDir, { recursive: true });
const parsed = JSON.parse(result);
parsed.info.chrome = browser.version();
parsed.info.adapter = adapterInfo;
writeFileSync(join(outDir, 'result.json'), JSON.stringify(parsed, null, '\t'));
await page.screenshot({ path: join(outDir, 'canvas.png') });
await browser.close();
server.close();
if (parsed.info.adapter?.isFallbackAdapter || !/nvidia|amd|intel|apple|arm|qualcomm/i.test(`${parsed.info.adapter?.vendor} ${parsed.info.adapter?.architecture}`)) {
	console.log(`not the real GPU: ${JSON.stringify(parsed.info.adapter)}`);
	process.exit(2);
}
console.log(`${Object.keys(parsed.timing).length - 1} configurations, ${errors.length} console errors${errors.length ? `, first: ${errors[0]}` : ''}`);
process.exit(0);
