/**
 * HRTF panning of Sample playbacks: the web driver's AudioWorklet against the native voice (AudioHRTFVoice,
 * servers/audio/audio_hrtf.cpp). run_tests.mjs puts two things on the page:
 *
 *   HRTF_TABLE      the 48 kHz grid decoded from thirdparty/sadie_ii/sadie_d1_hrtf.h (what AudioHRTFSet gives
 *                   at 48 kHz: no resampling)
 *   HRTF_REFERENCE  a run of the native voice on noise (hrtf_reference.bin, written by hrtf_reference.sh from the
 *                   engine's own unit test): the directions block by block, the input and the output of each quality
 *
 * so what is compared is the engine's C++ against the worklet, sample for sample.
 */

const HRTF_BLOCK = 512;

/** @return {{blocks: number, frames: number, runs: number, steps: !Array<!Array<number>>, input: !Float32Array, outputs: !Array<!Float32Array>}} */
function parseHrtfReference(bytes) {
	const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
	const blocks = view.getInt32(4, true);
	const frames = view.getInt32(8, true);
	const runs = view.getInt32(12, true);
	let offset = 16;
	const steps = [];
	for (let b = 0; b < blocks; b++) {
		steps.push([0, 1, 2, 3].map((i) => view.getFloat32(offset + i * 4, true)));
		offset += 16;
	}
	const total = blocks * frames;
	const read = () => {
		const data = new Float32Array(total * 2);
		for (let i = 0; i < data.length; i++) {
			data[i] = view.getFloat32(offset + i * 4, true);
		}
		offset += data.length * 4;
		return data;
	};
	const input = read();
	const outputs = [];
	for (let r = 0; r < runs; r++) {
		outputs.push(read());
	}
	return { blocks, frames, runs, steps, input, outputs };
}

/** AudioHRTFSet::get_quality_taps() and get_quality_settings() at 48 kHz, by quality 0 (low), 1 (medium), 2 (high). */
const HRTF_QUALITIES = [
	{ taps: 48, interpolate: false },
	{ taps: 96, interpolate: true },
	{ taps: 128, interpolate: true },
];

/**
 * Plays the reference's noise through one worklet voice, moving it as the reference does, and returns the stereo
 * output as interleaved frames like the reference.
 * @param {number} quality
 * @param {function(!Array<number>): !Array<number>=} mapStep Changes a step: a control that must not match.
 * @return {!Promise<!Float32Array>}
 */
async function renderHrtfReference(quality, mapStep = (s) => s) {
	const ref = HRTF_REF;
	const frames = ref.blocks * ref.frames;
	const left = new Float32Array(frames);
	const right = new Float32Array(frames);
	for (let i = 0; i < frames; i++) {
		left[i] = ref.input[i * 2];
		right[i] = ref.input[i * 2 + 1];
	}
	let playback = null;
	const { out } = await render({
		frames,
		async setup(d, at) {
			d.createStream(1, left, right, 'disabled', 0, 0);
			d.setHrtfQuality(HRTF_QUALITIES[quality].taps, HRTF_QUALITIES[quality].interpolate);
			await d.setHrtfTable(HRTF_TABLE);
			play(d, 1, 1, { vol: volumes(1, 1) });
			playback = d.getPlayback(1);
			// Every change is scheduled before the render starts, at the time of its block: a change made while the
			// context is suspended can reach the worklet a quantum late, which depends on a race with the render thread.
			for (let b = 0; b < ref.blocks; b++) {
				const [x, y, z, on] = mapStep(ref.steps[b]);
				playback.setHrtf(on > 0.5, x, y, z, (b * ref.frames) / RATE);
			}
		},
	});
	const result = new Float32Array(frames * 2);
	for (let i = 0; i < frames; i++) {
		result[i * 2] = out[0][i];
		result[i * 2 + 1] = out[1][i];
	}
	return result;
}

function maxDifference(a, b) {
	let worst = 0;
	for (let i = 0; i < a.length; i++) {
		worst = Math.max(worst, Math.abs(a[i] - b[i]));
	}
	return worst;
}

HRTF_QUALITIES.forEach((q, quality) => {
	test(`HRTF: the worklet matches the native voice sample for sample (${['low', 'medium', 'high'][quality]}, ${q.taps} taps)`, async () => {
		const rendered = await renderHrtfReference(quality);
		const expected = HRTF_REF.outputs[quality];
		const worst = maxDifference(rendered, expected);
		// The same arithmetic in float and in double: a few ulps of a sum of ~100 products.
		// A voice that was not applied is a very different signal, and so is one in the wrong place.
		return { pass: worst < 2e-4, detail: `largest difference ${worst.toExponential(2)} over ${expected.length / 2} frames` };
	});
});

test('HRTF: the comparison can fail (a mirrored direction, a different set of filters, and the dry signal all differ)', async () => {
	const quality = 1;
	const expected = HRTF_REF.outputs[quality];
	const mirrored = await renderHrtfReference(quality, ([x, y, z, on]) => [-x, y, z, on]);
	const mirroredDifference = maxDifference(mirrored, expected);
	const unfiltered = await renderHrtfReference(quality, ([x, y, z]) => [x, y, z, 0]);
	const unfilteredDifference = maxDifference(unfiltered, expected);
	const tilted = await renderHrtfReference(quality, ([x, y, z, on]) => [x, y + 0.15, z, on]);
	const tiltedDifference = maxDifference(tilted, expected);
	const pass = mirroredDifference > 0.05 && unfilteredDifference > 0.05 && tiltedDifference > 5e-3;
	return {
		pass,
		detail: `mirrored ${mirroredDifference.toFixed(3)}, dry ${unfilteredDifference.toFixed(3)}, 0.15 higher ${tiltedDifference.toFixed(4)} (must exceed 0.05, 0.05, 0.005; a match is under 0.0002)`,
	};
});

test('HRTF: a source on the left is louder in the left ear and arrives there first; the right ear hears it later and duller', async () => {
	const frames = RATE / 2;
	const noise = new Float32Array(frames);
	let state = 12345;
	for (let i = 0; i < frames; i++) {
		state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
		noise[i] = ((state >>> 8) / 8388608 - 1) * 0.5;
	}
	// An impulse to read the arrival time, noise to read the level.
	const impulse = new Float32Array(frames);
	impulse[2000] = 1;
	const measure = async (signal, direction) => {
		const { out } = await render({
			frames,
			async setup(d) {
				d.createStream(1, signal, signal, 'disabled', 0, 0);
				await d.setHrtfTable(HRTF_TABLE);
				await d.setHrtfQuality(96, true);
				play(d, 1, 1, { vol: volumes(1, 1) });
				d.getPlayback(1).setHrtf(true, direction[0], direction[1], direction[2]);
			},
		});
		return out;
	};
	const energy = (a) => a.reduce((s, v) => s + v * v, 0);
	const left = await measure(noise, [-1, 0, 0]);
	const right = await measure(noise, [1, 0, 0]);
	const front = await measure(noise, [0, 0, -1]);
	const leftImpulse = await measure(impulse, [-1, 0, 0]);
	const peak = (a) => {
		let best = 0;
		for (let i = 0; i < a.length; i++) {
			if (Math.abs(a[i]) > Math.abs(a[best])) {
				best = i;
			}
		}
		return best;
	};
	const ratioLeft = energy(left[0]) / energy(left[1]);
	const ratioRight = energy(right[1]) / energy(right[0]);
	const ratioFront = energy(front[0]) / energy(front[1]);
	const lag = peak(leftImpulse[1]) - peak(leftImpulse[0]);
	const pass = ratioLeft > 3 && ratioRight > 3 && ratioFront > 0.7 && ratioFront < 1.4 && lag >= 15 && lag <= 45;
	return { pass, detail: `energy ratio near/far ear: left ${ratioLeft.toFixed(1)}, right ${ratioRight.toFixed(1)}, front L/R ${ratioFront.toFixed(2)}; the far ear's peak comes ${lag} frames later` };
});

test('HRTF: a playback that asked before the worklet had its table takes the filters once it has them', async () => {
	const frames = RATE / 2;
	const signal = new Float32Array(frames).fill(0.25);
	const { out } = await render({
		frames,
		async setup(d) {
			d.createStream(1, signal, signal, 'disabled', 0, 0);
			play(d, 1, 1, { vol: volumes(1, 1) });
			d.getPlayback(1).setHrtf(true, -1, 0, 0); // No table yet: kept for later.
			await d.setHrtfTable(HRTF_TABLE);
		},
	});
	// A steady 0.25 from a source on the left: the right ear gets less than the left.
	const [l, r] = [out[0][frames - 100], out[1][frames - 100]];
	return { pass: r < l * 0.8 && l > 0.1, detail: `left ${l.toFixed(3)}, right ${r.toFixed(3)}` };
});
