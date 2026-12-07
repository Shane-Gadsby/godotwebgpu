/**
 * Web Audio sample driver parity tests.
 *
 * Loads GodotSampleDriver straight from platform/web/js/libs/library_godot_audio.js (no engine build, no
 * export) into a Chrome page and runs sample_driver_tests.js there: every test renders the driver in an
 * OfflineAudioContext and compares the samples with ports of the native AudioServer / AudioStreamPlaybackWAV
 * behavior (loop modes, volume ramps and fades, bus sends/solo/mute/move, positions, the 3D high shelf), and in
 * hrtf_tests.js the HRTF worklet against a stored run of the engine's C++ voice (hrtf_reference.bin), and in
 * occlusion_tests.js the occlusion low-pass and gain against a stored run of the engine's C++ filter
 * (occlusion_reference.bin), and in reverb_tests.js the reverb send and ConvolverNodes against a stored run of the
 * engine's convolver (reverb_reference.bin).
 *
 * Usage:
 *   node run_tests.mjs [--filter <substring>] [--chrome <path>]
 * Needs Playwright (npm install here); uses system Chrome when present, Playwright's Chromium otherwise.
 */

import { openPage } from './harness.mjs';

const args = process.argv.slice(2);
const option = (name) => {
	const i = args.indexOf(name);
	return i >= 0 ? args[i + 1] : undefined;
};
const filter = option('--filter');
const { browser, page } = await openPage(option('--chrome'));

const results = await page.evaluate((f) => runTests(f), filter);
await browser.close();

let failed = 0;
for (const r of results) {
	if (!r.pass) {
		failed++;
	}
	console.log(`${r.pass ? 'PASS' : 'FAIL'}  ${r.name}\n      ${r.detail}`);
}
console.log(`\n${results.length - failed} / ${results.length} passed`);
process.exit(failed || results.length === 0 ? 1 : 0);
