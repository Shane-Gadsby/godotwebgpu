/**
 * Loads the export of project/ in headed real-GPU Chrome, waits for main.gd to render every run and writes each run's PNG and
 * stats.json into RENDER_DIR (check.py compares them with the native Forward+ references). Usage (from run_web.sh): node
 * run_web.mjs with EXPORT_DIR and RENDER_DIR set; BROWSER=firefox is not supported (Firefox cannot composite WebGPU on Xvfb).
 */
import { createServer } from 'http';
import { existsSync, mkdirSync, readFileSync, statSync, writeFileSync } from 'fs';
import { extname, join } from 'path';
import { launchChrome } from '../lib/launch.mjs';

const dir = process.env.EXPORT_DIR;
const outDir = process.env.RENDER_DIR;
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
const page = await browser.newPage();
const errors = [];
const warnings = [];
const tileWarnings = [];
page.on('console', (msg) => {
	const text = msg.text();
	if (msg.type() === 'error' && !/Failed to load resource/.test(text)) {
		errors.push(text.split('\n')[0]);
	}
	if (msg.type() === 'warning' && /2D lighting: a canvas item/.test(text)) {
		warnings.push(text);
	}
	if (msg.type() === 'warning' && /2D lighting: a screen tile/.test(text)) {
		tileWarnings.push(text);
	}
});
page.on('pageerror', (e) => errors.push(`pageerror: ${e.message}`));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
await page.waitForFunction(() => window.__lighting2d_done === true, null, { timeout: 240000, polling: 250 });
const shots = await page.evaluate(() => ({ images: window.__lighting2d, stats: window.__lighting2d_stats }));
mkdirSync(outDir, { recursive: true });
for (const [name, b64] of Object.entries(shots.images)) {
	writeFileSync(join(outDir, `${name}.png`), Buffer.from(b64, 'base64'));
}
writeFileSync(join(outDir, 'stats.json'), JSON.stringify(shots.stats));
writeFileSync(join(outDir, 'console.json'), JSON.stringify({ errors, warnings, tileWarnings }));
await browser.close();
server.close();
console.log(`${Object.keys(shots.images).length} images; ${errors.length} console errors${errors.length ? `, first: ${errors[0]}` : ''}; ${warnings.length} dropped-light warnings`);
process.exit(errors.length ? 1 : 0);
