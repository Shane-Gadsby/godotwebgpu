/**
 * Loads the export of project/ in headed real-GPU Chrome, waits for main.gd to run every case and writes each case's screenshot into
 * RENDER_DIR together with the fixture's own "[SHAPES]" check lines (log.txt) and its failure count. run_web.sh compares the images
 * with a native run's. Usage (from run_web.sh): node run_web.mjs with EXPORT_DIR and RENDER_DIR set. Firefox cannot composite
 * WebGPU on Xvfb, so Chrome only.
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

const browser = await launchChrome({ mode: 'real', headless: false });
const page = await browser.newPage({ viewport: { width: 800, height: 600 } });
const errors = [];
const lines = [];
page.on('console', (msg) => {
	const text = msg.text();
	if (process.env.VERBOSE) console.log(msg.type(), text.slice(0, 400));
	if (text.startsWith('[SHAPES]')) {
		lines.push(text);
	} else if (msg.type() === 'error' && !/Failed to load resource/.test(text)) {
		errors.push(text.split('\n')[0]);
	}
});
page.on('pageerror', (e) => errors.push(`pageerror: ${e.message}${process.env.VERBOSE ? e.stack : ''}`));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
try {
	await page.waitForFunction(() => window.__shapes_done === true, null, { timeout: 150000, polling: 250 });
} catch (e) {
	mkdirSync(outDir, { recursive: true });
	writeFileSync(join(outDir, 'log.txt'), `${lines.join('\n')}\n`);
	console.log(`the fixture did not finish: ${lines.length} check lines, ${errors.length} console errors; last: ${lines.at(-1) ?? '-'}; first error: ${errors[0] ?? '-'}`);
	await browser.close();
	server.close();
	process.exit(1);
}
const shots = await page.evaluate(() => ({ images: window.__shapes, failures: window.__shapes_failures }));
mkdirSync(outDir, { recursive: true });
for (const [name, b64] of Object.entries(shots.images)) {
	writeFileSync(join(outDir, `${name}.png`), Buffer.from(b64, 'base64'));
}
writeFileSync(join(outDir, 'log.txt'), `${lines.join('\n')}\n`);
writeFileSync(join(outDir, 'console.json'), JSON.stringify({ errors, failures: shots.failures }));
await browser.close();
server.close();
console.log(`${Object.keys(shots.images).length} images; ${shots.failures} failed checks; ${errors.length} console errors${errors.length ? `, first: ${errors[0]}` : ''}`);
process.exit(errors.length || shots.failures ? 1 : 0);
