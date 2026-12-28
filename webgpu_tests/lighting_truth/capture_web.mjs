// The web half of the lighting truth tier: serves an export of project/, runs it in real-GPU Chrome and saves the linear
// float pictures the page downloads (<variant>_<camera>.f32), as the native run writes them.
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node capture_web.mjs --dir <export dir> --out <dir> [--variants sdfgi,voxelgi] [--cams b_in] [--walk]
//
// Hold the GPU lock for the run (run.sh does).
import { createServer } from 'http';
import { readFileSync, existsSync, statSync, mkdirSync } from 'fs';
import { join, extname, resolve } from 'path';
import { launchBrowser, assertRealAdapter } from '../lib/launch.mjs';

const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
const DIR = resolve(arg('dir'));
const OUT = resolve(arg('out'));
const VARIANTS = arg('variants', 'sdfgi,sdfgi_occ,sdfgi_y75,sdfgi_occ_r16,voxelgi');
const CAMS = arg('cams', 'a_patch,a_away,b_in');
const WALK = process.argv.includes('--walk') ? '&walk=1' : '';
mkdirSync(OUT, { recursive: true });

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
const server = createServer((q, r) => {
	const f = join(DIR, decodeURIComponent(q.url.split('?')[0]) === '/' ? 'blank' : decodeURIComponent(q.url.split('?')[0]));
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
const context = await browser.newContext({ viewport: { width: 1280, height: 720 }, deviceScaleFactor: 1, acceptDownloads: true });
const page = await context.newPage();
const problems = [];
const saves = [];
page.on('console', (m) => {
	const t = m.text();
	console.log(t.slice(0, 300));
	if (m.type() === 'error' || /SHADER ERROR|validation/i.test(t)) problems.push(t.slice(0, 300));
});
page.on('pageerror', (e) => { problems.push(String(e)); console.log('[pageerror]', String(e).slice(0, 300)); });
page.on('download', (d) => saves.push(d.saveAs(join(OUT, d.suggestedFilename()))));
let crashed;
const crash = new Promise((resolve, reject) => { crashed = reject; });
crash.catch(() => {});
page.on('crash', () => crashed(new Error('the page crashed (out of memory?)')));

await page.goto(base, { waitUntil: 'load' });
console.log('adapter', JSON.stringify(await assertRealAdapter(page, { minSampledTextures: 48, label: 'lighting_truth' })));
await page.goto(`${base}index.html?variants=${VARIANTS}&cams=${CAMS}${WALK}`, { waitUntil: 'load' });
await Promise.race([page.waitForFunction(() => window.lightingTruthDone === true, null, { timeout: 420000, polling: 500 }), crash]);
await page.waitForTimeout(2000);
await Promise.all(saves);
await browser.close();
server.close();
if (problems.length) {
	console.log(`FAIL: ${problems.length} problem(s): ${problems.join(' | ').slice(0, 600)}`);
	process.exit(1);
}
