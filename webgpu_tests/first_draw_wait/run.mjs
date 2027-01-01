// run.mjs <export dir> <out dir>: loads the export once in real-GPU headed Chrome (run under xvfb-run) and writes <out>/page.json (the scene
// render pipelines the page made in the background and at once, console errors) and <out>/page.png. run.sh judges them.
import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, rmSync, writeFileSync, createReadStream } from 'node:fs';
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
const [, , root0, outDir] = process.argv;
const root = root0.replace(/\/$/, '') + '/';
mkdirSync(outDir, { recursive: true });
if (!process.env.DISPLAY) throw new Error('run under xvfb-run');
const childEnv = { ...process.env, PULSE_SINK: process.env.PULSE_SINK || 'claude_silent' };
delete childEnv.WAYLAND_DISPLAY;
delete childEnv.CI;
const types = { html: 'text/html', js: 'text/javascript', wasm: 'application/wasm', png: 'image/png' };

const srv = createServer((q, r) => {
	const f = root + (q.url.split('?')[0].slice(1) || 'index.html');
	if (!existsSync(f)) { r.writeHead(404); return r.end(); }
	r.writeHead(200, { 'content-type': types[f.split('.').pop()] || 'application/octet-stream' });
	createReadStream(f).pipe(r);
}).listen(0, '127.0.0.1');
await new Promise((r) => srv.on('listening', r));
const prof = mkdtempSync(join(tmpdir(), 'first-draw-wait-'));
let c = null;
try {
	c = await launchChrome({ pw: { chromium }, mode: 'real', userDataDir: prof, args: ['--mute-audio'], launchOptions: { env: childEnv, viewport: { width: 640, height: 360 } } });
	const p = await c.newPage();
	await p.addInitScript(() => {
		window.__made = { background: 0, atOnce: 0 };
		const count = (name, kind) => {
			const original = GPUDevice.prototype[name];
			GPUDevice.prototype[name] = function (d) {
				if (/SceneForwardClustered/.test(d.label || '')) window.__made[kind]++;
				return original.call(this, d);
			};
		};
		count('createRenderPipelineAsync', 'background');
		count('createRenderPipeline', 'atOnce');
	});
	const errs = [];
	let done = false;
	p.on('console', (m) => {
		if (m.text() === 'MAIN done') done = true;
		else if (m.type() === 'error' && !m.text().includes('404')) errs.push(m.text().slice(0, 300));
	});
	p.on('pageerror', (e) => errs.push(e.message));
	await p.goto(`http://127.0.0.1:${srv.address().port}/`);
	const deadline = Date.now() + 60000;
	while (!done && Date.now() < deadline) await p.waitForTimeout(100);
	await p.waitForTimeout(500);
	await p.screenshot({ path: join(outDir, 'page.png') });
	writeFileSync(join(outDir, 'page.json'), JSON.stringify({ done, errs: errs.slice(0, 8), made: await p.evaluate(() => window.__made) }));
} finally {
	if (c) await c.close().catch(() => {});
	srv.close();
	rmSync(prof, { recursive: true, force: true });
}
