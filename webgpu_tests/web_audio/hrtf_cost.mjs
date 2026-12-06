/**
 * What an HRTF voice costs in the web driver's AudioWorklet: renders 20 seconds of audio in an OfflineAudioContext
 * with 0, 1, 4 and 8 voices (8 is what the driver keeps made ahead; more are made as they are needed), static and
 * with a new direction every mix block, at each quality, and prints the render time over the audio length: the
 * share of one core the audio thread spends, a voice at a time.
 *
 *   node hrtf_cost.mjs [--chrome <path>]
 */

import { openPage } from './harness.mjs';

const chromeIndex = process.argv.indexOf('--chrome');
const { browser, page } = await openPage(chromeIndex >= 0 ? process.argv[chromeIndex + 1] : undefined);

const rows = await page.evaluate(async () => {
	const seconds = 20;
	const frames = seconds * RATE;
	const noise = new Float32Array(frames);
	let state = 9;
	for (let i = 0; i < frames; i++) {
		state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
		noise[i] = ((state >>> 8) / 8388608 - 1) * 0.3;
	}
	const run = async (voices, moving, quality) => {
		const ctx = new OfflineAudioContext(2, frames, RATE);
		const d = GodotSampleDriver(ctx);
		d.setBusCount(1);
		d.createStream(1, noise, noise, 'disabled', 0, 0);
		d.setHrtfQuality(HRTF_QUALITIES[quality].taps, HRTF_QUALITIES[quality].interpolate);
		await d.setHrtfTable(HRTF_TABLE);
		for (let v = 0; v < voices; v++) {
			d.startPlayback(100 + v, 1, 0, 1, Int32Array.of(0), volumes(0.1, 0.1));
			const playback = d.getPlayback(100 + v);
			playback.setHrtf(true, Math.sin(v), 0, -Math.cos(v), 0);
			if (moving) {
				for (let b = 1; b < frames / 512; b++) {
					const a = v + b * 0.05;
					playback.setHrtf(true, Math.sin(a), 0.3 * Math.sin(a * 0.7), -Math.cos(a), (b * 512) / RATE);
				}
			}
		}
		// Let the voices' worklet nodes come up, then time the render alone.
		await new Promise((resolve) => setTimeout(resolve, 300));
		const start = performance.now();
		await ctx.startRendering();
		return performance.now() - start;
	};
	const best = async (voices, moving, quality) => {
		let t = Infinity;
		for (let i = 0; i < 3; i++) {
			t = Math.min(t, await run(voices, moving, quality));
		}
		return t;
	};
	const out = [];
	const baseline = await best(0, false, 1);
	out.push(`no voices: ${baseline.toFixed(0)} ms for ${seconds} s`);
	for (const quality of [0, 1, 2]) {
		for (const moving of [false, true]) {
			for (const voices of [1, 4, 8]) {
				const t = await best(voices, moving, quality);
				const perVoice = (t - baseline) / voices;
				out.push(`${['low', 'medium', 'high'][quality]} ${moving ? 'moving' : 'static'} ${voices} voices: ${t.toFixed(0)} ms, ${(perVoice / (seconds * 1000) * 100).toFixed(2)}% of a core a voice`);
			}
		}
	}
	return out;
});
console.log(rows.join('\n'));
await browser.close();
