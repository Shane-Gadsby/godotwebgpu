/**
 * What the browser spends on a new impulse response of the reverb: making the AudioBuffer and giving it to a
 * ConvolverNode (which prepares the partitions on the main thread), at the lengths the three qualities make at 48 kHz,
 * and what a live context's audio thread spends convolving it (the render time of an OfflineAudioContext, in multiples
 * of real time, with one second of noise going in).
 *
 *   node reverb_cost.mjs [--chrome <path>]
 */

import { openPage } from './harness.mjs';

const chromeIndex = process.argv.indexOf('--chrome');
const { browser, page } = await openPage(chromeIndex >= 0 ? process.argv[chromeIndex + 1] : undefined);
const results = await page.evaluate(async () => {
	const out = [];
	for (const seconds of [0.5, 1.0, 2.0, 3.5]) {
		const frames = Math.round(seconds * RATE);
		const left = new Float32Array(frames);
		const right = new Float32Array(frames);
		for (let i = 0; i < frames; i++) {
			left[i] = (Math.random() - 0.5) * Math.exp(-6.9 * i / frames);
			right[i] = (Math.random() - 0.5) * Math.exp(-6.9 * i / frames);
		}
		const ctx = new OfflineAudioContext(2, RATE * 4, RATE);
		const source = ctx.createBufferSource();
		const noise = ctx.createBuffer(1, RATE * 4, RATE);
		const data = noise.getChannelData(0);
		for (let i = 0; i < RATE; i++) {
			data[i] = Math.random() - 0.5;
		}
		source.buffer = noise;
		const set = [];
		let convolver = null;
		for (let k = 0; k < 5; k++) {
			const t0 = performance.now();
			const buffer = ctx.createBuffer(2, frames, RATE);
			buffer.copyToChannel(left, 0);
			buffer.copyToChannel(right, 1);
			convolver = ctx.createConvolver();
			convolver.normalize = false;
			convolver.buffer = buffer;
			set.push(performance.now() - t0);
		}
		source.connect(convolver);
		convolver.connect(ctx.destination);
		source.start();
		const t1 = performance.now();
		await ctx.startRendering();
		const render = performance.now() - t1;
		set.sort((a, b) => a - b);
		out.push({ seconds, setMs: set[2], renderMsPerSecond: render / 4 });
	}
	return out;
});
await browser.close();
for (const r of results) {
	console.log(`impulse response ${r.seconds} s: buffer and ConvolverNode made in ${r.setMs.toFixed(2)} ms (median of 5); convolving costs ${(r.renderMsPerSecond / 10).toFixed(1)}% of real time (offline, ${r.renderMsPerSecond.toFixed(0)} ms for one second)`);
}
