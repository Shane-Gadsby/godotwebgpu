// Opens an export in headed Chrome (real GPU, run under xvfb-run), logs the page's console and screenshots it after 15 s.
//   node shot.mjs <export dir> <query, e.g. mode=multimesh> <out.png>
import { launchChrome } from '../lib/launch.mjs';
import { createServer } from 'http';
import { readFileSync, existsSync, statSync } from 'fs';
import { join, extname } from 'path';
const dir = process.argv[2];
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream' };
const server = createServer((q, r) => { const p = decodeURIComponent(q.url.split('?')[0]); const f = join(dir, p === '/' ? 'index.html' : p); if (!existsSync(f) || !statSync(f).isFile()) { r.writeHead(404); r.end(); return; } r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream' }); r.end(readFileSync(f)); });
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const browser = await launchChrome({ mode: 'real', headless: false });
const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
page.on('console', (m) => console.log(m.type(), m.text().slice(0, 300)));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html?${process.argv[3] || ''}`);
await page.waitForTimeout(15000);
await page.screenshot({ path: process.argv[4] || 'probe.png' });
await browser.close(); server.close();
