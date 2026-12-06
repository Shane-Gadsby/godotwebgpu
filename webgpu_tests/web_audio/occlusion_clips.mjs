/**
 * Renders the listening clips of dynamic occlusion through the web driver (a BiquadFilterNode and a GainNode), for a
 * person to judge by ear: a noise-burst source walking past a wall, with occlusion off and on. The occlusion it plays
 * is the trace the engine's tracer made natively (occlusion_clips/make_native.sh writes native_wall_on.json): the same
 * C++ runs on both platforms, so the web only has to apply the numbers.
 *
 *   node occlusion_clips.mjs <native clips dir> <output dir> [--chrome <path>]
 */

import { mkdirSync, readFileSync, writeFileSync } from 'fs';
import { join } from 'path';
import { openPage } from './harness.mjs';

const [nativeDir, outDir] = process.argv.slice(2);
if (!nativeDir || !outDir) {
	console.error('usage: node occlusion_clips.mjs <native clips dir> <output dir> [--chrome <path>]');
	process.exit(2);
}
mkdirSync(outDir, { recursive: true });
const trace = JSON.parse(readFileSync(join(nativeDir, 'native_wall_on.json'), 'utf8')).trace.filter((entry) => entry[0] < 8.25);
const chromeIndex = process.argv.indexOf('--chrome');
const { browser, page } = await openPage(chromeIndex >= 0 ? process.argv[chromeIndex + 1] : undefined);

const rendered = await page.evaluate(async (trace) => {
	const seconds = 8;
	const frames = Math.round((seconds + 0.3) * RATE);
	const burst = Math.round(RATE * 0.25);
	const source = new Float32Array(frames);
	let state = 5;
	for (let i = 0; i < frames; i++) {
		const k = i % burst;
		if (k < RATE * 0.1) {
			state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
			source[i] = ((state >>> 8) / 8388608 - 1) * 0.5 * (1 - k / (RATE * 0.1));
		}
	}
	// _calc_output_vol_stereo() with panning strength 0.5 (the project default), and the inverse-distance attenuation of
	// a unit size of 10 limited to +3 dB.
	const pan = (x, z) => {
		const flat = Math.hypot(x, z);
		const g = Math.min(Math.max((1 - 0.5) * (1 - 0.5), 0), 1);
		const f = (1 - g) / (1 + g);
		const cosx = Math.min(Math.max(x / (flat === 0 ? 1 : flat), -1), 1);
		const attenuation = Math.min(Math.SQRT2, 10 / flat);
		return [Math.sqrt((-f * cosx + 1) / 2) * attenuation, Math.sqrt((f * cosx + 1) / 2) * attenuation];
	};
	const result = {};
	for (const mode of ['off', 'on']) {
		const { out } = await render({
			frames,
			async setup(d, at) {
				d.createStream(1, source, source, 'disabled', 0, 0);
				play(d, 1, 1, { vol: volumes(...pan(trace[0][3], -6)) });
				const playback = d.getPlayback(1);
				let last = null;
				trace.forEach(([t, gain, cutoff, x], i) => {
					const [l, r] = pan(x, -6);
					const quantum = Math.round((t * RATE) / QUANTUM);
					if (i > 0) {
						at(quantum, () => playback.setVolumes(Int32Array.of(0), volumes(l, r)));
					}
					// The driver is only told when a result changes.
					const key = `${gain}/${cutoff}`;
					if (mode === 'on' && key !== last) {
						last = key;
						playback.setOcclusion(gain, cutoff, (quantum * QUANTUM) / RATE);
					}
				});
			},
		});
		result[`wall_${mode}`] = [Array.from(out[0]), Array.from(out[1])];
	}
	return { rate: RATE, clips: result };
}, trace);
await browser.close();

for (const [name, [left, right]] of Object.entries(rendered.clips)) {
	// The native clips are written with a fixed gain of 1.6, so that off and on keep their levels relative to each other.
	const gain = 1.6;
	const data = Buffer.alloc(left.length * 4);
	for (let i = 0; i < left.length; i++) {
		data.writeInt16LE(Math.round(Math.max(-1, Math.min(1, left[i] * gain)) * 32767), i * 4);
		data.writeInt16LE(Math.round(Math.max(-1, Math.min(1, right[i] * gain)) * 32767), i * 4 + 2);
	}
	const header = Buffer.alloc(44);
	header.write('RIFF', 0);
	header.writeUInt32LE(36 + data.length, 4);
	header.write('WAVEfmt ', 8);
	header.writeUInt32LE(16, 16);
	header.writeUInt16LE(1, 20);
	header.writeUInt16LE(2, 22);
	header.writeUInt32LE(rendered.rate, 24);
	header.writeUInt32LE(rendered.rate * 4, 28);
	header.writeUInt16LE(4, 32);
	header.writeUInt16LE(16, 34);
	header.write('data', 36);
	header.writeUInt32LE(data.length, 40);
	writeFileSync(join(outDir, `web_${name}.wav`), Buffer.concat([header, data]));
	console.log(`web_${name}.wav`);
}
