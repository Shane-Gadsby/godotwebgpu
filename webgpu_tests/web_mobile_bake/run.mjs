// run.mjs <export dir> <out file> : loads the export in real-GPU headed Chrome (run under xvfb-run) and writes the
// renderer line, the shader counters and the console errors. run.sh judges them.
import { execFileSync } from 'node:child_process';
import { createReadStream, existsSync, mkdtempSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { launchChrome } from '../lib/launch.mjs';

// Playwright from the forward_plus tier's install (in this tree, or else in the main one, as a worktree has none).
function loadPlaywright() {
	const here = dirname(fileURLToPath(import.meta.url));
	const candidates = [join(here, '..', 'forward_plus')];
	try {
		const common = execFileSync('git', ['-C', here, 'rev-parse', '--path-format=absolute', '--git-common-dir'], { encoding: 'utf8' }).trim();
		candidates.push(join(dirname(common), 'webgpu_tests', 'forward_plus'));
	} catch {
		// Not a git checkout.
	}
	for (const dir of candidates) {
		if (existsSync(join(dir, 'node_modules', 'playwright'))) {
			return createRequire(join(dir, 'package.json'))('playwright');
		}
	}
	throw new Error(`playwright not found: run npm install in ${candidates[0]}`);
}
const { chromium } = loadPlaywright();
const [, , root0, out] = process.argv;
const root = root0.replace(/\/$/, '') + '/';
if (!process.env.DISPLAY) throw new Error('run under xvfb-run');
const childEnv = { ...process.env, PULSE_SINK: process.env.PULSE_SINK || 'claude_silent' };
delete childEnv.WAYLAND_DISPLAY;
delete childEnv.CI;
const types = { html: 'text/html', js: 'text/javascript', wasm: 'application/wasm', png: 'image/png' };

const srv = createServer((q, r) => {
	const f = root + (q.url.split('?')[0].slice(1) || 'index.html');
	if (!existsSync(f)) { r.writeHead(404); return r.end(); }
	r.writeHead(200, { 'content-type': types[f.split('.').pop()] || 'application/octet-stream', 'content-length': statSync(f).size });
	createReadStream(f).pipe(r);
}).listen(0, '127.0.0.1');
await new Promise((r) => srv.on('listening', r));
const prof = mkdtempSync(join(tmpdir(), 'web-mobile-bake-'));
let c = null;
const res = { done: '', stats: null, errs: [] };
try {
	c = await launchChrome({ pw: { chromium }, mode: 'real', userDataDir: prof, args: ['--mute-audio'], launchOptions: { env: childEnv, viewport: { width: 640, height: 360 } } });
	const p = await c.newPage();
	p.on('console', (m) => {
		const t = m.text();
		if (t.startsWith('MAIN done ')) res.done = t.slice(10);
		else if (m.type() === 'error' && !t.includes('404')) res.errs.push(t.slice(0, 300));
	});
	p.on('pageerror', (e) => res.errs.push(e.message));
	await p.goto(`http://127.0.0.1:${srv.address().port}/`);
	const deadline = Date.now() + 120000;
	while (!res.done && Date.now() < deadline) await p.waitForTimeout(250);
	await p.waitForTimeout(1000);
	res.stats = await p.evaluate(() => window.godotWebGPUShaderStats || null);
} finally {
	if (c) await c.close().catch(() => {});
	srv.close();
	rmSync(prof, { recursive: true, force: true });
	writeFileSync(out, JSON.stringify(res, null, 1));
}
