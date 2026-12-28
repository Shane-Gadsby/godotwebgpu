// The web half of gtao_bent_normals: serves an export of project/ and runs it in real-GPU Chrome.
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node run_web.mjs <export dir>
//
// Hold the GPU lock for the run (run.sh does).
import { createServer } from 'http';
import { readFileSync, existsSync, statSync } from 'fs';
import { join, extname, resolve } from 'path';
import { launchBrowser, assertRealAdapter } from '../lib/launch.mjs';

const DIR = resolve(process.argv[2]);
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
const server = createServer((q, r) => {
	const f = join(DIR, decodeURIComponent(q.url.split('?')[0]));
	if (!existsSync(f) || !statSync(f).isFile()) {
		r.writeHead(200, { 'Content-Type': 'text/html' });
		r.end('<!doctype html>');
		return;
	}
	r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	r.end(readFileSync(f));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const base = `http://127.0.0.1:${server.address().port}/`;

const browser = await launchBrowser('chrome', { mode: 'real', headless: false });
const page = await (await browser.newContext({ viewport: { width: 640, height: 360 }, deviceScaleFactor: 1 })).newPage();
const problems = [];
let done = '';
page.on('console', (m) => {
	const t = m.text();
	console.log(t.slice(0, 400));
	if (t.startsWith('GTAO_TEST_DONE')) done = t;
	if (m.type() === 'error' || /SHADER ERROR|validation/i.test(t)) problems.push(t.slice(0, 300));
});
page.on('pageerror', (e) => problems.push(String(e)));
await page.goto(`${base}blank`, { waitUntil: 'load' });
console.log('adapter', JSON.stringify(await assertRealAdapter(page, { minSampledTextures: 48, label: 'gtao_bent_normals' })));
await page.goto(`${base}index.html`, { waitUntil: 'load' });
try {
	await page.waitForFunction(() => window.gtaoTestDone === true, null, { timeout: 400000, polling: 500 });
} catch (e) {
	problems.push(String(e).slice(0, 300));
}
await browser.close();
server.close();
console.log(problems.length ? `WEB_PROBLEMS ${problems.length}: ${problems.slice(0, 5).join(' | ')}` : 'WEB_PROBLEMS 0');
process.exit(problems.length || done !== 'GTAO_TEST_DONE 0' ? 1 : 0);
