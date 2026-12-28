/**
 * Early reflections of Sample playbacks: the web driver's taps against the native delay line (AudioReflectionDelayLine,
 * servers/audio/audio_reflections.cpp). run_tests.mjs puts reflections_reference.bin on the page (REFL_BYTES, written by
 * reflections_reference.sh from the engine's own unit test): two taps' delays and volumes block by block, the noise that
 * went in and what the native line made of it.
 */

/** @return {{rate: number, blocks: number, frames: number, steps: !Array<!Array<!Array<number>>>, input: !Float32Array, output: !Float32Array}} */
function parseReflectionsReference(bytes) {
	const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
	const rate = view.getInt32(0, true);
	const blocks = view.getInt32(4, true);
	const frames = view.getInt32(8, true);
	let offset = 12;
	const next = () => {
		offset += 4;
		return view.getFloat32(offset - 4, true);
	};
	const steps = [];
	for (let b = 0; b < blocks; b++) {
		steps.push([[next(), next(), next()], [next(), next(), next()]]);
	}
	const read = () => {
		const data = new Float32Array(blocks * frames * 2);
		for (let i = 0; i < data.length; i++) {
			data[i] = next();
		}
		return data;
	};
	const input = read();
	const output = read();
	return { rate, blocks, frames, steps, input, output };
}

/**
 * Plays the reference's noise through a playback that is silent itself, so that only its taps are heard, and returns the
 * stereo output as interleaved frames.
 * @param {function(!Array<!Array<number>>): !Array<!Array<number>>=} mapStep Changes a step: a control that must not match.
 * @param {boolean=} withOcclusion Also occludes the playback, which must not touch the echoes.
 */
async function renderReflectionsReference(mapStep = (s) => s, withOcclusion = false) {
	const ref = REFL_REF;
	const frames = ref.blocks * ref.frames;
	const left = new Float32Array(frames);
	const right = new Float32Array(frames);
	for (let i = 0; i < frames; i++) {
		left[i] = ref.input[i * 2];
		right[i] = ref.input[i * 2 + 1];
	}
	const { out } = await render({
		frames,
		async setup(d, at) {
			d.createStream(1, left, right, 'disabled', 0, 0);
			play(d, 1, 1, { vol: volumes(0, 0) });
			const playback = d.getPlayback(1);
			const apply = (b) => {
				const step = mapStep(ref.steps[b]);
				const gains = new Float32Array(16);
				step.forEach(([, l, r], tap) => gains.set([l, r], tap * 8));
				playback.setReflections(0, Float32Array.from(step, (s) => s[0]), gains);
			};
			apply(0);
			if (withOcclusion) {
				playback.setOcclusion(0.1, 500, 0, 3);
			}
			for (let b = 1; b < ref.blocks; b++) {
				at((b * ref.frames) / QUANTUM, () => apply(b));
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

function reflectionsDifference(a, b, fromBlock, toBlock) {
	let worst = 0;
	for (let i = fromBlock * REFL_REF.frames * 2; i < toBlock * REFL_REF.frames * 2; i++) {
		worst = Math.max(worst, Math.abs(a[i] - b[i]));
	}
	return worst;
}

/** Blocks long enough after the last change of anything: a delay follows with a 50 ms time constant (4.7 blocks). */
const REFLECTIONS_SETTLED = [[8, 16], [38, 40]];

test('reflections: the taps match the native delay line', async () => {
	const rendered = await renderReflectionsReference();
	const whole = reflectionsDifference(rendered, REFL_REF.output, 0, REFL_REF.blocks);
	const settled = Math.max(...REFLECTIONS_SETTLED.map(([a, b]) => reflectionsDifference(rendered, REFL_REF.output, a, b)));
	const pass = whole < 0.05 && settled < 2e-3;
	return { pass, detail: `largest difference ${whole.toExponential(2)} over the run, ${settled.toExponential(2)} once settled (limits 0.05, 2e-3)` };
});

test('reflections: the comparison can fail (another delay, another volume, no echoes)', async () => {
	const late = await renderReflectionsReference((step) => step.map(([d, l, r]) => [d + 0.001, l, r]));
	const quiet = await renderReflectionsReference((step) => step.map(([d, l, r]) => [d, l * 0.8, r * 0.8]));
	const none = await renderReflectionsReference((step) => step.map(([d]) => [d, 0, 0]));
	const differences = [late, quiet, none].map((run) => reflectionsDifference(run, REFL_REF.output, 8, 16));
	const silence = Math.max(...none.map(Math.abs));
	const pass = differences.every((d) => d > 0.02) && silence === 0;
	return { pass, detail: `settled differences ${differences.map((d) => d.toFixed(3)).join(', ')} (each must exceed 0.02); no echoes and no volume is silence: ${silence}` };
});

test('reflections: occlusion of the straight line leaves the echoes alone', async () => {
	const rendered = await renderReflectionsReference(undefined, true);
	const plain = await renderReflectionsReference();
	const worst = reflectionsDifference(rendered, plain, 0, REFL_REF.blocks);
	return { pass: worst < 1e-6, detail: `largest difference ${worst.toExponential(2)} with the playback occluded` };
});
