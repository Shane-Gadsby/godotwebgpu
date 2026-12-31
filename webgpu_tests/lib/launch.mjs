// The one place a test script gets its browser from (board task 133).
//
// Every Playwright launch in this tree goes through launchChrome() / launchFirefox() / launchBrowser(), so the
// flags that make a WebGPU run mean what it says live here and nowhere else. A launch that forgets them silently
// tests the wrong adapter: Playwright launches headless by default, and a headless Chrome gets only the swiftshader
// fallback adapter (16 sampled textures, so Forward Mobile instead of Forward+, and a device lost at the first
// canvas present, TASKS.md §3 trap 43). The lint hook webgpu_tests/lib/check_launches.py rejects a launch made any
// other way.
//
// Chrome modes:
//   'real'      system Chrome, headed (give it an Xvfb: xvfb-run -a), the Vulkan flags, Playwright's
//               --enable-unsafe-swiftshader default removed. The adapter is the card. Headless is refused here:
//               it cannot work (headless=true throws).
//   'software'  Playwright's bundled Chromium on the swiftshader rasteriser, headless by default. CI's mode: no
//               GPU needed, but a Forward Mobile renderer and several effects that render not at all.
//   'auto'      WEBGPU_REAL_GPU=1 -> real; else CI=1 -> software; else real. What most scripts want.
//   'plain'     no WebGPU flags at all, for pages that only need a browser (the offline Web Audio tests).
// Every launch sets `headless` explicitly; `headless: undefined` is a mistake the helper refuses to make for you.
//
// launchChrome(opts) -> Browser, or a BrowserContext when `userDataDir` is given (Playwright's persistent context,
// which both close() and newPage() the same way). See buildChromeLaunch() for the options.

import { execFileSync } from 'node:child_process';
import { existsSync, mkdtempSync, readdirSync } from 'node:fs';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { FIREFOX_WEBGPU_PREFS } from '../scene_smoketest/firefox_prefs.mjs';

export { FIREFOX_WEBGPU_PREFS };

const HERE = dirname(fileURLToPath(import.meta.url));
const TESTS_DIR = resolve(HERE, '..');

// The flags that put Chrome's WebGPU on the real Vulkan adapter (pb proc browser-gpu).
export const REAL_GPU_ARGS = ['--enable-unsafe-webgpu', '--enable-features=Vulkan', '--use-vulkan', '--ignore-gpu-blocklist'];
// macOS and Windows: the installed Chrome on its native backend (Metal, D3D12); the Vulkan flags are Linux-only.
export const NATIVE_GPU_ARGS = ['--enable-unsafe-webgpu', '--ignore-gpu-blocklist'];
// CI's software adapter. --use-vulkan=swiftshader puts the compositor on the same Vulkan as WebGPU and ANGLE: without
// it Chrome 161 loses the device at once where the system Vulkan is lavapipe ("A valid external Instance reference no
// longer exists", board task 606).
export const SOFTWARE_GPU_ARGS = ['--enable-unsafe-webgpu', '--enable-features=Vulkan,UseSkiaRenderer', '--use-vulkan=swiftshader', '--use-angle=swiftshader', '--enable-gpu'];
// A headed Chrome on a hidden display throttles timers and rendering of what it thinks is a background window.
export const ANTI_THROTTLING_ARGS = ['--disable-background-timer-throttling', '--disable-renderer-backgrounding', '--disable-backgrounding-occluded-windows'];
// Without the limit a page that is faster than the card queues about 30 frames, then Chrome blocks it until they are drawn: the
// median frame interval, p99 and the gaps are that queue, not the game (board task 1217). Report frames per second and GPU ms.
export const UNCAPPED_ARGS = ['--disable-frame-rate-limit', '--disable-gpu-vsync'];

const SWIFTSHADER_DEFAULT = '--enable-unsafe-swiftshader';

/** True in a CI run (GitHub Actions or local_ci.sh's CI=1). */
export function isCI() {
	return !!process.env.CI;
}

/** True when WEBGPU_REAL_GPU=1 asks for the real adapter. */
export function wantsRealGpu() {
	return !!process.env.WEBGPU_REAL_GPU;
}

/** The system Chrome the real-GPU runs use. CHROME_BIN overrides it. */
export function chromeExecutable() {
	if (process.env.CHROME_BIN) {
		return process.env.CHROME_BIN;
	}
	if (process.platform === 'darwin') {
		return '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
	}
	if (process.platform === 'win32') {
		return 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe';
	}
	return '/usr/bin/google-chrome-stable';
}

/** The mode 'auto' resolves to right now. */
export function resolveChromeMode(mode = 'auto') {
	if (mode !== 'auto') {
		return mode;
	}
	if (wantsRealGpu()) {
		return 'real';
	}
	return isCI() ? 'software' : 'real';
}

/**
 * Pure: the Playwright call a launchChrome(opts) makes, without making it (so a test can read it).
 *
 * @param {object} opts
 * @param {'auto'|'real'|'software'|'plain'} [opts.mode='auto']
 * @param {boolean} [opts.headless]       real: false (true throws); software: true; plain: true.
 * @param {string[]} [opts.args]          extra Chrome flags, appended after the mode's.
 * @param {string[]} [opts.ignoreDefaultArgs] extra Playwright default args to drop (real already drops swiftshader).
 * @param {boolean} [opts.uncapped]       drop the frame rate limit and vsync (a benchmark).
 * @param {boolean} [opts.devFeatures]    --enable-webgpu-developer-features (timestamp queries without quantisation).
 * @param {boolean} [opts.webglOnGpu]     --use-angle=vulkan: WebGL2 on the card too (not llvmpipe). Real mode only.
 * @param {boolean} [opts.noSandbox]      --no-sandbox, for a user namespace Chrome cannot nest its sandbox in.
 * @param {boolean} [opts.throttling=false] true leaves out the anti-throttling flags.
 * @param {string} [opts.executablePath]  overrides the system Chrome (real/plain) or the bundled one (software).
 * @param {string|boolean} [opts.userDataDir] a profile directory, or true for a throwaway one: launches a
 *                                        persistent context instead of a plain browser.
 * @param {object} [opts.launchOptions]   anything else for chromium.launch() / launchPersistentContext(), e.g. viewport.
 */
export function buildChromeLaunch(opts = {}) {
	const mode = resolveChromeMode(opts.mode ?? 'auto');
	if (!['real', 'software', 'plain'].includes(mode)) {
		throw new Error(`launchChrome: unknown mode '${mode}' (real, software, plain or auto)`);
	}
	const launchOptions = { ...(opts.launchOptions || {}) };
	const args = [];
	const ignoreDefaultArgs = [...(opts.ignoreDefaultArgs || [])];
	let headless;

	if (mode === 'real') {
		if (opts.headless === true) {
			throw new Error("launchChrome: mode 'real' cannot be headless (a headless Chrome gets only the swiftshader fallback adapter and loses its device at the first canvas present; TASKS.md §3 trap 43). Run it headed under xvfb-run, or use mode 'software'.");
		}
		headless = false;
		args.push(...(process.platform === 'linux' ? REAL_GPU_ARGS : NATIVE_GPU_ARGS));
		if (opts.webglOnGpu) {
			args.push('--use-angle=vulkan');
		}
		if (process.platform === 'linux') {
			ignoreDefaultArgs.push(SWIFTSHADER_DEFAULT);
		}
		const exe = opts.executablePath || chromeExecutable();
		if (opts.executablePath || existsSync(exe)) {
			launchOptions.executablePath = exe;
		} else {
			launchOptions.channel = 'chrome'; // not at the usual path: let Playwright find the installed Chrome
		}
	} else if (mode === 'software') {
		headless = opts.headless ?? true;
		args.push(...SOFTWARE_GPU_ARGS);
		if (opts.executablePath) {
			launchOptions.executablePath = opts.executablePath;
		}
	} else {
		headless = opts.headless ?? true;
		if (opts.executablePath) {
			launchOptions.executablePath = opts.executablePath;
		}
	}
	if (opts.devFeatures) {
		args.push('--enable-webgpu-developer-features');
	}
	if (opts.uncapped) {
		args.push(...UNCAPPED_ARGS);
	}
	if (!opts.throttling && mode !== 'plain') {
		args.push(...ANTI_THROTTLING_ARGS);
	}
	if (opts.noSandbox) {
		args.push('--no-sandbox');
	}
	args.push(...(opts.args || []));

	const options = { ...launchOptions, headless, args };
	if (ignoreDefaultArgs.length) {
		options.ignoreDefaultArgs = [...new Set([...ignoreDefaultArgs, ...(launchOptions.ignoreDefaultArgs || [])])];
	}
	let userDataDir = opts.userDataDir;
	if (userDataDir === true) {
		userDataDir = mkdtempSync(join(tmpdir(), 'chrome-profile-'));
	}
	return { browser: 'chromium', mode, userDataDir: userDataDir || null, options };
}

/**
 * Pure: the Playwright call a launchFirefox(opts) makes. Firefox takes none of Chrome's flags: WebGPU is switched on
 * with prefs (scene_smoketest/firefox_prefs.mjs), and headless Firefox has no adapter, so the default is headed.
 *
 * @param {object} opts
 * @param {boolean} [opts.headless=false]  scripts that mean "headless in CI" pass `headless: isCI()`.
 * @param {object} [opts.prefs]            extra prefs, applied over the WebGPU set.
 * @param {boolean} [opts.webgpu=true]     false leaves the WebGPU prefs out (an audio-only page).
 * @param {boolean} [opts.uncapped]        layout.frame_rate=0 (Firefox's "as fast as possible").
 * @param {string|boolean} [opts.userDataDir] persistent context, as for Chrome.
 * @param {object} [opts.launchOptions]
 */
export function buildFirefoxLaunch(opts = {}) {
	const prefs = {};
	if (opts.webgpu !== false) {
		Object.assign(prefs, FIREFOX_WEBGPU_PREFS);
		if (process.platform !== 'linux') {
			delete prefs['dom.webgpu.wgpu-backend']; // pinned to Vulkan for Linux; macOS and Windows pick their own
		}
	}
	if (opts.uncapped) {
		prefs['layout.frame_rate'] = 0;
	}
	Object.assign(prefs, opts.prefs || {});
	const options = { ...(opts.launchOptions || {}), headless: opts.headless ?? false, firefoxUserPrefs: prefs };
	if (opts.args) {
		options.args = opts.args;
	}
	let userDataDir = opts.userDataDir;
	if (userDataDir === true) {
		userDataDir = mkdtempSync(join(tmpdir(), 'firefox-profile-'));
	}
	return { browser: 'firefox', userDataDir: userDataDir || null, options };
}

let cachedPlaywright = null;

/**
 * Playwright, found the way the test scripts already do: from the caller's own node_modules when it has one,
 * else from any test folder that installed it (scene_smoketest first). Pass `pw` to the launch functions to
 * use a copy you already imported.
 */
export async function loadPlaywright(fromDir) {
	if (cachedPlaywright) {
		return cachedPlaywright;
	}
	const starts = [fromDir, process.cwd(), join(TESTS_DIR, 'scene_smoketest')].filter(Boolean);
	for (const dir of starts) {
		try {
			cachedPlaywright = createRequire(join(resolve(dir), 'x.js'))('playwright');
			return cachedPlaywright;
		} catch {
			// try the next place
		}
	}
	try {
		cachedPlaywright = (await import('playwright')).default;
		return cachedPlaywright;
	} catch {
		// fall through to the folders that installed it
	}
	// A worktree has no node_modules of its own: look in this checkout's folders, then the main checkout's.
	const roots = [TESTS_DIR];
	try {
		const common = execFileSync('git', ['-C', HERE, 'rev-parse', '--path-format=absolute', '--git-common-dir'], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim();
		roots.push(join(dirname(common), 'webgpu_tests'));
	} catch {
		// not a git checkout: only the local folders can work
	}
	for (const root of roots) {
		let names = [];
		try {
			names = readdirSync(root);
		} catch {
			continue;
		}
		for (const name of ['scene_smoketest', ...names]) {
			if (!existsSync(join(root, name, 'node_modules', 'playwright'))) {
				continue;
			}
			cachedPlaywright = createRequire(join(root, name, 'x.js'))('playwright');
			return cachedPlaywright;
		}
	}
	throw new Error('playwright is not installed: run `npm install` in webgpu_tests/scene_smoketest (or any folder with a package.json that lists it)');
}

async function run(built, pw, opts) {
	const lib = pw || (await loadPlaywright(opts.from));
	const type = lib[built.browser];
	if (typeof built.options.headless !== 'boolean') {
		throw new Error('launch: headless must be set explicitly (internal error in launch.mjs)');
	}
	if (built.userDataDir) {
		return type.launchPersistentContext(built.userDataDir, built.options);
	}
	return type.launch(built.options);
}

/** Launch Chrome. See buildChromeLaunch() for the options; `pw` is an already imported playwright module. */
export async function launchChrome(opts = {}) {
	return run(buildChromeLaunch(opts), opts.pw, opts);
}

/** Launch Firefox. See buildFirefoxLaunch() for the options. */
export async function launchFirefox(opts = {}) {
	return run(buildFirefoxLaunch(opts), opts.pw, opts);
}

/** launchChrome or launchFirefox by name: 'chrome' / 'chromium' (anything else but 'firefox') or 'firefox'. */
export async function launchBrowser(name, opts = {}) {
	return name === 'firefox' ? launchFirefox(opts) : launchChrome(opts);
}

/**
 * What the page's WebGPU adapter is. Run it on a page from http://127.0.0.1 or localhost: about:blank and file:
 * pages have no navigator.gpu. Null when there is no adapter at all.
 */
export async function queryAdapter(page) {
	return page.evaluate(async () => {
		const gpu = typeof navigator !== 'undefined' ? navigator.gpu : undefined;
		const a = gpu ? await gpu.requestAdapter() : null;
		if (!a) {
			return null;
		}
		const info = a.info || {};
		return {
			vendor: info.vendor || '',
			architecture: info.architecture || '',
			description: info.description || '',
			device: info.device || '',
			fallback: !!info.isFallbackAdapter,
			maxSampledTexturesPerShaderStage: a.limits ? a.limits.maxSampledTexturesPerShaderStage : 0,
		};
	});
}

/** True for a software adapter: the fallback flag, or swiftshader / llvmpipe / lavapipe by name. */
export function isSoftwareAdapter(info) {
	if (!info) {
		return false;
	}
	return info.fallback || /swiftshader|llvmpipe|lavapipe|software/i.test(`${info.vendor} ${info.architecture} ${info.description} ${info.device}`);
}

/**
 * The real-adapter assertion: throws unless the page sees a hardware WebGPU adapter. A software adapter answers
 * for swiftshader, not for the GPU's compiler or the Forward+ renderer (§3 trap 43), so a script that means to
 * test on the card must stop here instead of reporting a result about something else. A script that deliberately
 * allows one says so: `{ allowSoftware: true }`.
 *
 * @param {import('playwright').Page} page   on a 127.0.0.1 / localhost page
 * @param {object} [opts]
 * @param {boolean} [opts.allowSoftware=false]
 * @param {number} [opts.minSampledTextures=0]  48 is what Forward+ needs; fewer and the engine runs Forward Mobile.
 * @param {string} [opts.label]
 * @returns the adapter info (queryAdapter's shape)
 */
export async function assertRealAdapter(page, opts = {}) {
	const info = await queryAdapter(page);
	const label = opts.label ? `${opts.label}: ` : '';
	if (!info) {
		throw new Error(`${label}no WebGPU adapter (navigator.gpu missing or requestAdapter() null); is the page on http://127.0.0.1 and the browser headed?`);
	}
	if (!opts.allowSoftware && isSoftwareAdapter(info)) {
		throw new Error(`${label}software WebGPU adapter ${JSON.stringify(info)}; this run needs the real GPU (headed Chrome under xvfb-run, mode 'real')`);
	}
	if (opts.minSampledTextures && info.maxSampledTexturesPerShaderStage < opts.minSampledTextures) {
		throw new Error(`${label}adapter reports ${info.maxSampledTexturesPerShaderStage} sampled textures per stage, ${opts.minSampledTextures} needed (the engine would fall back to Forward Mobile): ${JSON.stringify(info)}`);
	}
	return info;
}
