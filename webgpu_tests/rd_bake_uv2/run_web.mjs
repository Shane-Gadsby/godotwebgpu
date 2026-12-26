// Runs the web export of the project (run.sh --web) in system Chrome on the real GPU: the same checks as natively,
// through bake_render_uv2_async(). Exit 0 when they pass, 1 when one fails, 3 when the adapter is refused.
//
//   node run_web.mjs <export folder>
//
// Fails on any console error but the two the project provokes (the bad-size bake), on a WebGPU validation message, and
// unless the synchronous bake_render_uv2() warned exactly once (debug) or not at all (release).
import { execFileSync } from 'child_process';
import { createRequire } from 'module';
import fs from 'fs';
import http from 'http';
import path from 'path';
import { fileURLToPath } from 'url';
import { launchBrowser } from '../lib/launch.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const DIR = path.resolve(process.argv[2]);

// Playwright from scene_smoketest's node_modules, or the main checkout's when this is a worktree without one.
function loadPlaywright() {
	const common = execFileSync('git', ['-C', here, 'rev-parse', '--path-format=absolute', '--git-common-dir'], { encoding: 'utf8' }).trim();
	for (const dir of [path.join(here, '..', 'scene_smoketest'), path.join(path.dirname(common), 'webgpu_tests', 'scene_smoketest')]) {
		if (fs.existsSync(path.join(dir, 'node_modules', 'playwright'))) {
			return createRequire(path.join(dir, 'package.json'))('playwright');
		}
	}
	throw new Error('playwright not found (npm install in webgpu_tests/scene_smoketest)');
}
const { chromium, firefox } = loadPlaywright();

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png' };
const server = http.createServer((q, r) => {
	const p = decodeURIComponent(q.url.split('?')[0]);
	const f = path.join(DIR, p === '/' ? 'index.html' : p);
	if (p === '/__probe.html' || !fs.existsSync(f)) {
		r.writeHead(p === '/__probe.html' ? 200 : 404, { 'Content-Type': 'text/html' });
		r.end('<html><body></body></html>');
		return;
	}
	r.writeHead(200, { 'Content-Type': MIME[path.extname(f)] || 'application/octet-stream' });
	r.end(fs.readFileSync(f));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const url = `http://127.0.0.1:${server.address().port}/`;

const browser = await launchBrowser('chrome', { chromium, firefox, mode: 'real' });
let code = 1;
try {
	const probe = await browser.newPage();
	await probe.goto(url + '__probe.html');
	const adapter = await probe.evaluate(async () => {
		const a = navigator.gpu ? await navigator.gpu.requestAdapter() : null;
		return a ? { vendor: a.info.vendor, fallback: a.info.isFallbackAdapter, maxSampled: a.limits.maxSampledTexturesPerShaderStage } : null;
	});
	await probe.close();
	console.log(`adapter: ${JSON.stringify(adapter)}`);
	if (!adapter || adapter.fallback || adapter.maxSampled < 48) {
		console.log('ADAPTER REFUSED: Forward+ needs a real adapter');
		code = 3;
	} else {
		const page = await browser.newPage();
		const lines = [];
		const warnings = [];
		const errors = [];
		const badSize = [];
		let debug = null;
		const finished = new Promise((resolve) => {
			page.on('console', (m) => {
				const t = m.text();
				lines.push(t);
				debug = /debug=(true|false)/.exec(t)?.[1] ?? debug;
				if (t.includes('cannot return its images from the call')) {
					warnings.push(t);
				}
				if (t.includes('Image width must be greater than 0')) {
					badSize.push(t);
				} else if (/used in submit|while pending map|GPUValidationError|\[Invalid |validation error/i.test(t)
						|| (m.type() === 'error' && !/^\s*at:? |GDScript backtrace|\[\d+\] /.test(t))) {
					errors.push(t.split('\n')[0].slice(0, 300));
				}
				if (t.startsWith('done ')) {
					resolve(t);
				}
			});
		});
		page.on('pageerror', (e) => errors.push(`[pageerror] ${e.message}`));
		await page.goto(url);
		const done = await Promise.race([finished, new Promise((r) => setTimeout(() => r(null), 120000))]);
		for (const l of lines.filter((x) => /^FAIL|^done|bake_render_uv2/.test(x)).slice(0, 40)) {
			console.log(l.split('\n')[0]);
		}
		for (const e of [...new Set(errors)].slice(0, 20)) {
			console.log(`console error: ${e}`);
		}
		const want = debug === 'true' ? 1 : 0;
		console.log(`console errors: ${errors.length}, sync bake warnings: ${warnings.length} (want ${want}), bad-size errors: ${badSize.length}`);
		code = done === 'done forward_plus, 0 failures' && errors.length === 0 && warnings.length === want ? 0 : 1;
		if (!done) {
			console.log('TIMEOUT: the project never finished');
		}
	}
} finally {
	await browser.close();
	server.close();
}
process.exit(code);
