/**
 * Renders listening clips of HRTF panning through the web driver (the AudioWorklet), for a person to judge by ear:
 * a noise-burst source circling the head, sweeping over it, and moving left to right, with the plain stereo pan
 * ("off", what GodotSampleDriver does without HRTF) and with HRTF ("on"). The native clips come from
 * hrtf_clips/clip.gd, which records the same paths from AudioServer's mix.
 *
 *   node hrtf_clips.mjs <output dir> [--chrome <path>]
 */

import { mkdirSync, writeFileSync } from 'fs';
import { join } from 'path';
import { openPage } from './harness.mjs';

const outDir = process.argv[2];
if (!outDir) {
	console.error('usage: node hrtf_clips.mjs <output dir> [--chrome <path>]');
	process.exit(2);
}
mkdirSync(outDir, { recursive: true });
const chromeIndex = process.argv.indexOf('--chrome');
const { browser, page } = await openPage(chromeIndex >= 0 ? process.argv[chromeIndex + 1] : undefined);

const rendered = await page.evaluate(async () => {
	const seconds = 6;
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
	const position = (motion, u) => {
		const a = u * 2 * Math.PI;
		if (motion === 'circle') {
			return [Math.sin(a), 0, -Math.cos(a)];
		}
		if (motion === 'elevation') {
			return [0, Math.sin(a), -Math.cos(a)];
		}
		return [Math.sin(a) * 3, 0, -1];
	};
	// _calc_output_vol_stereo() with panning strength 0.5 (the project default).
	const pan = ([x, , z]) => {
		const flat = Math.hypot(x, z);
		const g = Math.min(Math.max((1 - 0.5) * (1 - 0.5), 0), 1);
		const f = (1 - g) / (1 + g);
		const cosx = Math.min(Math.max(x / (flat === 0 ? 1 : flat), -1), 1);
		return [Math.sqrt((-f * cosx + 1) / 2), Math.sqrt((f * cosx + 1) / 2)];
	};
	const result = {};
	for (const motion of ['circle', 'elevation', 'left_right']) {
		for (const mode of ['off', 'on']) {
			const blocks = Math.ceil(frames / 512);
			const { out } = await render({
				frames,
				async setup(d, at) {
					d.createStream(1, source, source, 'disabled', 0, 0);
					await d.setHrtfQuality(96, true);
					await d.setHrtfTable(HRTF_TABLE);
					play(d, 1, 1, { vol: volumes(1, 1) });
					const playback = d.getPlayback(1);
					const gains = [];
					for (let b = 0; b < blocks; b++) {
						const dir = position(motion, (b * 512) / RATE / seconds);
						const when = (b * 512) / RATE;
						if (mode === 'on') {
							playback.setHrtf(true, dir[0], dir[1], dir[2], when);
						} else {
							const [l, r] = pan(dir);
							gains.push([when, l, r]);
						}
					}
					if (mode === 'off') {
						// The plain pan: the same volumes the engine sends the sample driver, a block at a time.
						gains.forEach(([, l, r], b) => {
							if (b === 0) {
								playback.setVolumes(Int32Array.of(0), volumes(l, r));
							} else {
								at((b * 512) / QUANTUM - 1e-4, () => playback.setVolumes(Int32Array.of(0), volumes(l, r)));
							}
						});
					}
				},
			});
			result[`${motion}_${mode}`] = [Array.from(out[0]), Array.from(out[1])];
		}
	}
	return { rate: RATE, clips: result };
});
await browser.close();

for (const [name, [left, right]] of Object.entries(rendered.clips)) {
	let peak = 0;
	for (let i = 0; i < left.length; i++) {
		peak = Math.max(peak, Math.abs(left[i]), Math.abs(right[i]));
	}
	const gain = Math.min(0.8 / Math.max(peak, 1e-6), 1);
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
	console.log(`web_${name}.wav peak ${peak.toFixed(3)}`);
}
