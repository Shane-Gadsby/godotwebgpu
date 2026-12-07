/**
 * Path-traced reverb of Sample playbacks: the web driver's send (a GainNode that downmixes to one channel) and its
 * ConvolverNodes against the native reverb (AudioReverbSend and AudioReverbConvolver, servers/audio/audio_reverb.cpp).
 * run_tests.mjs puts reverb_reference.bin on the page (REVERB_BYTES, written by reverb_reference.sh from the engine's
 * own unit test): the send's gain block by block, the two impulse responses, the stereo noise that went in and what the
 * native reverb made of it, through a crossfade from one impulse response to the other. What is compared is the
 * engine's C++ against Web Audio, sample for sample.
 */

// Firefox has no OfflineAudioContext.suspend(), so nothing can happen mid-render there: the impulse response is not
// switched, and the tests that do not depend on the switch compare only the part of the run before it (reverbEnd()).
const CAN_SUSPEND = typeof OfflineAudioContext.prototype.suspend === 'function';

/** @return {!Object} */
function parseReverbReference(bytes) {
	const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
	const rate = view.getInt32(0, true);
	const blocks = view.getInt32(4, true);
	const frames = view.getInt32(8, true);
	const irA = view.getInt32(12, true);
	const irB = view.getInt32(16, true);
	const switchBlock = view.getInt32(20, true);
	let offset = 24;
	const level = view.getFloat32(offset, true);
	offset += 4;
	const read = (count) => {
		const data = new Float32Array(count);
		for (let i = 0; i < count; i++) {
			data[i] = view.getFloat32(offset + i * 4, true);
		}
		offset += count * 4;
		return data;
	};
	const send = read(blocks);
	const a = [read(irA), read(irA)];
	const b = [read(irB), read(irB)];
	const total = blocks * frames;
	const input = read(total * 2);
	const output = read(total * 2);
	return { rate, blocks, frames, switchBlock, level, send, a, b, input, output };
}

/**
 * Plays the reference's stereo noise through one playback that only sends (its own volume to the bus is 0), through the
 * reverb with the reference's two impulse responses and send gains, and returns the stereo output interleaved.
 * @param {function(!Object): !Object=} mapRef Changes the reference: a control that must not match.
 * @param {function(!Object, number): void=} extra Called with the driver and the render helper's `at` before rendering.
 * @param {number=} buses How many buses the driver has (the reverb goes to bus 0, Master, unless `extra` says otherwise).
 * @return {!Promise<!Float32Array>}
 */
async function renderReverbReference(mapRef = (r) => r, extra, buses = 1) {
	const ref = mapRef(REVERB_REF);
	const frames = ref.blocks * ref.frames;
	const left = new Float32Array(frames);
	const right = new Float32Array(frames);
	for (let i = 0; i < frames; i++) {
		left[i] = ref.input[i * 2];
		right[i] = ref.input[i * 2 + 1];
	}
	const { out } = await render({
		frames,
		buses,
		async setup(d, at) {
			d.createStream(1, left, right, 'disabled', 0, 0);
			play(d, 1, 1, { vol: volumes(0, 0) });
			const playback = d.getPlayback(1);
			d.setReverbLevel(ref.level);
			d.setReverbImpulse(ref.rate, ref.a[0], ref.a[1], 0);
			for (let blk = 0; blk < ref.blocks; blk++) {
				playback.setReverbSend(ref.send[blk], (blk * ref.frames) / RATE);
			}
			if (CAN_SUSPEND) {
				at(ref.switchBlock * ref.frames / QUANTUM, () => {
					d.setReverbImpulse(ref.rate, ref.b[0], ref.b[1]);
				});
			}
			if (extra) {
				extra(d, at);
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

/** The frame the comparisons of the tests that do not look at the switch run to: the whole run, or the part before it. */
function reverbEnd() {
	return CAN_SUSPEND ? REVERB_REF.blocks * REVERB_REF.frames : REVERB_REF.switchBlock * REVERB_REF.frames;
}

function reverbDifference(a, b, from = 0, to = a.length / 2) {
	let worst = 0;
	for (let i = from * 2; i < to * 2; i++) {
		worst = Math.max(worst, Math.abs(a[i] - b[i]));
	}
	return worst;
}

test('reverb: the send, the convolution and the crossfade match the native reverb sample for sample', async () => {
	const rendered = await renderReverbReference();
	const ref = REVERB_REF;
	const block = ref.frames;
	const whole = reverbDifference(rendered, ref.output, 0, reverbEnd());
	// The same, apart: the first half second (the first fade in), the crossfade, and the settled end.
	const fade = Math.round(0.5 * RATE);
	const fadeIn = reverbDifference(rendered, ref.output, 0, fade);
	const crossfade = CAN_SUSPEND ? reverbDifference(rendered, ref.output, ref.switchBlock * block, ref.switchBlock * block + fade) : NaN;
	const settled = CAN_SUSPEND ? reverbDifference(rendered, ref.output, ref.switchBlock * block + fade) : NaN;
	let peak = 0;
	for (let i = 0; i < ref.output.length; i++) {
		peak = Math.max(peak, Math.abs(ref.output[i]));
	}
	const pass = whole < 5e-4 && peak > 0.1;
	return {
		pass,
		detail: `${CAN_SUSPEND ? '' : '(only up to the switch of impulse responses, which this browser cannot do mid-render) '}largest difference ${whole.toExponential(2)} over the run (fade in ${fadeIn.toExponential(2)}, crossfade ${crossfade.toExponential(2)}, after ${settled.toExponential(2)}) against an output peak of ${peak.toFixed(2)}; limit 5e-4`,
	};
});

test('reverb: the comparison can fail (a different level, another impulse response, a shifted send and no send all differ)', async () => {
	const expected = REVERB_REF.output;
	const level = await renderReverbReference((r) => ({ ...r, level: r.level * 1.25 }));
	const swapped = await renderReverbReference((r) => ({ ...r, a: [r.a[1], r.a[0]], b: [r.b[1], r.b[0]] }));
	const quiet = await renderReverbReference((r) => ({ ...r, send: r.send.map((g) => g * 0.8) }));
	const none = await renderReverbReference((r) => ({ ...r, send: r.send.map(() => 0) }));
	const levelDifference = reverbDifference(level, expected);
	const swappedDifference = reverbDifference(swapped, expected);
	const quietDifference = reverbDifference(quiet, expected);
	const noneDifference = reverbDifference(none, expected);
	const pass = levelDifference > 0.02 && swappedDifference > 0.02 && quietDifference > 0.02 && noneDifference > 0.1;
	return {
		pass,
		detail: `level x1.25 ${levelDifference.toFixed(3)}, ears swapped ${swappedDifference.toFixed(3)}, send x0.8 ${quietDifference.toFixed(3)}, no send ${noneDifference.toFixed(3)} (must exceed 0.02, 0.02, 0.02, 0.1; a match is under 0.0005)`,
	};
});

test('reverb: an impulse response that arrives in a fade waits for it, then fades in over the next', async () => {
	// Three impulse responses of one sample each (a pure delay of a sample count), so what is playing can be read off the
	// output: A from the start, B when the first fade is over, C offered during B's fade.
	const frames = RATE * 3;
	const noise = new Float32Array(frames);
	let state = 3;
	for (let i = 0; i < frames; i++) {
		state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
		noise[i] = ((state >>> 8) / 8388608 - 1) * 0.5;
	}
	const delta = (delay) => {
		const ir = new Float32Array(delay + 1);
		ir[delay] = 1;
		return ir;
	};
	const { out, driver } = await render({
		frames,
		async setup(d, at) {
			d.createStream(1, noise, noise, 'disabled', 0, 0);
			play(d, 1, 1, { vol: volumes(0, 0) });
			d.getPlayback(1).setReverbSend(1);
			d.setReverbImpulse(RATE, delta(100), delta(100), 0);
			// B at 1 s (A's fade ended at 0.5 s); C at 1.2 s, in B's fade (1 s to 1.5 s).
			at(RATE * 1 / QUANTUM, () => d.setReverbImpulse(RATE, delta(200), delta(200)));
			at(Math.round(RATE * 1.2 / QUANTUM), () => d.setReverbImpulse(RATE, delta(300), delta(300)));
			// The fade ends at 1.5 s; the engine's real context has a timer for this, an offline one is driven.
			at(Math.round(RATE * 1.5 / QUANTUM), () => d.reverbHousekeeping());
		},
	});
	// Which delay carries the output at a time: least squares of the output on the three delayed inputs.
	const weights = (from, to) => {
		const delays = [100, 200, 300];
		const result = [];
		for (const delay of delays) {
			let dot = 0;
			let norm = 0;
			for (let i = from; i < to; i++) {
				dot += out[0][i] * noise[i - delay];
				norm += noise[i - delay] * noise[i - delay];
			}
			result.push(dot / norm);
		}
		return result;
	};
	const at = (seconds) => Math.round(seconds * RATE);
	const early = weights(at(0.6), at(0.9)); // A alone.
	const middle = weights(at(1.2), at(1.4)); // B fading in, A fading out: C waits.
	const late = weights(at(2.2), at(2.8)); // C alone.
	const mixedBA = middle[0] > 0.1 && middle[1] > 0.1 && Math.abs(middle[2]) < 0.05;
	const pass = early[0] > 0.95 && Math.abs(early[1]) < 0.02 && Math.abs(early[2]) < 0.02
		&& mixedBA
		&& late[2] > 0.95 && Math.abs(late[0]) < 0.02 && Math.abs(late[1]) < 0.02;
	return {
		pass,
		detail: `A ${early.map((w) => w.toFixed(2)).join('/')} alone, then ${middle.map((w) => w.toFixed(2)).join('/')} (A, B, C) while B fades in and C waits, then ${late.map((w) => w.toFixed(2)).join('/')}`,
	};
});

test('reverb: a playback that never sends makes no nodes and the dry sound is untouched', async () => {
	const frames = RATE / 4;
	const signal = Float32Array.from({ length: frames }, (_, i) => 0.4 * Math.sin(i / 7));
	const { out } = await render({
		frames,
		async setup(d) {
			d.createStream(1, signal, signal, 'disabled', 0, 0);
			play(d, 1, 1, { vol: volumes(1, 1) });
			d.getPlayback(1).setReverbSend(0);
		},
	});
	let worst = 0;
	for (let i = 0; i < frames; i++) {
		worst = Math.max(worst, Math.abs(out[0][i] - signal[i]));
	}
	return { pass: worst === 0, detail: `largest difference from the dry signal ${worst}` };
});

test('reverb: the send comes after the occlusion filter and before the 3D attenuation shelf and the volumes', async () => {
	// A tone at 4 kHz through a 500 Hz occlusion low-pass sends almost nothing; with the occlusion open it sends it all.
	const frames = RATE;
	const tone = Float32Array.from({ length: frames }, (_, i) => 0.5 * Math.sin((2 * Math.PI * 4000 * i) / RATE));
	const delta = new Float32Array(1);
	delta[0] = 1;
	const level = async (cutoff, shelf, volume) => {
		const { out } = await render({
			frames,
			async setup(d) {
				d.createStream(1, tone, tone, 'disabled', 0, 0);
				// The sound itself is silent on the bus (volume 0 or the shelf closing it): only the reverb is heard.
				play(d, 1, 1, { vol: volumes(volume, volume) });
				const playback = d.getPlayback(1);
				if (shelf) {
					playback.setHighshelf(0.01, 1000);
				}
				playback.setOcclusion(1, cutoff);
				playback.setReverbSend(1);
				d.setReverbImpulse(RATE, delta, delta, 0);
			},
		});
		// The reverb fades in over 0.5 s: measure after it.
		let power = 0;
		for (let i = RATE * 0.7; i < RATE * 0.95; i++) {
			power += out[0][i] * out[0][i];
		}
		return Math.sqrt(power / (RATE * 0.25));
	};
	const open = await level(20000, false, 0);
	const muffled = await level(500, false, 0);
	const shelved = await level(20000, true, 0);
	const pass = open > 0.3 && muffled < open * 0.05 && shelved > open * 0.9;
	return { pass, detail: `a 4 kHz tone sends ${open.toFixed(3)} open, ${muffled.toFixed(4)} through a 500 Hz occlusion low-pass, ${shelved.toFixed(3)} with the 3D shelf closed on the dry sound (limits: over 0.3, under 5% of open, over 90% of open)` };
});

/** The largest absolute value of a rendered output. */
function reverbPeak(a) {
	let peak = 0;
	for (let i = 0; i < a.length; i++) {
		peak = Math.max(peak, Math.abs(a[i]));
	}
	return peak;
}

/** @return {!Float32Array} The reference output times `factor`. */
function reverbScaled(factor) {
	return REVERB_REF.output.map((v) => v * factor);
}

test('reverb: a source\'s reverb_send scales the wet signal (a send of 0.5 is half the amplitude, 0 is none)', async () => {
	// AudioStreamPlayer3D multiplies the send it gives the driver by reverb_send, and the convolution is linear: the
	// native output (reverb_reference.bin, whose sends are the unscaled ones) times the amount is what the web must make.
	const half = await renderReverbReference((r) => ({ ...r, send: r.send.map((g) => g * 0.5) }));
	const quarter = await renderReverbReference((r) => ({ ...r, send: r.send.map((g) => g * 0.25) }));
	const none = await renderReverbReference((r) => ({ ...r, send: r.send.map(() => 0) }));
	const halfDifference = reverbDifference(half, reverbScaled(0.5), 0, reverbEnd());
	const quarterDifference = reverbDifference(quarter, reverbScaled(0.25), 0, reverbEnd());
	const nonePeak = reverbPeak(none);
	const pass = halfDifference < 5e-4 && quarterDifference < 5e-4 && nonePeak < 1e-6;
	return { pass, detail: `largest difference from the native output times the amount: ${halfDifference.toExponential(2)} at 0.5, ${quarterDifference.toExponential(2)} at 0.25, a peak of ${nonePeak.toExponential(2)} at 0; limit 5e-4` };
});

test('reverb: the send amount comparison can fail (a driver that ignored the amount makes the full wet signal)', async () => {
	const ignored = await renderReverbReference((r) => r); // The unscaled sends: what ignoring a send of 0.5 would send.
	const difference = reverbDifference(ignored, reverbScaled(0.5), 0, reverbEnd());
	return { pass: difference > 5e-3, detail: `the unscaled sends differ from half the native output by ${difference.toExponential(2)}, over 10 times the limit` };
});
