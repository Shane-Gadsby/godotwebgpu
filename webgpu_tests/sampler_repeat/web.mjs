// Opens the web export of web/ in headed Chrome (real GPU: run under xvfb-run, with the gpu lock) and waits for the
// test's own RESULT/CHECK lines on the page console. Exit 0 when every CHECK passed and all cases ran, 1 otherwise.
//   node web.mjs <export dir>
import { launchChrome } from '../lib/launch.mjs';
import { createServer } from 'http';
import { readFileSync, existsSync, statSync } from 'fs';
import { join, extname } from 'path';
const dir = process.argv[2];
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream' };
const server = createServer((q, r) => { const p = decodeURIComponent(q.url.split('?')[0]); const f = join(dir, p === '/' ? 'index.html' : p); if (!existsSync(f) || !statSync(f).isFile()) { r.writeHead(404); r.end(); return; } r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream' }); r.end(readFileSync(f)); });
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const browser = await launchChrome({ mode: 'real', headless: false });
const page = await browser.newPage({ viewport: { width: 960, height: 540 } });
let checks = 0, failed = 0, done = false;
import { writeFileSync, mkdirSync } from 'fs';
page.on('console', (m) => {
	const t = m.text();
	if (t.startsWith('IMG ') && process.env.IMG_DIR) { const [, n, b] = t.split(' '); mkdirSync(process.env.IMG_DIR, { recursive: true }); writeFileSync(join(process.env.IMG_DIR, n + '.png'), Buffer.from(b, 'base64')); return; }
	if (/^(RESULT|CHECK)/.test(t)) {
		console.log(t);
		if (t.startsWith('CHECK')) { checks++; if (t.startsWith('CHECK FAIL')) failed++; }
		if (t.includes('cases=')) done = true;
	} else if (m.type() === 'error') console.log('console error:', t.slice(0, 300));
});
await page.goto(`http://127.0.0.1:${server.address().port}/index.html${process.env.IMG_DIR ? '?images' : ''}`);
for (let i = 0; i < 240 && !done; i++) await page.waitForTimeout(500);
if (process.env.SHOT) await page.screenshot({ path: process.env.SHOT });
await browser.close(); server.close();
console.log(`web: ${checks} checks, ${failed} failed, finished=${done}`);
process.exit(done && checks === 4 && failed === 0 ? 0 : 1);
