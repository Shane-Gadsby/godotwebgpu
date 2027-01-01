// Runs the three exports of export.sh in a browser and checks each one runs the renderer its preset asked for
// (variant/renderer, webgpu_notes/TASKS.md 4.130): the page's own console line and the engine's own report of its
// driver, the files the page fetched (WebGPU's shader packs only on the WebGPU path, one engine only), and a screenshot
// that is not black.
//
//   WebGPU                        -> webgpu, forward_plus
//   WebGL 2                       -> opengl3, gl_compatibility; no shader pack, no WebGPU engine
//   fallback, WebGPU available    -> webgpu, forward_plus; the WebGL engine is never downloaded
//   fallback, navigator.gpu gone  -> opengl3; the WebGPU engine and its shader packs are never downloaded
//   fallback, requestAdapter() answering null -> opengl3 ("WebGPU found no adapter")
//   fallback, the device cannot be created -> opengl3 ("creating the WebGPU device failed")
//   fallback, software adapter    -> opengl3 ("the WebGPU adapter is a software fallback")
//   fallback, ?godot_renderer=webgl|webgpu forced
//   fallback, the shell's onChooseRenderer answering 'webgl' -> opengl3
//   fallback, the GPU process crashes while running -> one reload, then opengl3; not when the shell's
//     onWebGPUDeviceLost returns false, nor when ?godot_renderer=webgpu forced WebGPU
//   software WebGL (SwiftShader, llvmpipe, --disable-gpu) -> the web_software_gl feature tag and a console line;
//     on the card -> neither. Every WebGL context asks for the preset's power preference (board task 836).
//
// Usage (headed Chrome on a display of its own: xvfb-run -a, see run.sh):
//   node run_modes.mjs --dir <export folder> --shots <screenshot folder> [--browser chrome|firefox] [--only <ids>]
// Needs the real GPU for the Chrome scenarios (webgpu/forward_plus expects a hardware adapter with 48 sampled textures).

import { execFileSync } from 'node:child_process';
import { createReadStream, existsSync, mkdirSync, statSync } from 'node:fs';
import { createServer } from 'node:http';
import { dirname, extname, join, normalize, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { launchChrome, launchFirefox, queryAdapter } from '../lib/launch.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const arg = (name, fallback) => {
	const i = args.indexOf(`--${name}`);
	return i >= 0 ? args[i + 1] : fallback;
};
const DIR = resolve(arg('dir', ''));
const SHOTS = resolve(arg('shots', join(HERE, 'shots')));
const BROWSER = arg('browser', 'chrome');
const ONLY = arg('only', '') ? arg('only', '').split(',') : null;
mkdirSync(SHOTS, { recursive: true });

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png', '.pck': 'application/octet-stream', '.bin': 'application/octet-stream' };
function serve() {
	const server = createServer((req, res) => {
		const path = normalize(decodeURIComponent(req.url.split('?')[0])).replace(/^(\.\.[/\\])+/, '');
		const file = join(DIR, path);
		if (!file.startsWith(DIR) || !existsSync(file) || !statSync(file).isFile()) {
			res.writeHead(404).end();
			return;
		}
		res.writeHead(200, { 'content-type': MIME[extname(file)] || 'application/octet-stream', 'content-length': statSync(file).size });
		createReadStream(file).pipe(res);
	});
	return new Promise((ok) => server.listen(0, '127.0.0.1', () => ok(server)));
}

// Share of pixels that are not near black, and the mean of the brightest channel, of a PNG.
function imageStats(png) {
	const out = execFileSync('python3', ['-I', '-c', [
		'import sys',
		'from PIL import Image',
		'im = Image.open(sys.argv[1]).convert("RGB")',
		'px = list(im.getdata())',
		'lit = sum(1 for p in px if max(p) > 24)',
		'print(lit / len(px), sum(max(p) for p in px) / len(px))',
	].join('\n'), png], { encoding: 'utf8' });
	const [lit, mean] = out.trim().split(' ').map(Number);
	return { lit, mean };
}

// Chrome flags that put WebGL on a CPU rasteriser (the last of two --use-angle flags wins).
const SWIFTSHADER = ['--use-angle=swiftshader', '--enable-unsafe-swiftshader'];
const NO_GPU = () => { delete Navigator.prototype.gpu; };
// Records what every WebGL 2 context of the page asked for.
const RECORD_CONTEXTS = () => {
	window.__contexts = [];
	const original = HTMLCanvasElement.prototype.getContext;
	HTMLCanvasElement.prototype.getContext = function (type, attributes) {
		if (type === 'webgl2') {
			window.__contexts.push({ onPage: this.isConnected, power: (attributes && attributes.powerPreference) || 'default' });
		}
		return original.call(this, type, attributes);
	};
};
// Adds settings to the exported page's configuration, as a custom HTML shell would.
const shellConfig = (source) => async (page) => {
	await page.route('**/index.html*', async (route) => {
		const response = await route.fetch();
		const body = (await response.text()).replace('new Engine(GODOT_CONFIG)', `new Engine(Object.assign(GODOT_CONFIG, ${source}))`);
		await route.fulfill({ response, body });
	});
};

// The default shell passes its own onWebGPUDeviceLost to startGame(), which wins over the constructor's: replace it there.
const shellLostHandler = (source) => async (page) => {
	await page.route('**/index.html*', async (route) => {
		const response = await route.fetch();
		const body = (await response.text()).replace("'onWebGPUDeviceLost': showDeviceLostOverlay", `'onWebGPUDeviceLost': ${source}`);
		await route.fulfill({ response, body });
	});
};

const SCENARIOS = [
	{ id: 'webgl_swiftshader', export: 'webgl', driver: 'opengl3', method: 'gl_compatibility', reason: /fixed to its renderer/, fetched: ['index.wasm'], notFetched: [], softwareGl: true, chromeArgs: SWIFTSHADER, webglOnGpu: false, chromeOnly: true, power: 'low-power' },
	{ id: 'fallback_llvmpipe', export: 'fallback', driver: 'opengl3', method: 'gl_compatibility', reason: /navigator\.gpu is missing/, fetched: ['index.webgl.wasm'], notFetched: ['index.wasm'], softwareGl: true, webglOnGpu: false, init: NO_GPU, chromeOnly: true, power: 'high-performance' },
	{ id: 'webgl_disable_gpu', export: 'webgl', driver: 'opengl3', method: 'gl_compatibility', reason: /fixed to its renderer/, fetched: ['index.wasm'], notFetched: [], softwareGl: true, chromeArgs: ['--disable-gpu', ...SWIFTSHADER], webglOnGpu: false, chromeOnly: true, power: 'low-power' },
	{ id: 'fallback_hook_webgl', export: 'fallback', driver: 'opengl3', method: 'gl_compatibility', reason: /onChooseRenderer/, fetched: ['index.webgl.wasm'], notFetched: ['index.wasm', 'index.shaders.pck'], softwareGl: false, chromeOnly: true, prepare: shellConfig("{ onChooseRenderer: (info) => (info.vendor && info.limits && info.features ? 'webgl' : '') }"), power: 'high-performance' },
	{ id: 'fallback_device_lost', export: 'fallback', driver: 'webgpu', method: 'forward_plus', reason: /WebGPU hardware adapter was found/, fetched: ['index.wasm'], notFetched: [], chromeOnly: true, lose: { reloads: true } },
	{ id: 'fallback_device_lost_kept', export: 'fallback', driver: 'webgpu', method: 'forward_plus', reason: /WebGPU hardware adapter was found/, fetched: ['index.wasm'], notFetched: [], chromeOnly: true, prepare: shellLostHandler('() => false'), lose: { reloads: false } },
	{ id: 'fallback_device_lost_forced', export: 'fallback', query: '?godot_renderer=webgpu', driver: 'webgpu', method: 'forward_plus', reason: /forced by/, fetched: ['index.wasm'], notFetched: [], chromeOnly: true, lose: { reloads: false } },
	{ id: 'webgpu', export: 'webgpu', driver: 'webgpu', method: 'forward_plus', reason: /fixed to its renderer/, fetched: ['index.wasm', 'index.shaders.pck'], notFetched: ['index.webgl.wasm', 'index.webgl.js'] },
	{ id: 'webgl', softwareGl: false, power: 'low-power', export: 'webgl', driver: 'opengl3', method: 'gl_compatibility', reason: /fixed to its renderer/, fetched: ['index.wasm'], notFetched: ['index.shaders.pck', 'index.shaders_extra.bin', 'index.webgl.wasm'] },
	{ id: 'fallback_webgpu', softwareGl: false, export: 'fallback', driver: 'webgpu', method: 'forward_plus', reason: /WebGPU hardware adapter was found/, fetched: ['index.wasm', 'index.shaders.pck'], notFetched: ['index.webgl.wasm', 'index.webgl.js'] },
	{ id: 'fallback_no_navigator_gpu', softwareGl: false, power: 'high-performance', export: 'fallback', driver: 'opengl3', method: 'gl_compatibility', reason: /navigator\.gpu is missing/, fetched: ['index.webgl.wasm', 'index.webgl.js'], notFetched: ['index.wasm', 'index.shaders.pck', 'index.shaders_extra.bin'], init: () => { delete Navigator.prototype.gpu; } },
	{ id: 'fallback_no_adapter', export: 'fallback', driver: 'opengl3', method: 'gl_compatibility', reason: /WebGPU found no adapter/, fetched: ['index.webgl.wasm'], notFetched: ['index.wasm', 'index.shaders.pck'], init: () => { navigator.gpu.requestAdapter = async () => null; } },
	{ id: 'fallback_device_fails', export: 'fallback', driver: 'opengl3', method: 'gl_compatibility', reason: /creating the WebGPU device failed/, fetched: ['index.webgl.wasm'], notFetched: ['index.wasm', 'index.shaders.pck'], init: () => { GPUAdapter.prototype.requestDevice = () => Promise.reject(new Error('no device for this test')); } },
	{ id: 'fallback_software_adapter', export: 'fallback', driver: 'opengl3', method: 'gl_compatibility', reason: /software fallback|no adapter|missing/, fetched: ['index.webgl.wasm'], notFetched: ['index.wasm', 'index.shaders.pck'], software: true, chromeOnly: true },
	// Behind a start button that prefetches: the files of the renderer that will run arrive BEFORE the press, and only those.
	{ id: 'start_button_webgpu', export: 'fallback_start', startButton: true, driver: 'webgpu', method: 'forward_plus', reason: /WebGPU hardware adapter was found/, fetched: ['index.wasm', 'index.shaders.pck'], notFetched: ['index.webgl.wasm', 'index.webgl.js'] },
	{ id: 'start_button_webgl', export: 'fallback_start', startButton: true, driver: 'opengl3', method: 'gl_compatibility', reason: /navigator\.gpu is missing/, fetched: ['index.webgl.wasm', 'index.webgl.js'], notFetched: ['index.wasm', 'index.shaders.pck', 'index.shaders_extra.bin'], init: () => { delete Navigator.prototype.gpu; } },
	{ id: 'fallback_forced_webgl', export: 'fallback', query: '?godot_renderer=webgl', driver: 'opengl3', method: 'gl_compatibility', reason: /forced by \?godot_renderer=webgl/, fetched: ['index.webgl.wasm'], notFetched: ['index.wasm', 'index.shaders.pck'] },
	{ id: 'fallback_forced_webgpu', export: 'fallback', query: '?godot_renderer=webgpu', driver: 'webgpu', method: 'forward_plus', reason: /forced by \?godot_renderer=webgpu/, fetched: ['index.wasm'], notFetched: ['index.webgl.wasm'] },
];

async function runScenario(server, scenario) {
	const url = `http://127.0.0.1:${server.address().port}/${scenario.export}/index.html${scenario.query || ''}`;
	let browser;
	if (BROWSER === 'firefox') {
		// Firefox: WebGPU on from the prefs; "WebGPU gone" is the same init script as Chrome's.
		browser = await launchFirefox({ headless: false });
	} else if (scenario.software) {
		browser = await launchChrome({ mode: 'software', headless: true });
	} else {
		const webglOnGpu = scenario.webglOnGpu !== false;
		// Without the GPU, a PRIME offload set by the caller would still put WebGL on the NVIDIA card, not llvmpipe.
		const env = { ...process.env };
		if (!webglOnGpu) {
			delete env.__GLX_VENDOR_LIBRARY_NAME;
			delete env.__NV_PRIME_RENDER_OFFLOAD;
		}
		browser = await launchChrome({ mode: 'real', webglOnGpu, args: scenario.chromeArgs || [], launchOptions: { env } });
	}
	const result = { id: scenario.id, ok: true, notes: [] };
	const fail = (message) => {
		result.ok = false;
		result.notes.push(`FAIL ${message}`);
	};
	try {
		const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
		if (scenario.init) {
			await page.addInitScript(scenario.init);
		}
		await page.addInitScript(RECORD_CONTEXTS);
		if (scenario.prepare) {
			await scenario.prepare(page);
		}
		const logs = [];
		const requests = [];
		page.on('console', (message) => logs.push(message.text()));
		page.on('pageerror', (error) => logs.push(`PAGEERROR ${error.message}`));
		page.on('requestfinished', (request) => requests.push(request.url().split('?')[0].split('/').pop()));
		await page.goto(url, { waitUntil: 'domcontentloaded' });
		if (scenario.startButton) {
			// Nothing runs until the press: wait for the prefetch ("Ready"), check what arrived, then press.
			await page.waitForFunction(() => document.getElementById('status-preload').textContent === 'Ready', null, { timeout: 120000 });
			result.prefetched = [...requests];
			for (const file of scenario.fetched) {
				if (!requests.includes(file)) {
					fail(`${file} was not prefetched before the start button was pressed`);
				}
			}
			for (const file of scenario.notFetched) {
				if (requests.includes(file)) {
					fail(`${file} was prefetched`);
				}
			}
			if (logs.some((line) => line.includes('RENDERER-REPORT'))) {
				fail('the engine started before the start button was pressed');
			}
			await page.click('#status-start');
		}
		const deadline = Date.now() + 150000;
		while (Date.now() < deadline && !logs.some((line) => line.includes('FRAMES-REPORT'))) {
			if (logs.some((line) => line.startsWith('PAGEERROR'))) {
				break;
			}
			await page.waitForTimeout(250);
		}
		await page.waitForTimeout(1500);

		const adapter = await queryAdapter(page).catch(() => null);
		result.adapter = adapter ? `${adapter.vendor}/${adapter.architecture}${adapter.fallback ? ' (fallback)' : ''}` : 'none';
		const report = logs.find((line) => line.includes('RENDERER-REPORT')) || '';
		const rendererLine = logs.find((line) => line.includes('[Godot] Renderer:')) || '';
		result.rendererLine = rendererLine;
		result.report = report.trim();
		if (!report.includes(`driver=${scenario.driver}`)) {
			fail(`engine report is "${report.trim()}", wanted driver=${scenario.driver}`);
		}
		if (!report.includes(`method=${scenario.method}`)) {
			fail(`engine report is "${report.trim()}", wanted method=${scenario.method}`);
		}
		if (!rendererLine.includes(scenario.driver === 'webgpu' ? 'Renderer: WebGPU' : 'Renderer: WebGL 2')) {
			fail(`console line is "${rendererLine}"`);
		}
		if (!scenario.reason.test(rendererLine)) {
			fail(`console line "${rendererLine}" does not match ${scenario.reason}`);
		}
		for (const file of scenario.fetched) {
			if (!requests.includes(file)) {
				fail(`${file} was not fetched`);
			}
		}
		for (const file of scenario.notFetched) {
			if (requests.includes(file)) {
				fail(`${file} was fetched`);
			}
		}
		result.textureFetched = requests.filter((file) => file.includes('textures_')).join(',') || 'none';
		if (!logs.some((line) => line.includes('FRAMES-REPORT'))) {
			fail('the page never reached 90 frames');
		}

		if (scenario.softwareGl !== undefined) {
			let softwareGl = scenario.softwareGl;
			if (BROWSER === 'firefox' && scenario.driver !== 'webgpu') {
				// Firefox on a hidden display may draw WebGL on llvmpipe: ask it what it draws with.
				const renderer = await page.evaluate(() => {
					const gl = document.createElement('canvas').getContext('webgl2');
					return gl ? String(gl.getParameter(gl.RENDERER)) : '';
				});
				softwareGl = /swiftshader|llvmpipe|softpipe/i.test(renderer);
				result.notes.push(`Firefox draws WebGL with "${renderer}"`);
			}
			const tag = logs.find((line) => line.includes('SOFTWARE-REPORT')) || '';
			const wanted = `software_gl=${softwareGl} scale=${softwareGl ? '0.50' : '1.00'}`;
			result.software = tag.trim();
			if (!tag.includes(wanted)) {
				fail(`feature tag report is "${tag.trim()}", wanted ${wanted}`);
			}
			const said = logs.some((line) => line.includes('WebGL 2 is drawn on the CPU'));
			if (said !== softwareGl) {
				fail(`the console ${said ? 'says' : 'does not say'} WebGL is drawn on the CPU`);
			}
		}
		if (scenario.power) {
			const contexts = await page.evaluate(() => window.__contexts);
			const game = contexts.filter((context) => context.onPage).map((context) => context.power);
			result.contexts = `${contexts.length} WebGL 2 contexts, the canvas asked for ${game.join(',') || 'none'}`;
			if (game.join(',') !== scenario.power) {
				fail(`the game's context asked for "${game.join(',')}", wanted ${scenario.power}`);
			}
		}

		const shot = join(SHOTS, `${BROWSER}_${scenario.id}.png`);
		await page.screenshot({ path: shot });
		const stats = imageStats(shot);
		result.shot = shot;
		result.stats = stats;
		// Firefox cannot composite a WebGPU canvas on Xvfb (webgpu_tests/README.md), so a WebGPU shot there only informs.
		const skipPixels = BROWSER === 'firefox' && scenario.driver === 'webgpu';
		if (!skipPixels && (stats.lit < 0.2 || stats.mean < 30)) {
			fail(`the frame is black (lit ${stats.lit.toFixed(3)}, mean ${stats.mean.toFixed(1)})`);
		}
		if (scenario.lose) {
			const before = logs.length;
			const session = await browser.newBrowserCDPSession();
			await session.send('Browser.crashGpuProcess');
			const limit = Date.now() + (scenario.lose.reloads ? 90000 : 8000);
			const reloaded = () => logs.slice(before).some((line) => line.includes('FRAMES-REPORT'));
			while (Date.now() < limit && !reloaded()) {
				await page.waitForTimeout(250);
			}
			const after = logs.slice(before);
			const lost = after.some((line) => line.includes('WebGPU device lost'));
			const next = after.find((line) => line.includes('[Godot] Renderer:')) || '';
			result.afterLoss = next || 'no reload';
			if (!lost) {
				fail('the device was not lost');
			}
			if (scenario.lose.reloads) {
				if (!next.includes('Renderer: WebGL 2') || !next.includes('WebGPU was lost')) {
					fail(`after the loss the console line is "${next}"`);
				}
				if (!after.some((line) => line.includes('RENDERER-REPORT driver=opengl3')) || !reloaded()) {
					fail('the reloaded page did not reach 90 frames on WebGL 2');
				}
				// The reload is used once: the player reloading again gets WebGPU back.
				const again = logs.length;
				await page.reload({ waitUntil: 'domcontentloaded' });
				const until = Date.now() + 90000;
				while (Date.now() < until && !logs.slice(again).some((line) => line.includes('[Godot] Renderer:'))) {
					await page.waitForTimeout(250);
				}
				const line = logs.slice(again).find((text) => text.includes('[Godot] Renderer:')) || '';
				if (!line.includes('Renderer: WebGPU')) {
					fail(`a manual reload afterwards says "${line}"`);
				}
			} else if (next) {
				fail(`the page reloaded: "${next}"`);
			}
		}
		result.logTail = logs.filter((line) => /error|warn/i.test(line) && !/RENDERER-REPORT/.test(line)).slice(0, 5);
	} catch (error) {
		fail(`threw ${error.message}`);
	} finally {
		await browser.close();
	}
	return result;
}

const server = await serve();
let failed = 0;
for (const scenario of SCENARIOS) {
	if (ONLY && !ONLY.includes(scenario.id)) {
		continue;
	}
	if (BROWSER === 'firefox' && scenario.chromeOnly) {
		continue;
	}
	const result = await runScenario(server, scenario);
	failed += result.ok ? 0 : 1;
	console.log(`${result.ok ? 'PASS' : 'FAIL'} [${BROWSER}] ${result.id}: adapter ${result.adapter}; ${result.report}`);
	console.log(`     ${result.rendererLine}`);
	console.log(`     texture pack fetched: ${result.textureFetched}; frame lit ${result.stats ? result.stats.lit.toFixed(2) : '?'} mean ${result.stats ? result.stats.mean.toFixed(0) : '?'}; ${result.shot || ''}`);
	for (const extra of [result.software, result.contexts, result.afterLoss]) {
		if (extra) {
			console.log(`     ${extra}`);
		}
	}
	for (const note of result.notes) {
		console.log(`     ${note}`);
	}
	if (!result.ok && result.logTail && result.logTail.length) {
		console.log(`     console: ${result.logTail.join(' | ')}`);
	}
}
server.close();
process.exit(failed ? 1 : 0);
