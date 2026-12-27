// Offline checks of lib/launch.mjs and its lint (no browser is started):
//   node webgpu_tests/lib/test_launch.mjs
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { buildChromeLaunch, buildFirefoxLaunch, isSoftwareAdapter, resolveChromeMode } from './launch.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
let failures = 0;
function check(name, fn) {
	try {
		fn();
		console.log(`  PASS  ${name}`);
	} catch (e) {
		failures++;
		console.log(`  FAIL  ${name}: ${e.message}`);
	}
}
function withEnv(env, fn) {
	const saved = {};
	for (const k of Object.keys(env)) {
		saved[k] = process.env[k];
		if (env[k] === undefined) {
			delete process.env[k];
		} else {
			process.env[k] = env[k];
		}
	}
	try {
		return fn();
	} finally {
		for (const k of Object.keys(saved)) {
			if (saved[k] === undefined) {
				delete process.env[k];
			} else {
				process.env[k] = saved[k];
			}
		}
	}
}

check('auto: local run is the real adapter', () => {
	withEnv({ CI: undefined, WEBGPU_REAL_GPU: undefined }, () => assert.equal(resolveChromeMode('auto'), 'real'));
});
check('auto: CI is software, unless WEBGPU_REAL_GPU asks for the card', () => {
	withEnv({ CI: '1', WEBGPU_REAL_GPU: undefined }, () => assert.equal(resolveChromeMode('auto'), 'software'));
	withEnv({ CI: '1', WEBGPU_REAL_GPU: '1' }, () => assert.equal(resolveChromeMode('auto'), 'real'));
});
check('every launch sets headless explicitly, whatever the mode', () => {
	for (const mode of ['real', 'software', 'plain']) {
		const { options } = buildChromeLaunch({ mode });
		assert.equal(typeof options.headless, 'boolean', mode);
	}
	assert.equal(typeof buildFirefoxLaunch().options.headless, 'boolean');
	assert.equal(typeof buildFirefoxLaunch({ headless: true }).options.headless, 'boolean');
});
check('real: headed system Chrome, Vulkan flags, swiftshader default removed (Linux)', () => {
	if (process.platform !== 'linux') {
		return;
	}
	const { options } = buildChromeLaunch({ mode: 'real' });
	assert.equal(options.headless, false);
	for (const f of ['--enable-unsafe-webgpu', '--enable-features=Vulkan', '--use-vulkan', '--ignore-gpu-blocklist', '--disable-renderer-backgrounding']) {
		assert.ok(options.args.includes(f), f);
	}
	assert.ok(options.ignoreDefaultArgs.includes('--enable-unsafe-swiftshader'));
	assert.ok(!options.args.includes('--disable-gpu'));
	assert.ok(!options.args.includes('--no-sandbox'));
});
check('real: a headless request is refused', () => {
	assert.throws(() => buildChromeLaunch({ mode: 'real', headless: true }), /cannot be headless/);
});
check('software: headless by default, bundled Chromium, swiftshader', () => {
	const { options } = buildChromeLaunch({ mode: 'software' });
	assert.equal(options.headless, true);
	assert.ok(options.args.includes('--use-angle=swiftshader'));
	// Or Chrome 161 loses the device on a lavapipe system (task 606).
	assert.ok(options.args.includes('--use-vulkan=swiftshader'));
	assert.equal(options.executablePath, undefined);
	assert.equal(buildChromeLaunch({ mode: 'software', headless: false }).options.headless, false);
});
check('options: uncapped, devFeatures, webglOnGpu, noSandbox, extra args', () => {
	if (process.platform !== 'linux') {
		return;
	}
	const { options } = buildChromeLaunch({ mode: 'real', uncapped: true, devFeatures: true, webglOnGpu: true, noSandbox: true, args: ['--gpu-no-context-lost'] });
	for (const f of ['--disable-frame-rate-limit', '--disable-gpu-vsync', '--enable-webgpu-developer-features', '--use-angle=vulkan', '--no-sandbox', '--gpu-no-context-lost']) {
		assert.ok(options.args.includes(f), f);
	}
});
check('userDataDir: true makes a persistent profile', () => {
	const built = buildChromeLaunch({ mode: 'software', userDataDir: true });
	assert.ok(built.userDataDir && built.userDataDir.includes('chrome-profile-'));
	rmSync(built.userDataDir, { recursive: true, force: true });
	assert.equal(buildChromeLaunch({ mode: 'software' }).userDataDir, null);
});
check('plain: no WebGPU flags, no anti-throttling', () => {
	const { options } = buildChromeLaunch({ mode: 'plain', args: ['--autoplay-policy=no-user-gesture-required'] });
	assert.deepEqual(options.args, ['--autoplay-policy=no-user-gesture-required']);
});
check('firefox: WebGPU prefs on, extra prefs and uncapped merge, webgpu:false leaves them out', () => {
	const on = buildFirefoxLaunch({ uncapped: true, prefs: { 'a.b': 1 } }).options;
	assert.equal(on.headless, false);
	assert.equal(on.firefoxUserPrefs['dom.webgpu.enabled'], true);
	assert.equal(on.firefoxUserPrefs['layout.frame_rate'], 0);
	assert.equal(on.firefoxUserPrefs['a.b'], 1);
	assert.equal(buildFirefoxLaunch({ webgpu: false }).options.firefoxUserPrefs['dom.webgpu.enabled'], undefined);
});
check('software adapters are recognised', () => {
	assert.ok(isSoftwareAdapter({ fallback: true, vendor: '', architecture: '', description: '', device: '' }));
	assert.ok(isSoftwareAdapter({ fallback: false, vendor: 'google', architecture: 'swiftshader', description: '', device: '' }));
	assert.ok(isSoftwareAdapter({ fallback: false, vendor: 'mesa', architecture: '', description: 'llvmpipe', device: '' }));
	assert.ok(!isSoftwareAdapter({ fallback: false, vendor: 'nvidia', architecture: 'lovelace', description: '', device: '' }));
	assert.ok(!isSoftwareAdapter(null));
});

// The lint: a flagless launch is rejected, the helper and comments are not.
const lint = join(HERE, 'check_launches.py');
const tmp = mkdtempSync(join(tmpdir(), 'launchlint-'));
function lintSource(name, source) {
	const file = join(tmp, name);
	writeFileSync(file, source);
	return spawnSync('python3', [lint, file], { encoding: 'utf8' });
}
check('lint: a direct Playwright launch is rejected', () => {
	const r = lintSource('a.mjs', "const b = await pw.chromium.launch({ args: [] });\n");
	assert.equal(r.status, 1, r.stdout);
	assert.match(r.stdout, /Playwright \.launch/);
});
check('lint: launchPersistentContext and a hard-coded Chrome path are rejected', () => {
	assert.equal(lintSource('b.mjs', "const c = await chromium.launchPersistentContext(dir, {});\n").status, 1);
	assert.equal(lintSource('c.mjs', "const p = '/usr/bin/google-chrome-stable';\n").status, 1);
});
check('lint: the helper call and comments pass', () => {
	assert.equal(lintSource('d.mjs', "import { launchChrome } from '../lib/launch.mjs';\n// chromium.launch({}) is what this replaced\nconst b = await launchChrome({ mode: 'auto' });\n").status, 0);
});
rmSync(tmp, { recursive: true, force: true });

console.log(failures ? `\n${failures} FAILED` : '\nall passed');
process.exit(failures ? 1 : 0);
