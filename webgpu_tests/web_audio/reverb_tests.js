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

test('reverb: the reverb bus takes the wet signal through its volume, mute and send (AudioServer.reverb_bus)', async () => {
	// Bus 1 at -6.0206 dB (half), sending to Master like any new bus: the wet signal is half the native output.
	const half = await renderReverbReference((r) => r, (d) => {
		d.setBusVolumeDb(1, -6.0206);
		d.setReverbBus(1);
	}, 2);
	const halfDifference = reverbDifference(half, reverbScaled(0.5), 0, reverbEnd());
	// A send that goes backwards: bus 1 to bus 2, both at half, so only bus 1's half applies.
	const chain = await renderReverbReference((r) => r, (d) => {
		d.setBusVolumeDb(1, -6.0206);
		d.setBusVolumeDb(2, -6.0206);
		d.setBusSend(1, 2); // 1 -> 2 is backwards: AudioServer sends it to Master instead.
		d.setReverbBus(1);
	}, 3);
	const backwardsDifference = reverbDifference(chain, reverbScaled(0.5), 0, reverbEnd());
	const muted = await renderReverbReference((r) => r, (d) => {
		d.setBusMute(1, true);
		d.setReverbBus(1);
	}, 2);
	const mutedPeak = reverbPeak(muted);
	const master = await renderReverbReference((r) => r, (d) => {
		d.setBusVolumeDb(1, -6.0206);
		d.setReverbBus(0);
	}, 2);
	const masterDifference = reverbDifference(master, REVERB_REF.output, 0, reverbEnd());
	const pass = halfDifference < 5e-4 && backwardsDifference < 5e-4 && mutedPeak < 1e-6 && masterDifference < 5e-4;
	return { pass, detail: `through bus 1 at half: ${halfDifference.toExponential(2)} from half the native output; through bus 1 (its send goes backwards, so to Master) at half: ${backwardsDifference.toExponential(2)}; a muted bus peaks at ${mutedPeak.toExponential(2)}; reverb on Master with bus 1 at half: ${masterDifference.toExponential(2)} from the native output; limit 5e-4` };
});

test('reverb: the reverb bus follows the buses when they are added or removed, and falls back to Master when it is gone', async () => {
	// The engine says the new index of the reverb's bus after every change to the buses, and 0 when no bus has the name.
	const added = await renderReverbReference((r) => r, (d) => {
		d.setBusVolumeDb(1, -6.0206);
		d.setReverbBus(1);
		d.addBusAt(1); // The reverb's bus is bus 2 now; the new bus 1 is at full volume.
		d.setReverbBus(2);
	}, 2);
	const addedDifference = reverbDifference(added, reverbScaled(0.5), 0, reverbEnd());
	const removed = await renderReverbReference((r) => r, (d) => {
		d.setBusVolumeDb(1, -6.0206);
		d.setReverbBus(1);
		d.removeBus(1); // Its name matches nothing any more: Master.
		d.setReverbBus(0);
	}, 2);
	const removedDifference = reverbDifference(removed, REVERB_REF.output, 0, reverbEnd());
	const pass = addedDifference < 5e-4 && removedDifference < 5e-4;
	return { pass, detail: `after a bus is added in front of it: ${addedDifference.toExponential(2)} from half the native output; after it is removed: ${removedDifference.toExponential(2)} from the native output on Master; limit 5e-4` };
});

test('reverb: the reverb bus comparison can fail (a driver that kept the wet signal on Master ignores the bus volume)', async () => {
	const ignored = await renderReverbReference((r) => r, (d) => d.setBusVolumeDb(1, -6.0206), 2); // Never told the bus.
	const difference = reverbDifference(ignored, reverbScaled(0.5), 0, reverbEnd());
	return { pass: difference > 5e-3, detail: `the wet signal left on Master differs from half the native output by ${difference.toExponential(2)}, over 10 times the limit` };
});

test('reverb: an impulse response keeps its time in a 44.1 kHz context', async () => {
	// What went wrong in the first listening clips: the engine's impulse response and sound were made at the native mix
	// rate (44.1 kHz) and rendered in a 48 kHz context as if they were 48 kHz, so everything played 8.8% fast, a pitch
	// 1.5 semitones high. A delay of 10 ms must be 10 ms at the context's rate, and a tone must keep its frequency. (A
	// ConvolverNode refuses an impulse response of another rate than its context's, so the engine always hands over one
	// made at the mix rate, which on the web is the context's.)
	const rate = 44100;
	const frames = rate;
	const delaySeconds = 0.01;
	const noise = new Float32Array(frames);
	let state = 5;
	for (let i = 0; i < frames; i++) {
		state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
		noise[i] = ((state >>> 8) / 8388608 - 1) * 0.5;
	}
	const delay = async (impulseRate) => {
		const ir = new Float32Array(Math.round(impulseRate * delaySeconds) + 1);
		ir[ir.length - 1] = 1;
		const { out } = await render({
			frames,
			rate,
			async setup(d) {
				d.createStream(1, noise, noise, 'disabled', 0, 0);
				play(d, 1, 1, { vol: volumes(0, 0) });
				d.getPlayback(1).setReverbSend(1);
				d.setReverbImpulse(impulseRate, ir, ir, 0);
			},
		});
		// The delay in frames that best explains the output from the input, once the fade in (0.5 s) is over.
		let best = 0;
		let bestDot = -Infinity;
		const from = Math.round(0.6 * rate);
		for (let lag = 0; lag < 1000; lag++) {
			let dot = 0;
			for (let i = from; i < from + 4000; i++) {
				dot += out[0][i] * noise[i - lag];
			}
			if (dot > bestDot) {
				bestDot = dot;
				best = lag;
			}
		}
		return best;
	};
	const measured = await delay(rate);
	const expected = Math.round(delaySeconds * rate);
	const pass = Math.abs(measured - expected) <= 1;
	return { pass, detail: `a ${delaySeconds * 1000} ms delay is ${expected} frames at 44.1 kHz, and the output lags the input by ${measured}` };
});

test('reverb: a tone played in a 44.1 kHz context keeps its frequency through the driver, dry and reverbed', async () => {
	const rate = 44100;
	const hz = 440;
	const frames = rate * 2;
	const tone = Float32Array.from({ length: frames }, (_, i) => 0.4 * Math.sin((2 * Math.PI * hz * i) / rate));
	const one = new Float32Array(1);
	one[0] = 1;
	const measure = async (reverb) => {
		const { out } = await render({
			frames,
			rate,
			async setup(d) {
				d.createStream(1, tone, tone, 'disabled', 0, 0);
				play(d, 1, 1, { vol: volumes(reverb ? 0 : 1, reverb ? 0 : 1) });
				if (reverb) {
					d.getPlayback(1).setReverbSend(1);
					d.setReverbImpulse(rate, one, one, 0);
				}
			},
		});
		// Zero crossings (upward) between 0.8 s and 1.8 s.
		let crossings = 0;
		for (let i = Math.round(0.8 * rate); i < Math.round(1.8 * rate); i++) {
			if (out[0][i - 1] < 0 && out[0][i] >= 0) {
				crossings++;
			}
		}
		return crossings;
	};
	const dry = await measure(false);
	const wet = await measure(true);
	const pass = Math.abs(dry - hz) <= 1 && Math.abs(wet - hz) <= 1;
	return { pass, detail: `a ${hz} Hz tone has ${dry} upward zero crossings in a second dry and ${wet} through the reverb (each should be ${hz})` };
});

/**
 * reverb_zones_reference.bin: the engine's AudioReverbZoneSend and two AudioReverbConvolvers on stereo noise (the second
 * unit test of the reference, in tests/servers/test_audio_reverb.cpp). Two zones with an impulse response each, a sound
 * that stays in zone 0 and one that moves from zone 0 to zone 1 at a block (and from then on also sends `listen` to zone 0,
 * what reaches the listener's room), and what the two convolvers make together.
 * @return {!Object}
 */
function parseReverbZonesReference(bytes) {
	const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
	const rate = view.getInt32(0, true);
	const blocks = view.getInt32(4, true);
	const frames = view.getInt32(8, true);
	const irA = view.getInt32(12, true);
	const irB = view.getInt32(16, true);
	const moveBlock = view.getInt32(20, true);
	let offset = 24;
	const read = (count) => {
		const data = new Float32Array(count);
		for (let i = 0; i < count; i++) {
			data[i] = view.getFloat32(offset + i * 4, true);
		}
		offset += count * 4;
		return data;
	};
	const level = read(1)[0];
	const send = [read(blocks), read(blocks)];
	const listen = read(blocks);
	const a = [read(irA), read(irA)];
	const b = [read(irB), read(irB)];
	const total = blocks * frames;
	const input = [read(total * 2), read(total * 2)];
	const output = read(total * 2);
	return { rate, blocks, frames, moveBlock, level, send, listen, a, b, input, output };
}

/**
 * Plays the zones reference through two playbacks that only send, with the reference's impulse responses in zones 0 and 1.
 * @param {function(!Object): !Object=} mapRef Changes the reference: a control that must not match.
 * @param {function(number, number): number=} zoneOf The zone a playback (0 or 1) sends to at a block; the reference's by default.
 * @param {function(number, number): number=} listenOf What a playback sends to zone 0 from another zone at a block; the reference's by default.
 * @return {!Promise<!Float32Array>} The stereo output interleaved.
 */
async function renderReverbZones(mapRef = (r) => r, zoneOf, listenOf) {
	const ref = mapRef(REVERB_ZONES_REF);
	const zone = zoneOf ?? ((n, blk) => (n === 1 && blk >= ref.moveBlock ? 1 : 0));
	const listen = listenOf ?? ((n, blk) => (n === 1 ? ref.listen[blk] : 0));
	const frames = ref.blocks * ref.frames;
	const { out } = await render({
		frames,
		async setup(d) {
			for (let n = 0; n < 2; n++) {
				const left = new Float32Array(frames);
				const right = new Float32Array(frames);
				for (let i = 0; i < frames; i++) {
					left[i] = ref.input[n][i * 2];
					right[i] = ref.input[n][i * 2 + 1];
				}
				d.createStream(n + 1, left, right, 'disabled', 0, 0);
				play(d, n + 1, n + 1, { vol: volumes(0, 0) });
			}
			d.setReverbLevel(ref.level);
			d.setReverbImpulse(ref.rate, ref.a[0], ref.a[1], 0, 0);
			d.setReverbImpulse(ref.rate, ref.b[0], ref.b[1], 0, 1);
			for (let n = 0; n < 2; n++) {
				const playback = d.getPlayback(n + 1);
				for (let blk = 0; blk < ref.blocks; blk++) {
					playback.setReverbSend(ref.send[n][blk], (blk * ref.frames) / RATE, zone(n, blk), listen(n, blk));
				}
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

test('reverb zones: two zones and a sound that moves between them match the native reverb sample for sample', async () => {
	const rendered = await renderReverbZones();
	const ref = REVERB_ZONES_REF;
	const whole = reverbDifference(rendered, ref.output);
	// Before the move the second sound is in zone 0 with the first; after it, the two rooms ring apart.
	const before = reverbDifference(rendered, ref.output, 0, ref.moveBlock * ref.frames);
	const after = reverbDifference(rendered, ref.output, ref.moveBlock * ref.frames);
	const peak = reverbPeak(ref.output);
	return {
		pass: whole < 5e-4 && peak > 0.1,
		detail: `largest difference ${whole.toExponential(2)} over the run (${before.toExponential(2)} before the sound moves, ${after.toExponential(2)} after) against an output peak of ${peak.toFixed(2)}; limit 5e-4`,
	};
});

test('reverb zones: the comparison can fail (a sound that never moves, one sent to a zone with no room, one that jumps a block late, no second room, nothing reaching the listener\'s room)', async () => {
	const expected = REVERB_ZONES_REF.output;
	const deaf = await renderReverbZones((r) => r, undefined, () => 0);
	const deafDifference = reverbDifference(deaf, expected);
	const stays = await renderReverbZones((r) => r, () => 0);
	const nowhere = await renderReverbZones((r) => r, (n, blk) => (n === 1 && blk >= REVERB_ZONES_REF.moveBlock ? 2 : 0));
	const late = await renderReverbZones((r) => r, (n, blk) => (n === 1 && blk >= REVERB_ZONES_REF.moveBlock + 20 ? 1 : 0));
	const lone = await renderReverbZones((r) => ({ ...r, b: [r.b[0].map(() => 0), r.b[1].map(() => 0)] }));
	const staysDifference = reverbDifference(stays, expected);
	const nowhereDifference = reverbDifference(nowhere, expected);
	const lateDifference = reverbDifference(late, expected);
	const loneDifference = reverbDifference(lone, expected);
	const pass = staysDifference > 0.02 && nowhereDifference > 0.02 && lateDifference > 0.02 && loneDifference > 0.02 && deafDifference > 0.02;
	return {
		pass,
		detail: `never moves ${staysDifference.toFixed(3)}, moves to a zone nothing made ${nowhereDifference.toFixed(3)}, moves 20 blocks late ${lateDifference.toFixed(3)}, second room silent ${loneDifference.toFixed(3)}, no listener send ${deafDifference.toFixed(3)} (each must exceed 0.02; a match is under 0.0005)`,
	};
});

test('reverb zones: a sound in another room also rings in the listener\'s room, at its listener send, and not once it is back', async () => {
	// Zone 0 holds a long delay and zone 1 a short one, so which convolver a sound feeds can be read off the output time.
	const frames = RATE * 2;
	const impulse = new Float32Array(1);
	impulse[0] = 1;
	const longDelay = new Float32Array(RATE / 4);
	longDelay[longDelay.length - 1] = 1;
	const clicks = new Float32Array(frames);
	// After the impulse responses' half second fade in.
	clicks[Math.round(0.6 * RATE)] = 0.8;
	clicks[Math.round(1.4 * RATE)] = 0.8;
	const { out } = await render({
		frames,
		async setup(d) {
			d.createStream(1, clicks, clicks, 'disabled', 0, 0);
			play(d, 1, 1, { vol: volumes(0, 0) });
			d.setReverbImpulse(RATE, longDelay, longDelay, 0, 0);
			d.setReverbImpulse(RATE, impulse, impulse, 0, 1);
			const playback = d.getPlayback(1);
			// In zone 1 (behind a wall), with a quarter reaching the listener's room; back in zone 0 at 1.0 s.
			playback.setReverbSend(1, 0, 1, 0.25);
			playback.setReverbSend(1, 1.0, 0, 0.25);
		},
	});
	const peakIn = (from, to) => {
		let peak = 0;
		for (let i = Math.round(from * RATE); i < Math.round(to * RATE); i++) {
			peak = Math.max(peak, Math.abs(out[0][i]));
		}
		return peak;
	};
	// The first click: at once from zone 1 (0.8) and 0.25 s later from zone 0 at a quarter (0.2). The second, in zone 0
	// only: nothing at once, 0.8 a quarter second later.
	const ownRoom = peakIn(0.6, 0.62);
	const listenerRoom = peakIn(0.84, 0.86);
	const secondNow = peakIn(1.4, 1.42);
	const secondLate = peakIn(1.64, 1.67);
	const pass = Math.abs(ownRoom - 0.8) < 0.05 && Math.abs(listenerRoom - 0.2) < 0.02 && secondNow < 0.01 && Math.abs(secondLate - 0.8) < 0.05;
	return { pass, detail: `in zone 1: its own room ${ownRoom.toFixed(3)} (0.8), the listener's room ${listenerRoom.toFixed(3)} (0.2); back in zone 0: zone 1 ${secondNow.toFixed(3)} (0), zone 0 ${secondLate.toFixed(3)} (0.8)` };
});

test('reverb zones: a sound that moves to another zone leaves the first room\'s convolver (its tail rings, no new sound goes in)', async () => {
	// Zone 0 holds a long delay and zone 1 a short one, so which convolver a sound feeds can be read off the output time.
	const frames = RATE * 2;
	const impulse = new Float32Array(1);
	impulse[0] = 1;
	const longDelay = new Float32Array(RATE / 4);
	longDelay[longDelay.length - 1] = 1;
	// A click at 0.1 s and another at 1.0 s.
	const clicks = new Float32Array(frames);
	clicks[Math.round(0.1 * RATE)] = 0.8;
	clicks[Math.round(1.0 * RATE)] = 0.8;
	const { out } = await render({
		frames,
		async setup(d, at) {
			d.createStream(1, clicks, clicks, 'disabled', 0, 0);
			play(d, 1, 1, { vol: volumes(0, 0) });
			d.setReverbImpulse(RATE, longDelay, longDelay, 0, 0);
			d.setReverbImpulse(RATE, impulse, impulse, 0, 1);
			const playback = d.getPlayback(1);
			playback.setReverbSend(1, 0, 0);
			// Into zone 1 at 0.5 s, well before the second click.
			playback.setReverbSend(1, 0.5, 1);
		},
	});
	const peakIn = (from, to) => {
		let peak = 0;
		for (let i = Math.round(from * RATE); i < Math.round(to * RATE); i++) {
			peak = Math.max(peak, Math.abs(out[0][i]));
		}
		return peak;
	};
	// The first click rings 0.25 s later (zone 0); the second comes out at once (zone 1), and not 0.25 s later.
	const first = peakIn(0.34, 0.36);
	const secondNow = peakIn(1.0, 1.02);
	const secondLate = peakIn(1.24, 1.27);
	const pass = first > 0.3 && secondNow > 0.3 && secondLate < 0.01;
	return { pass, detail: `the first click comes back at 0.35 s from zone 0 (${first.toFixed(2)}), the second at once from zone 1 (${secondNow.toFixed(2)}) and not 0.25 s late (${secondLate.toFixed(3)})` };
});

/**
 * The send follows the sound's bus, as AudioServer::_update_reverb_bus_gains(): a 200 Hz tone that only sends (nothing to
 * its bus) through an impulse response of one sample, so the output is the send. Bus 1 is "Group", bus 2 sends to it and
 * is where the sound plays, bus 3 sends to Master.
 * @param {function(!Object, function(number, function())): void} change Called with the driver and `at`.
 * @return {!Promise<!Float32Array>} The left channel.
 */
async function renderBusSend(change) {
	const frames = RATE * 2;
	const tone = Float32Array.from({ length: RATE }, (_, i) => 0.25 * Math.sin((2 * Math.PI * 200 * i) / RATE));
	const { out } = await render({
		frames,
		buses: 4,
		async setup(d, at) {
			d.setBusSend(2, 1);
			d.createStream(1, tone, tone, 'forward', 0, RATE);
			play(d, 1, 1, { bus: 2, vol: volumes(0, 0) });
			d.setReverbImpulse(RATE, Float32Array.of(1), Float32Array.of(1), 0);
			change(d, at);
			d.getPlayback(1).setReverbSend(1, undefined, 0, 0, 2);
		},
	});
	return out[0];
}

/** The peak once the impulse response has faded in (0.5 s). */
function settledPeak(samples, from = 1.5, to = 2) {
	let peak = 0;
	for (let i = Math.round(from * RATE); i < Math.round(to * RATE); i++) {
		peak = Math.max(peak, Math.abs(samples[i]));
	}
	return peak;
}

test('reverb: the send follows the volume, mute and solo of the sound bus and the buses it sends to', async () => {
	const cases = [
		['open', () => {}, 1],
		['its bus at half', (d) => d.setBusVolumeDb(2, -6.0206), 0.5],
		['both at half', (d) => {
			d.setBusVolumeDb(2, -6.0206);
			d.setBusVolumeDb(1, -6.0206);
		}, 0.25],
		['its bus muted', (d) => d.setBusMute(2, true), 0],
		['the bus it sends to muted', (d) => d.setBusMute(1, true), 0],
		['its bus at volume zero', (d) => d.setBusVolumeDb(2, -200), 0],
		['another bus soloed', (d) => d.setBusSolo(3, true), 0],
		['its bus soloed and muted', (d) => {
			d.setBusSolo(2, true);
			d.setBusMute(2, true);
		}, 1],
		['Master at half, once', (d) => d.setBusVolumeDb(0, -6.0206), 0.5],
		['a bus it shares with the reverb bus, once', (d) => {
			d.setReverbBus(3);
			d.setBusSend(3, 1);
			d.setBusVolumeDb(1, -6.0206);
		}, 0.5],
		['the reverb bus, once', (d) => {
			d.setReverbBus(3);
			d.setBusVolumeDb(3, -6.0206);
		}, 0.5],
	];
	const wrong = [];
	for (const [name, change, factor] of cases) {
		const peak = settledPeak(await renderBusSend(change));
		if (!near(peak, 0.25 * factor, 0.005)) {
			wrong.push(`${name}: ${peak.toFixed(4)} where ${(0.25 * factor).toFixed(4)} was due`);
		}
	}
	return { pass: wrong.length === 0, detail: wrong.length === 0 ? `${cases.length} bus states, each at its level` : wrong.join('; ') };
});

test('reverb: a bus muted and unmuted mid-sound ramps the send, without a click', async () => {
	const at = (seconds) => Math.round((seconds * RATE) / QUANTUM);
	const samples = await renderBusSend((d, schedule) => {
		d.setBusMute(2, true);
		schedule(at(1.0), () => d.setBusMute(2, false));
		schedule(at(1.5), () => d.setBusMute(2, true));
	});
	let worst = 0;
	for (let i = 1; i < samples.length; i++) {
		worst = Math.max(worst, Math.abs(samples[i] - samples[i - 1]));
	}
	const tone = 0.25 * 2 * Math.sin((Math.PI * 200) / RATE); // The tone's own steepest step.
	const before = settledPeak(samples, 0.8, 0.99);
	const open = settledPeak(samples, 1.2, 1.49);
	const after = settledPeak(samples, 1.7, 2);
	const pass = worst <= tone * 1.05 && before < 1e-6 && near(open, 0.25, 0.005) && after < 1e-6;
	return { pass, detail: `muted ${before.toExponential(1)}, open ${open.toFixed(4)}, muted again ${after.toExponential(1)}; largest step ${worst.toExponential(2)} against the tone's ${tone.toExponential(2)}` };
});
