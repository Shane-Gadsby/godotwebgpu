/**
 * Opens a Chrome page with GodotSampleDriver (platform/web/js/libs/library_godot_audio.js) loaded straight from the
 * tree, the driver tests, and the HRTF table and reference run, for run_tests.mjs and hrtf_clips.mjs.
 */

import { existsSync, readFileSync } from 'fs';
import { dirname, join } from 'path';
import { fileURLToPath } from 'url';
import { chromeExecutable, launchChrome, launchFirefox } from '../lib/launch.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '..', '..');

/**
 * @param {string=} chromePath System Chrome, found by default (ignored for Firefox).
 * @param {string=} browserName 'chrome' (the default) or 'firefox': Playwright's own build, headless (offline audio needs no display).
 */
export async function openPage(chromePath, browserName = 'chrome') {
	chromePath ??= [chromeExecutable()].find((p) => existsSync(p));
	// Offline audio needs no GPU and no display: plain headless builds, no WebGPU flags (lib/launch.mjs 'plain').
	const browser = browserName === 'firefox'
		? await launchFirefox({ headless: true, webgpu: false, prefs: { 'media.autoplay.default': 0, 'media.autoplay.blocking_policy': 0 } })
		: await launchChrome({ mode: 'plain', headless: true, executablePath: chromePath, args: ['--autoplay-policy=no-user-gesture-required'] });
	const page = await browser.newPage();
	page.on('pageerror', (e) => console.error('page error:', e.message));
	// AudioWorklet only exists in a secure context, which about:blank is not: serve an empty page from localhost.
	await page.route('http://localhost/**', (route) => route.fulfill({ contentType: 'text/html', body: '<!DOCTYPE html><title>web_audio</title>' }));
	await page.goto('http://localhost/');

	// The library file is an Emscripten JS library: stub the few globals it uses at load time.
	await page.addScriptTag({
		content: `
			var LibraryManager = { library: {} };
			function mergeInto(library, object) { Object.assign(library, object); }
			function autoAddDeps() {}
		`,
	});
	await page.addScriptTag({ content: readFileSync(join(root, 'platform/web/js/libs/library_godot_audio.js'), 'utf8') });
	await page.addScriptTag({ content: readFileSync(join(here, 'sample_driver_tests.js'), 'utf8') });

	// HRTF: the table the engine builds in at 48 kHz, decoded from the generated header, and the native voice's run.
	const decodeTable = () => {
		const text = readFileSync(join(root, 'thirdparty/sadie_ii/sadie_d1_hrtf.h'), 'utf8');
		const numbers = (name) => {
			const m = text.match(new RegExp(`${name}\\[[^\\]]*\\] = \\{([^}]*)\\};`));
			if (!m) {
				throw new Error(`${name} not found in sadie_d1_hrtf.h`);
			}
			return m[1].split(',').map((v) => v.trim()).filter((v) => v).map((v) => Number(v.replace(/f$/, '')));
		};
		const constant = (name) => Number(text.match(new RegExp(`constexpr (?:int|float) ${name} = ([0-9.]+)`))[1]);
		const taps = constant('TAPS');
		const ringAzimuths = numbers('RING_AZIMUTHS');
		const delays = numbers('DELAYS');
		const scales = numbers('SCALES').map(Math.fround);
		const raw = numbers('FILTERS');
		const filters = new Float32Array(raw.length);
		for (let i = 0; i < raw.length; i++) {
			filters[i] = Math.fround(raw[i] * scales[Math.floor(i / taps)]);
		}
		return {
			rate: constant('RATE'),
			taps,
			ringStep: constant('RING_STEP_DEG'),
			ringAzimuths: Array.from(ringAzimuths),
			filters: Array.from(filters),
			delays: delays.map((d) => Math.fround(d / 64)),
		};
	};
	const table = decodeTable();
	await page.evaluate((t) => {
		window.HRTF_TABLE = {
			rate: t.rate,
			taps: t.taps,
			ringStep: t.ringStep,
			ringAzimuths: Int32Array.from(t.ringAzimuths),
			filters: Float32Array.from(t.filters),
			delays: Float32Array.from(t.delays),
		};
	}, table);
	await page.evaluate((b64) => {
		const bin = atob(b64);
		const bytes = new Uint8Array(bin.length);
		for (let i = 0; i < bin.length; i++) {
			bytes[i] = bin.charCodeAt(i);
		}
		window.HRTF_BYTES = bytes;
	}, readFileSync(join(here, 'hrtf_reference.bin')).toString('base64'));
	await page.addScriptTag({ content: readFileSync(join(here, 'hrtf_tests.js'), 'utf8') + '\nvar HRTF_REF = parseHrtfReference(HRTF_BYTES);\n' });

	// Occlusion: the native filter's run (occlusion_reference.bin).
	await page.evaluate((b64) => {
		const bin = atob(b64);
		const bytes = new Uint8Array(bin.length);
		for (let i = 0; i < bin.length; i++) {
			bytes[i] = bin.charCodeAt(i);
		}
		window.OCC_BYTES = bytes;
	}, readFileSync(join(here, 'occlusion_reference.bin')).toString('base64'));
	await page.addScriptTag({ content: readFileSync(join(here, 'occlusion_tests.js'), 'utf8') + '\nvar OCC_REF = parseOcclusionReference(OCC_BYTES);\n' });
	// Early reflections: the native delay line's run (reflections_reference.bin).
	await page.evaluate((b64) => {
		const bin = atob(b64);
		const bytes = new Uint8Array(bin.length);
		for (let i = 0; i < bin.length; i++) {
			bytes[i] = bin.charCodeAt(i);
		}
		window.REFL_BYTES = bytes;
	}, readFileSync(join(here, 'reflections_reference.bin')).toString('base64'));
	await page.addScriptTag({ content: readFileSync(join(here, 'reflections_tests.js'), 'utf8') + '\nvar REFL_REF = parseReflectionsReference(REFL_BYTES);\n' });

	// Reverb: the native send and convolver's run (reverb_reference.bin).
	await page.evaluate((b64) => {
		const bin = atob(b64);
		const bytes = new Uint8Array(bin.length);
		for (let i = 0; i < bin.length; i++) {
			bytes[i] = bin.charCodeAt(i);
		}
		window.REVERB_BYTES = bytes;
	}, readFileSync(join(here, 'reverb_reference.bin')).toString('base64'));
	// Reverb zones: two zones and a sound that moves from one to the other (reverb_zones_reference.bin).
	await page.evaluate((b64) => {
		const bin = atob(b64);
		const bytes = new Uint8Array(bin.length);
		for (let i = 0; i < bin.length; i++) {
			bytes[i] = bin.charCodeAt(i);
		}
		window.REVERB_ZONES_BYTES = bytes;
	}, readFileSync(join(here, 'reverb_zones_reference.bin')).toString('base64'));
	await page.addScriptTag({ content: readFileSync(join(here, 'reverb_tests.js'), 'utf8') + '\nvar REVERB_REF = parseReverbReference(REVERB_BYTES);\nvar REVERB_ZONES_REF = parseReverbZonesReference(REVERB_ZONES_BYTES);\n' });
	return { browser, page };
}
