// run.mjs <export dir> <out dir> : loads the export twice in real-GPU headed Chrome (run under xvfb-run), once as a game
// that draws nothing in 3D and once with #3d in the address (it builds a 3D scene at run time). Writes <out>/<mode>.json
// (the files the page fetched, console errors, the shader counters) and <out>/<mode>.png. run.sh judges them.
import pw from 'playwright';
import { existsSync, mkdirSync, mkdtempSync, rmSync, statSync, writeFileSync, createReadStream } from 'node:fs';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { basename, join } from 'node:path';
import { launchChrome } from '../lib/launch.mjs';

const { chromium } = pw;
const [, , root0, outDir] = process.argv;
const root = root0.replace(/\/$/, '') + '/';
mkdirSync(outDir, { recursive: true });
if (!process.env.DISPLAY) throw new Error('run under xvfb-run');
const childEnv = { ...process.env, PULSE_SINK: process.env.PULSE_SINK || 'claude_silent' };
delete childEnv.WAYLAND_DISPLAY;
delete childEnv.CI;
const types = { html: 'text/html', js: 'text/javascript', wasm: 'application/wasm', png: 'image/png' };

async function load(mode, hash) {
	const served = [];
	const missing = [];
	const srv = createServer((q, r) => {
		const f = root + (q.url.split('?')[0].slice(1) || 'index.html');
		if (!existsSync(f)) { missing.push(q.url); r.writeHead(404); return r.end(); }
		const size = statSync(f).size;
		served.push({ file: basename(f), bytes: size });
		r.writeHead(200, { 'content-type': types[f.split('.').pop()] || 'application/octet-stream', 'content-length': size });
		createReadStream(f).pipe(r);
	}).listen(0, '127.0.0.1');
	await new Promise((r) => srv.on('listening', r));
	const prof = mkdtempSync(join(tmpdir(), 'web-shader-extras-'));
	let c = null;
	try {
		c = await launchChrome({ pw: { chromium }, mode: 'real', userDataDir: prof, args: ['--mute-audio'], launchOptions: { env: childEnv, viewport: { width: 640, height: 360 } } });
		const p = await c.newPage();
		const bench = [];
		const errs = [];
		let done = false;
		p.on('console', (m) => {
			const t = m.text();
			if (t.startsWith('BENCH ')) bench.push(JSON.parse(t.slice(6)));
			else if (t === 'MAIN done') done = true;
			else if (m.type() === 'error') errs.push(t.slice(0, 300));
		});
		p.on('pageerror', (e) => errs.push(e.message));
		await p.goto(`http://127.0.0.1:${srv.address().port}/${hash}`);
		const deadline = Date.now() + 150000;
		while (!done && Date.now() < deadline) await p.waitForTimeout(250);
		await p.waitForTimeout(1500);
		await p.screenshot({ path: join(outDir, `${mode}.png`) });
		writeFileSync(join(outDir, `${mode}.json`), JSON.stringify({ mode, done, served, bench, errs: errs.filter((e) => !(e.includes('404') && missing.every((u) => u.includes('favicon')))).slice(0, 8) }, null, 1));
	} finally {
		if (c) await c.close().catch(() => {});
		srv.close();
		rmSync(prof, { recursive: true, force: true });
	}
}

await load('none', '');
await load('scene3d', '#3d');
