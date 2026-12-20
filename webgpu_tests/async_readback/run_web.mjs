// Runs an async readback export (export.sh) in a real browser and prints the project's W66RESULT.
//
//   node run_web.mjs [--dir exports/web] [--browser chrome|firefox] [--timeout 90000]
//
// System Chrome, headed, Vulkan flags; Firefox with FIREFOX_WEBGPU_PREFS (CLAUDE.md, work board README). The adapter
// is asserted before the export loads: Chrome must give nvidia/lovelace, not the fallback adapter, with 48 sampled
// textures per stage; Firefox must give an adapter at all. Exit 0 when every check passed, 1 when one failed,
// 3 when the adapter was refused, 4 on a timeout.
//
// Also counts the debug-only warning a synchronous get_image() prints when it returns null on the web (task 71): a
// debug export (the project prints debug=true) must print it exactly once for each of the two textures the project
// reads synchronously (w96 is 96x7, w333 is 333x7), and a release export never. Likewise RenderingDevice's own
// synchronous texture_get_data() / buffer_get_data() (task 77): once for each of textures 41x5 and 17x3 and buffers of
// 100 and 52 bytes in a debug export, never in release. And RenderingServer's mesh_surface_get_arrays() warning (task
// 81, an ArrayMesh's first Mesh.surface_get_arrays()): once in a debug export, never in release.
//
// And fails on any WebGPU validation message (work task 76: "[Buffer] used in submit while pending map" was printed
// once per readback under load and went unnoticed) or any console error the project does not provoke on purpose.
import { execFileSync } from 'child_process';
import { createRequire } from 'module';
import fs from 'fs';
import http from 'http';
import path from 'path';
import { fileURLToPath } from 'url';
import { launchBrowser } from '../lib/launch.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
const DIR = path.resolve(here, arg('dir', 'exports/web'));
const BROWSER = arg('browser', 'chrome');
const TIMEOUT = +arg('timeout', 240000);

// Playwright from scene_smoketest's node_modules, or the main checkout's when this is a worktree without one.
function loadPlaywright() {
	const candidates = [path.join(here, '..', 'scene_smoketest')];
	try {
		const common = execFileSync('git', ['-C', here, 'rev-parse', '--path-format=absolute', '--git-common-dir'], { encoding: 'utf8' }).trim();
		candidates.push(path.join(path.dirname(common), 'webgpu_tests', 'scene_smoketest'));
	} catch {
		// Not a git checkout: only the local copy can work.
	}
	for (const dir of candidates) {
		if (fs.existsSync(path.join(dir, 'node_modules', 'playwright'))) {
			return createRequire(path.join(dir, 'package.json'))('playwright');
		}
	}
	throw new Error(`playwright not found in ${candidates.join(' or ')}/node_modules`);
}
const { chromium, firefox } = loadPlaywright();

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png', '.bin': 'application/octet-stream' };
const server = http.createServer((q, r) => {
	const p = decodeURIComponent(q.url.split('?')[0]);
	if (p === '/__probe.html') {
		r.writeHead(200, { 'Content-Type': 'text/html' });
		r.end('<html><body>adapter probe</body></html>');
		return;
	}
	const f = path.join(DIR, p === '/' ? 'index.html' : p);
	if (!fs.existsSync(f) || !fs.statSync(f).isFile()) {
		r.writeHead(404);
		r.end();
		return;
	}
	r.writeHead(200, { 'Content-Type': MIME[path.extname(f)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	r.end(fs.readFileSync(f));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const url = `http://127.0.0.1:${server.address().port}/`;

const browser = await launchBrowser(BROWSER, { pw: { chromium, firefox }, mode: 'real', headless: false });

let code = 0;
try {
	// Adapter first, on a blank page of the same origin (navigator.gpu needs a secure context).
	const probe = await browser.newPage();
	await probe.goto(url + '__probe.html');
	const adapter = await probe.evaluate(async () => {
		const a = navigator.gpu ? await navigator.gpu.requestAdapter() : null;
		return a ? { vendor: a.info.vendor, architecture: a.info.architecture, fallback: a.info.isFallbackAdapter, maxSampled: a.limits.maxSampledTexturesPerShaderStage } : null;
	});
	await probe.close();
	console.log(`adapter (${BROWSER}): ${JSON.stringify(adapter)}`);
	const problem = !adapter ? 'no WebGPU adapter' : adapter.fallback ? 'the fallback adapter' : BROWSER === 'firefox' ? null
		: `${adapter.vendor}/${adapter.architecture}` !== 'nvidia/lovelace' ? `${adapter.vendor}/${adapter.architecture}, not nvidia/lovelace`
		: adapter.maxSampled < 48 ? `${adapter.maxSampled} sampled textures per stage, not 48` : null;
	if (problem) {
		console.log(`ADAPTER REFUSED: ${problem}`);
		code = 3;
	} else {
		const page = await browser.newPage();
		const lines = [];
		let result = null;
		let debug = null;
		const syncWarnings = [];
		const rdWarnings = [];
		const meshWarnings = [];
		const validation = [];
		const unexpectedErrors = [];
		// Errors main.gd provokes on purpose (_test_sync_invalid, the freed-texture checks) and the lines of their
		// backtraces; anything else on console.error fails the run.
		const EXPECTED_ERROR = /texture_2d_get|TEXTURE_USAGE_CAN_COPY_FROM_BIT|Texture requires|Parameter "tex" is null|Buffer is either invalid|^\s*at:? |GDScript backtrace|\[\d+\] /;
		const finished = new Promise((resolve) => {
			page.on('console', (m) => {
				const t = m.text();
				const debugMatch = /^W66 .* debug=(true|false)/.exec(t);
				if (debugMatch) {
					debug = debugMatch[1] === 'true';
				}
				if (/used in submit|while pending map|GPUValidationError|\[Invalid |\[Buffer\]|validation error/i.test(t)) {
					validation.push(`[${m.type()}] ${t.split('\n')[0].slice(0, 300)}`);
				} else if (m.type() === 'error' && !EXPECTED_ERROR.test(t.split('\n')[0])) {
					unexpectedErrors.push(t.split('\n')[0].slice(0, 300));
				}
				if (t.includes('returned null for')) {
					syncWarnings.push({ type: m.type(), text: t.split('\n')[0] });
				}
				if (/RenderingDevice\.(texture|buffer)_get_data\(\) returned/.test(t)) {
					rdWarnings.push({ type: m.type(), text: t.split('\n')[0] });
				}
				if (/mesh_surface_get_arrays\(\) returned an empty array/.test(t)) {
					meshWarnings.push({ type: m.type(), text: t.split('\n')[0] });
				}
				if (/^W66|ERROR|error/.test(t)) {
					lines.push(`[${m.type()}] ${t.split('\n')[0]}`);
				}
				if (t.startsWith('W66RESULT ')) {
					result = JSON.parse(t.slice('W66RESULT '.length));
				}
				if (t.startsWith('W66DONE')) {
					resolve(true);
				}
			});
		});
		page.on('pageerror', (e) => lines.push(`[pageerror] ${e.message}`));
		await page.goto(url);
		const ok = await Promise.race([finished, new Promise((r) => setTimeout(() => r(false), TIMEOUT))]);
		for (const l of lines.filter((x) => !x.includes('W66RESULT')).slice(0, 60)) {
			console.log(l);
		}
		if (!ok || !result) {
			console.log('TIMEOUT: no W66DONE');
			code = 4;
		} else {
			console.log(`W66RESULT ${JSON.stringify(result)}`);
			const failed = Object.entries(result.results).filter(([, v]) => !v.ok);
			for (const [k, v] of failed) {
				console.log(`FAIL ${k}: ${v.error}`);
			}
			console.log(`${result.passed}/${result.total} passed (${BROWSER})`);
			code = failed.length ? 1 : 0;
			// The warning check: once per texture, as console.warn, in debug; never in release.
			for (const w of syncWarnings) {
				console.log(`sync readback warning [${w.type}]: ${w.text}`);
			}
			const want = debug ? ['render target 333x7', 'render target 96x7'] : [];
			const got = syncWarnings.map((w) => (/returned null for (render target \d+x\d+)/.exec(w.text) || [])[1] || w.text).sort();
			const warnOk = debug !== null && JSON.stringify(got) === JSON.stringify(want) && syncWarnings.every((w) => w.type === 'warning');
			console.log(`WebGPU validation messages: ${validation.length} -> ${validation.length ? 'FAIL' : 'ok'}`);
			for (const v of validation.slice(0, 5)) {
				console.log(`  ${v}`);
			}
			console.log(`unexpected console errors: ${unexpectedErrors.length} -> ${unexpectedErrors.length ? 'FAIL' : 'ok'}`);
			for (const v of unexpectedErrors.slice(0, 10)) {
				console.log(`  ${v}`);
			}
			if (validation.length || unexpectedErrors.length) {
				code = 1;
			}
			console.log(`sync readback warnings: ${syncWarnings.length} (${debug === null ? 'build kind unknown' : debug ? 'debug, expected one for each of 96x7 and 333x7' : 'release, expected none'}) -> ${warnOk ? 'ok' : 'FAIL'}`);
			if (!warnOk) {
				code = 1;
			}
			for (const w of rdWarnings) {
				console.log(`RD sync readback warning [${w.type}]: ${w.text}`);
			}
			// The compressed, mipmapped and 3D textures (task 502) are read synchronously too; which of them exist depends on the adapter.
			const mipSizes = ['256x256', '200x120', '128x16', '96x96', '64x64', '64x32', '70x9', '20x10'].map((size) => `texture ${size}`);
			const rdWant = debug ? ['buffer of 100 bytes', 'buffer of 52 bytes', 'texture 17x3', 'texture 41x5'] : [];
			const rdGot = rdWarnings.map((w) => (/returned [a-z ]+ for (texture \d+x\d+|buffer of \d+ bytes)/.exec(w.text) || [])[1] || w.text).filter((t) => !mipSizes.includes(t)).sort();
			const rdOk = debug !== null && JSON.stringify(rdGot) === JSON.stringify(rdWant) && rdWarnings.every((w) => w.type === 'warning');
			console.log(`RD sync readback warnings: ${rdWarnings.length} (${debug === null ? 'build kind unknown' : debug ? 'debug, expected one for each of 41x5, 17x3, 100 and 52 bytes' : 'release, expected none'}) -> ${rdOk ? 'ok' : 'FAIL'}`);
			if (!rdOk) {
				code = 1;
			}
			for (const w of meshWarnings) {
				console.log(`mesh arrays warning [${w.type}]: ${w.text}`);
			}
			const meshOk = debug !== null && meshWarnings.length === (debug ? 1 : 0) && meshWarnings.every((w) => w.type === 'warning');
			console.log(`mesh arrays warnings: ${meshWarnings.length} (${debug === null ? 'build kind unknown' : debug ? 'debug, expected one' : 'release, expected none'}) -> ${meshOk ? 'ok' : 'FAIL'}`);
			if (!meshOk) {
				code = 1;
			}
		}
	}
} finally {
	await browser.close();
	server.close();
}
process.exit(code);
