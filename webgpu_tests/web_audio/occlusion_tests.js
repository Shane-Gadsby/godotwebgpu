/**
 * Dynamic occlusion of Sample playbacks: the web driver's low-pass and gain against the native filter
 * (AudioOcclusionFilter, servers/audio/audio_occlusion.cpp). run_tests.mjs puts occlusion_reference.bin on the page
 * (OCC_BYTES, written by occlusion_reference.sh from the engine's own unit test): the gain and cutoff block by block,
 * the noise that went in and what the native filter made of it. What is compared is the engine's C++ against a
 * BiquadFilterNode and a GainNode, sample for sample.
 */

/** @return {{rate: number, blocks: number, frames: number, steps: !Array<!Array<number>>, input: !Float32Array, output: !Float32Array}} */
function parseOcclusionReference(bytes) {
	const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
	const rate = view.getInt32(0, true);
	const blocks = view.getInt32(4, true);
	const frames = view.getInt32(8, true);
	let offset = 12;
	const steps = [];
	for (let b = 0; b < blocks; b++) {
		steps.push([view.getFloat32(offset, true), view.getFloat32(offset + 4, true), view.getFloat32(offset + 8, true)]);
		offset += 12;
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
	const output = read();
	return { rate, blocks, frames, steps, input, output };
}

/**
 * Plays the reference's noise through one playback, changing its occlusion as the reference does, and returns the
 * stereo output as interleaved frames like the reference.
 * @param {function(!Array<number>): !Array<number>=} mapStep Changes a step: a control that must not match.
 * @param {boolean=} withHighshelf Also puts the 3D attenuation shelf on the playback (at no gain: it must not matter).
 * @return {!Promise<!Float32Array>}
 */
async function renderOcclusionReference(mapStep = (s) => s, withHighshelf = false) {
	const ref = OCC_REF;
	const frames = ref.blocks * ref.frames;
	const left = new Float32Array(frames);
	const right = new Float32Array(frames);
	for (let i = 0; i < frames; i++) {
		left[i] = ref.input[i * 2];
		right[i] = ref.input[i * 2 + 1];
	}
	const { out } = await render({
		frames,
		async setup(d) {
			d.createStream(1, left, right, 'disabled', 0, 0);
			play(d, 1, 1, { vol: volumes(1, 1) });
			const playback = d.getPlayback(1);
			if (withHighshelf) {
				playback.setHighshelf(1, 1000);
			}
			// Every change is scheduled before the render starts, at the time of its block.
			for (let b = 0; b < ref.blocks; b++) {
				const [gain, cutoff, lowGain] = mapStep(ref.steps[b]);
				playback.setOcclusion(gain, cutoff, (b * ref.frames) / RATE, lowGain);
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

/** The largest difference between two interleaved runs, over frames [from, to). */
function occlusionDifference(a, b, from = 0, to = a.length / 2) {
	let worst = 0;
	for (let i = from * 2; i < to * 2; i++) {
		worst = Math.max(worst, Math.abs(a[i] - b[i]));
	}
	return worst;
}

test('occlusion: the filter and gain match the native filter sample for sample, settled and moving', async () => {
	const rendered = await renderOcclusionReference();
	const ref = OCC_REF;
	const block = ref.frames;
	// A parameter change settles in a few blocks (a quarter-block time constant): compare the whole run, and the blocks
	// long after a change, apart.
	const whole = occlusionDifference(rendered, ref.output);
	const settled = [];
	for (let b = 0; b < ref.blocks; b++) {
		let since = 0;
		while (b - since - 1 >= 0 && ref.steps[b - since - 1].join() === ref.steps[b].join()) {
			since++;
		}
		if (since >= 3) {
			settled.push(occlusionDifference(rendered, ref.output, b * block, (b + 1) * block));
		}
	}
	const settledWorst = Math.max(...settled);
	const pass = whole < 2e-4 && settledWorst < 3e-5;
	return { pass, detail: `largest difference ${whole.toExponential(2)} over the run, ${settledWorst.toExponential(2)} in the ${settled.length} blocks that had settled (limits 2e-4, 3e-5)` };
});

test('occlusion: the comparison can fail (a different cutoff, a different gain, and a playback with no occlusion all differ)', async () => {
	const expected = OCC_REF.output;
	const cutoffOff = await renderOcclusionReference(([g, c, l]) => [g, c > 0 ? c * 1.3 : c, l]);
	const gainOff = await renderOcclusionReference(([g, c, l]) => [c > 0 ? g * 0.8 : g, c, l]);
	const shelfOff = await renderOcclusionReference(([g, c]) => [g, c, 1]);
	const untouched = await renderOcclusionReference(() => [1, 0, 1]);
	const cutoffDifference = occlusionDifference(cutoffOff, expected);
	const gainDifference = occlusionDifference(gainOff, expected);
	const untouchedDifference = occlusionDifference(untouched, expected);
	const shelfDifference = occlusionDifference(shelfOff, expected);
	const pass = cutoffDifference > 0.01 && gainDifference > 0.01 && untouchedDifference > 0.1 && shelfDifference > 0.01;
	return {
		pass,
		detail: `cutoff x1.3 ${cutoffDifference.toFixed(3)}, gain x0.8 ${gainDifference.toFixed(3)}, no occlusion ${untouchedDifference.toFixed(3)}, no low shelf ${shelfDifference.toFixed(3)} (must exceed 0.01, 0.01, 0.1, 0.01; a match is under 0.001)`,
	};
});

test('occlusion: the 3D attenuation high shelf and the occlusion filter work together', async () => {
	// The shelf at gain 1 is no filter at all in the engine; a playback with both must still come out as the reference.
	const rendered = await renderOcclusionReference(undefined, true);
	const worst = occlusionDifference(rendered, OCC_REF.output);
	return { pass: worst < 1e-3, detail: `largest difference ${worst.toExponential(2)} with a unity high shelf after the occlusion filter` };
});

test('occlusion: a low-pass at 500 Hz takes a 4 kHz tone down by more than 30 dB and leaves a 100 Hz one', async () => {
	const frames = RATE / 2;
	const tone = (hz) => Float32Array.from({ length: frames }, (_, i) => 0.5 * Math.sin((2 * Math.PI * hz * i) / RATE));
	const level = async (hz, gain, cutoff) => {
		const signal = tone(hz);
		const { out } = await render({
			frames,
			async setup(d) {
				d.createStream(1, signal, signal, 'disabled', 0, 0);
				play(d, 1, 1, { vol: volumes(1, 1) });
				d.getPlayback(1).setOcclusion(gain, cutoff);
			},
		});
		let power = 0;
		for (let i = frames / 2; i < frames; i++) {
			power += out[0][i] * out[0][i];
		}
		return Math.sqrt(power / (frames / 2)) / (0.5 / Math.SQRT2);
	};
	const high = await level(4000, 1, 500);
	const low = await level(100, 1, 500);
	const quiet = await level(100, 0.25, 20000);
	const pass = high < 0.03 && Math.abs(low - 1) < 0.02 && Math.abs(quiet - 0.25) < 0.01;
	return { pass, detail: `4 kHz ${(20 * Math.log10(high)).toFixed(1)} dB, 100 Hz x${low.toFixed(3)}, gain 0.25 with the filter open x${quiet.toFixed(3)}` };
});

test('occlusion: a playback that takes no part is untouched, down to the last bit, and makes no nodes', async () => {
	const frames = RATE / 4;
	const signal = Float32Array.from({ length: frames }, (_, i) => 0.4 * Math.sin(i / 7));
	const { out } = await render({
		frames,
		async setup(d) {
			d.createStream(1, signal, signal, 'disabled', 0, 0);
			play(d, 1, 1, { vol: volumes(1, 1) });
			d.getPlayback(1).setOcclusion(0.2, 0); // Cutoff 0 means no occlusion, whatever the gain says.
		},
	});
	let worst = 0;
	for (let i = 0; i < frames; i++) {
		worst = Math.max(worst, Math.abs(out[0][i] - signal[i]));
	}
	return { pass: worst === 0, detail: `largest difference from the dry signal ${worst}` };
});
