/**
 * The cost of the 2D GI passes in real-GPU Chrome (board task 545, phase 10), as the body of a build queue job (bench_web_job.json): one
 * fresh page load of the exported bench project per run, the variant's name arriving in BQ_VARIANT (off, full, half, quarter, half_high,
 * half_nocons, as run_bench.sh reads it). Prints the page's BENCH line. The export is in EXPORT_DIR (default ./export). Chrome runs headed
 * on the queue's display with the web developer features (WebGPU timestamps with no 100 us rounding) and no frame rate cap, so the GPU
 * time is the viewport's measured render time of the same scene the native bench uses. Exit 2 when the adapter is a software one.
 */
import { createServer } from 'http';
import { existsSync, readFileSync, statSync } from 'fs';
import { dirname, extname, join, resolve } from 'path';
import { fileURLToPath } from 'url';

const here = dirname(fileURLToPath(import.meta.url));
const { launchChrome } = await import(process.env.LAUNCH_MJS ?? resolve(here, '../lib/launch.mjs'));
const dir = process.env.EXPORT_DIR ?? join(here, 'export');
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
await new Promise((resolveListen) => server.listen(0, '127.0.0.1', resolveListen));

let variant = process.env.BQ_VARIANT ?? process.argv[2] ?? 'half';
let quality = 'medium';
let consume = '1';
if (variant.endsWith('_nocons')) {
	consume = '0';
	variant = variant.slice(0, -'_nocons'.length);
}
if (variant.endsWith('_high')) {
	quality = 'high';
	variant = variant.slice(0, -'_high'.length);
}

const browser = await launchChrome({
	mode: 'real',
	headless: false,
	devFeatures: true,
	uncapped: true,
	from: process.env.PLAYWRIGHT_FROM,
});
const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
const errors = [];
page.on('console', (msg) => {
	if (msg.type() === 'error' && !/Failed to load resource/.test(msg.text())) {
		errors.push(msg.text().split('\n')[0]);
	}
});
page.on('pageerror', (e) => errors.push(`pageerror: ${e.message}`));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html?gi=${variant}&quality=${quality}&consume=${consume}`);
const adapter = await page.evaluate(async () => {
	const a = await navigator.gpu.requestAdapter();
	return { vendor: a.info.vendor, architecture: a.info.architecture, fallback: a.info.isFallbackAdapter ?? a.isFallbackAdapter, timestamps: a.features.has('timestamp-query') };
});
let line = null;
try {
	await page.waitForFunction(() => window.__bench, null, { timeout: 240000, polling: 250 });
	line = await page.evaluate(() => window.__bench);
} catch (e) {
	// falls through to the failure report
}
await browser.close();
server.close();
if (!line) {
	console.log(`no BENCH line; first errors: ${errors.slice(0, 3).join(' | ')}`);
	process.exit(1);
}
console.error(`adapter ${JSON.stringify(adapter)}; ${errors.length} console errors${errors.length ? `: ${errors.join(' | ')}` : ''}`);
console.log(line);
process.exit(adapter.fallback ? 2 : 0);
