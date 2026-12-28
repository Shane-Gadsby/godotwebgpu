/**************************************************************************/
/*  library_godot_audio.js                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

/**
 * The Web Audio backend of AudioServer's sample playback (AudioStreamPlayer's playback_type = Sample).
 *
 * It reproduces what AudioServer::_mix_step() does with a stream playback, on a Web Audio graph:
 *
 *   AudioBufferSourceNode -> fader -> [high-shelf filter] -> one mixer per bus -> bus volume -> bus mute/solo -> send
 *
 * - Volumes ramp across one mix block when they change, a playback added to a bus starts at full volume, and a
 *   playback removed from a bus, stopped or paused fades out over one block, as AudioServer does.
 * - Buses follow AudioServer's routing rules: a send to a bus that does not exist or is not before the sender goes
 *   to Master, and solo keeps the soloed buses and their send chains audible while ignoring mute.
 * - Loops use the source's native loop points. Ping-pong and backward loops are unrolled into the buffer, so they
 *   play like AudioStreamPlaybackWAV does.
 * - Playback positions are computed from the context clock and the playback rate, not reported by a worklet.
 *
 * @param {!AudioContext} audioContext
 */
function GodotSampleDriver(audioContext) {
	/** @type {?AudioContext} */
	let ctx = audioContext;

	/**
	 * The AudioWorklet module that does HRTF panning for Sample playbacks. It is the same algorithm as AudioHRTFVoice in
	 * servers/audio/audio_hrtf.cpp, which AudioServer uses for Stream playbacks, on the table AudioHRTFSet made for the
	 * context's sample rate: that is what makes a 3D sound pan the same on both. Kept as text because a worklet runs a
	 * module, and loaded from a Blob so that no extra file has to ship with an export.
	 * @type {string}
	 */
	const HRTF_WORKLET_SOURCE = `'use strict';
// HRTF panning of one Sample playback: the same algorithm as AudioHRTFVoice in servers/audio/audio_hrtf.cpp, on the
// table AudioHRTFSet made for this sample rate. Keep the two in step (webgpu_tests/web_audio checks them against each other).
const RAMP_FRAMES = 512;
const DELAY_HISTORY = 512;
const CHUNK_FRAMES = 128;
const MAX_TAPS = 256;
const DIRECTION_EPSILON = 1e-4;

/** The grid and the quality the main thread sent through the table loader node. */
let table = null;
let quality = { taps: 96, interpolate: true, version: 0 };

function tailWindow(tap, taps) {
	const fade = Math.max(4, Math.floor(taps / 8));
	const start = taps - fade;
	if (tap < start) {
		return 1;
	}
	if (tap >= taps) {
		return 0;
	}
	return 0.5 * (1 + Math.cos(Math.PI * (tap - start + 1) / (fade + 1)));
}

function newState() {
	return {
		taps: [new Float32Array(MAX_TAPS), new Float32Array(MAX_TAPS)],
		delay: new Float32Array(2),
		weight: 0,
		tapCount: 0,
	};
}

/**
 * AudioHRTFSet::get_filter(), straight into a state: taps reversed, the delay clamped.
 * @param {!Object} state
 * @param {number} dx
 * @param {number} dy
 * @param {number} dz
 * @param {number} weight
 */
function loadState(state, dx, dy, dz, weight) {
	const t = table;
	const taps = Math.min(Math.max(quality.taps, 1), Math.min(t.taps, MAX_TAPS));
	const length = Math.sqrt(dx * dx + dy * dy + dz * dz);
	if (length < 1e-6) {
		dx = 0;
		dy = 0;
		dz = -1;
	} else {
		dx /= length;
		dy /= length;
		dz /= length;
	}
	let azimuth = Math.atan2(-dx, -dz) * 180 / Math.PI;
	if (azimuth < 0) {
		azimuth += 360;
	}
	const elevation = Math.asin(Math.min(Math.max(dy, -1), 1)) * 180 / Math.PI;
	const rings = t.ringAzimuths.length;
	const ringPos = Math.min(Math.max((elevation + 90) / t.ringStep, 0), rings - 1);
	const ring0 = Math.min(Math.floor(ringPos), rings - 1);
	const ring1 = Math.min(ring0 + 1, rings - 1);
	const ringFrac = ringPos - ring0;

	const pickIndex = [];
	const pickWeight = [];
	const addRing = (ring, ringWeight) => {
		const n = t.ringAzimuths[ring];
		const u = azimuth / 360 * n;
		let k0 = Math.floor(u);
		const frac = u - k0;
		k0 %= n;
		const k1 = (k0 + 1) % n;
		if (quality.interpolate) {
			pickIndex.push(t.ringFirst[ring] + k0, t.ringFirst[ring] + k1);
			pickWeight.push(ringWeight * (1 - frac), ringWeight * frac);
		} else {
			pickIndex.push(t.ringFirst[ring] + (frac >= 0.5 ? k1 : k0));
			pickWeight.push(ringWeight);
		}
	};
	if (quality.interpolate) {
		addRing(ring0, 1 - ringFrac);
		addRing(ring1, ringFrac);
	} else {
		addRing(ringFrac >= 0.5 ? ring1 : ring0, 1);
	}

	state.tapCount = taps;
	const sum = new Float64Array(taps);
	for (let e = 0; e < 2; e++) {
		sum.fill(0);
		let delay = 0;
		for (let p = 0; p < pickIndex.length; p++) {
			const w = pickWeight[p];
			if (w === 0) {
				continue;
			}
			const base = (pickIndex[p] * 2 + e) * t.taps;
			for (let k = 0; k < taps; k++) {
				sum[k] += w * t.filters[base + k];
			}
			delay += w * t.delays[pickIndex[p] * 2 + e];
		}
		for (let k = 0; k < taps; k++) {
			state.taps[e][taps - 1 - k] = sum[k] * tailWindow(k, taps);
		}
		state.delay[e] = Math.min(Math.max(delay, 0), DELAY_HISTORY - 2);
	}
	state.weight = weight;
}

function copyState(to, from) {
	to.tapCount = from.tapCount;
	to.weight = from.weight;
	to.delay.set(from.delay);
	to.taps[0].set(from.taps[0]);
	to.taps[1].set(from.taps[1]);
}

/**
 * out[i] = sum of taps[k] * x[base + i - (count - 1) + k] for k below count: the filter over the delayed signal, with the
 * taps in the reversed order loadState() stores them in, so the loop runs forwards over both.
 */
function fir(x, base, taps, count, n, out) {
	for (let i = 0; i < n; i++) {
		const start = base + i - (count - 1);
		let s0 = 0;
		let s1 = 0;
		let s2 = 0;
		let s3 = 0;
		let k = 0;
		for (; k + 4 <= count; k += 4) {
			s0 += taps[k] * x[start + k];
			s1 += taps[k + 1] * x[start + k + 1];
			s2 += taps[k + 2] * x[start + k + 2];
			s3 += taps[k + 3] * x[start + k + 3];
		}
		for (; k < count; k++) {
			s0 += taps[k] * x[start + k];
		}
		out[i] = (s0 + s1) + (s2 + s3);
	}
}

class HrtfVoice {
	constructor() {
		this.states = [newState(), newState()];
		this.current = 0;
		this.rampPos = RAMP_FRAMES;
		this.stale = true;
		this.targetEnabled = false;
		this.targetDirection = [0, 0, 0];
		this.targetQualityVersion = -1;
		this.ring = new Float32Array(DELAY_HISTORY);
		this.ringPos = 0;
		this.history = [new Float32Array(MAX_TAPS - 1), new Float32Array(MAX_TAPS - 1)];
		this.delayed = [new Float32Array(MAX_TAPS - 1 + CHUNK_FRAMES), new Float32Array(MAX_TAPS - 1 + CHUNK_FRAMES)];
		this.dryLeft = new Float32Array(CHUNK_FRAMES);
		this.dryRight = new Float32Array(CHUNK_FRAMES);
		this.wet = [new Float64Array(CHUNK_FRAMES), new Float64Array(CHUNK_FRAMES)];
		this.wetPrev = [new Float64Array(CHUNK_FRAMES), new Float64Array(CHUNK_FRAMES)];
	}

	isActive() {
		return this.targetEnabled || this.rampPos < RAMP_FRAMES || this.states[this.current].weight > 0;
	}

	beginRamp(incoming) {
		this.current = 1 - this.current;
		copyState(this.states[this.current], incoming);
		this.rampPos = 0;
	}

	setTarget(dx, dy, dz, enabled, instant) {
		if (!enabled) {
			if (this.targetEnabled) {
				const incoming = newState();
				copyState(incoming, this.states[this.current]);
				incoming.weight = 0;
				this.targetEnabled = false;
				this.beginRamp(incoming);
			}
			return;
		}
		if (!table) {
			return;
		}
		if (this.targetEnabled && this.targetQualityVersion === quality.version) {
			const d = this.targetDirection;
			if (Math.abs(dx - d[0]) <= DIRECTION_EPSILON && Math.abs(dy - d[1]) <= DIRECTION_EPSILON && Math.abs(dz - d[2]) <= DIRECTION_EPSILON) {
				return;
			}
		}
		const incoming = newState();
		loadState(incoming, dx, dy, dz, 1);
		const turningOn = !this.targetEnabled;
		this.targetEnabled = true;
		this.targetDirection = [dx, dy, dz];
		this.targetQualityVersion = quality.version;
		if (turningOn) {
			if (instant) {
				// A voice that has not played yet starts in its direction.
				copyState(this.states[this.current], incoming);
				this.rampPos = RAMP_FRAMES;
				return;
			}
			copyState(this.states[this.current], incoming);
			this.states[this.current].weight = 0;
		}
		this.beginRamp(incoming);
	}

	clearHistory() {
		this.ring.fill(0);
		this.history[0].fill(0);
		this.history[1].fill(0);
	}

	/**
	 * @param {!Float32Array} inLeft
	 * @param {!Float32Array} inRight
	 * @param {!Float32Array} outLeft
	 * @param {!Float32Array} outRight
	 * @param {number} frames
	 */
	process(inLeft, inRight, outLeft, outRight, frames) {
		if (!this.isActive()) {
			if (inLeft !== outLeft) {
				outLeft.set(inLeft.subarray(0, frames));
				outRight.set(inRight.subarray(0, frames));
			}
			this.stale = true;
			return;
		}
		if (this.stale) {
			this.clearHistory();
			this.stale = false;
		}
		const history = MAX_TAPS - 1;
		for (let done = 0; done < frames;) {
			const n = Math.min(CHUNK_FRAMES, frames - done);
			const dryL = this.dryLeft;
			const dryR = this.dryRight;
			for (let i = 0; i < n; i++) {
				dryL[i] = inLeft[done + i];
				dryR[i] = inRight[done + i];
				this.ring[(this.ringPos + i) & (DELAY_HISTORY - 1)] = 0.5 * (dryL[i] + dryR[i]);
			}
			const ramping = this.rampPos < RAMP_FRAMES;
			const cur = this.states[this.current];
			const prev = this.states[1 - this.current];

			for (let e = 0; e < 2; e++) {
				const x = this.delayed[e];
				x.set(this.history[e]);
				for (let i = 0; i < n; i++) {
					let d = cur.delay[e];
					if (ramping) {
						const t = Math.fround((this.rampPos + i) / RAMP_FRAMES);
						d = prev.delay[e] + (cur.delay[e] - prev.delay[e]) * t;
					}
					const whole = Math.floor(d);
					const frac = d - whole;
					const p = this.ringPos + i;
					const a = this.ring[(p - whole) & (DELAY_HISTORY - 1)];
					const b = this.ring[(p - whole - 1) & (DELAY_HISTORY - 1)];
					x[history + i] = a + (b - a) * frac;
				}
			}

			// The filtered signal of each ear (and, while a ramp runs, of the filters it comes from), then the mix.
			for (let e = 0; e < 2; e++) {
				fir(this.delayed[e], history, cur.taps[e], cur.tapCount, n, this.wet[e]);
				if (ramping) {
					fir(this.delayed[e], history, prev.taps[e], prev.tapCount, n, this.wetPrev[e]);
				}
			}
			const wetL = this.wet[0];
			const wetR = this.wet[1];
			const prevL = this.wetPrev[0];
			const prevR = this.wetPrev[1];
			for (let i = 0; i < n; i++) {
				let l = wetL[i];
				let r = wetR[i];
				let w = cur.weight;
				if (ramping) {
					const t = (this.rampPos + i) / RAMP_FRAMES;
					l = prevL[i] + (l - prevL[i]) * t;
					r = prevR[i] + (r - prevR[i]) * t;
					w = prev.weight + (cur.weight - prev.weight) * t;
				}
				outLeft[done + i] = dryL[i] + (l - dryL[i]) * w;
				outRight[done + i] = dryR[i] + (r - dryR[i]) * w;
			}

			for (let e = 0; e < 2; e++) {
				this.history[e].set(this.delayed[e].subarray(n, n + history));
			}
			this.ringPos += n;
			if (ramping) {
				this.rampPos += n;
				if (this.rampPos >= RAMP_FRAMES) {
					this.rampPos = RAMP_FRAMES;
				}
			}
			done += n;
		}
	}
}

/** Takes the table and the quality from the main thread. Every voice of this context reads them. */
class GodotHrtfTable extends AudioWorkletProcessor {
	constructor() {
		super();
		this.port.onmessage = (event) => {
			const m = event.data;
			if (m.table) {
				const t = m.table;
				const ringFirst = new Int32Array(t.ringAzimuths.length);
				let count = 0;
				for (let i = 0; i < ringFirst.length; i++) {
					ringFirst[i] = count;
					count += t.ringAzimuths[i];
				}
				table = {
					rate: t.rate,
					taps: t.taps,
					ringStep: t.ringStep,
					ringAzimuths: t.ringAzimuths,
					ringFirst,
					filters: t.filters,
					delays: t.delays,
				};
			}
			if (m.quality) {
				quality = { taps: m.quality.taps, interpolate: m.quality.interpolate, version: quality.version + 1 };
			}
			this.port.postMessage({ ack: m.id });
		};
	}

	process() {
		return true;
	}
}

class GodotHrtfVoice extends AudioWorkletProcessor {
	static get parameterDescriptors() {
		return [
			{ name: 'x', defaultValue: 0, automationRate: 'k-rate' },
			{ name: 'y', defaultValue: 0, automationRate: 'k-rate' },
			{ name: 'z', defaultValue: -1, automationRate: 'k-rate' },
			{ name: 'on', defaultValue: 0, minValue: 0, maxValue: 1, automationRate: 'k-rate' },
			// 1 for a playback that has not been heard yet: the voice then starts in its direction instead of fading in.
			{ name: 'instant', defaultValue: 0, minValue: 0, maxValue: 1, automationRate: 'k-rate' },
		];
	}

	constructor() {
		super();
		this.voice = new HrtfVoice();
		this.stopped = false;
		this.port.onmessage = (event) => {
			if (event.data.stop) {
				this.stopped = true;
			}
		};
		// The main thread keeps a few voices made ahead: a node is silent until its processor exists.
		this.port.postMessage({ ready: true });
	}

	process(inputs, outputs, parameters) {
		if (this.stopped) {
			return false;
		}
		const output = outputs[0];
		if (!output || output.length < 2) {
			return true;
		}
		const frames = output[0].length;
		const input = inputs[0];
		if (!input || input.length === 0) {
			output[0].fill(0);
			output[1].fill(0);
			return true;
		}
		const voice = this.voice;
		if (voice.rampPos >= RAMP_FRAMES) {
			voice.setTarget(parameters.x[0], parameters.y[0], parameters.z[0], parameters.on[0] >= 0.5, parameters.instant[0] >= 0.5);
		}
		voice.process(input[0], input.length > 1 ? input[1] : input[0], output[0], output[1], frames);
		return true;
	}
}

registerProcessor('godot-hrtf-table', GodotHrtfTable);
registerProcessor('godot-hrtf-voice', GodotHrtfVoice);
`;

	/** @enum {string} */
	const LoopMode = {
		DISABLED: 'disabled',
		FORWARD: 'forward',
		BACKWARD: 'backward',
		PINGPONG: 'pingpong',
	};
	/** @type {number} */
	const sampleRate = ctx.sampleRate;
	// AudioServer mixes in blocks of this many frames: it ramps a playback's volume across one block
	// (AudioServer::_mix_step_for_channel()), and fades a playback out over one block when it stops or pauses.
	const MIX_BLOCK_FRAMES = 512;
	const RAMP_TIME = MIX_BLOCK_FRAMES / sampleRate;
	/** Seconds of silence after the ending in the buffer of a stream that has one (see createStreamWithEnding()). */
	const ENDING_GAP = 0.1;
	/**
	 * A time to stop a source at that never comes: AudioScheduledSourceNode.stop() cannot be taken back, only moved. 92 days:
	 * Firefox throws a RangeError from 2^23 seconds on (97 days), which stopped the game.
	 */
	const NEVER = 8e6;
	const RAMP_TIME_CONSTANT = RAMP_TIME / 4; // setTargetAtTime() is within 2% of its target after 4 time constants.
	// A volume vector holds one gain per output channel, in Godot's order (L, R, C, LFE, RL, RR, SL, SR). That is
	// also the Web Audio order of the stereo, 5.1 and 7.1 layouts, the only ones GodotAudio.init() picks.
	const VOLUME_CHANNELS = 8;
	// Dynamic occlusion (servers/audio/audio_occlusion.h): the cutoff that means "nothing is muffled" is 20 kHz or
	// 0.45 of the mix rate, and no cutoff goes below 40 Hz.
	const OCCLUSION_OPEN_CUTOFF_HZ = 20000;
	const OCCLUSION_MIN_CUTOFF_HZ = 40;
	const OCCLUSION_LOW_SHELF_HZ = 500;
	// Early reflections (servers/audio/audio_reflections.h): the longest delay of a tap and how fast a delay follows.
	const REFLECTION_MAX_DELAY = 0.1;
	const REFLECTION_DELAY_TIME_CONSTANT = 0.05;
	/** @type {number} */
	const outputChannels = Math.min(ctx.destination.channelCount, VOLUME_CHANNELS);

	/**
	 * JS pair of a Godot AudioBus.
	 * @typedef {{
	 *   input: !GainNode,
	 *   output: !GainNode,
	 *   send: ?Object,
	 *   target: (?Object|undefined),
	 *   mute: boolean,
	 *   solo: boolean,
	 *   outputGain: number,
	 * }}
	 */
	var GodotBus; // eslint-disable-line no-var, no-unassigned-vars
	/**
	 * JS pair of a Godot AudioStream/AudioSample.
	 * @typedef {{
	 *   buffer: !AudioBuffer,
	 *   loopMode: LoopMode,
	 *   looping: boolean,
	 *   loopBegin: number,
	 *   loopEnd: number,
	 *   bufferLoopStart: number,
	 *   bufferLoopEnd: number,
	 *   base: number,
	 *   ending: number,
	 * }}
	 */
	var GodotStream; // eslint-disable-line no-var, no-unassigned-vars
	/**
	 * JS pair of a Godot AudioSamplePlayback.
	 * @typedef {{
	 *   retire: function(boolean): void,
	 *   pause: function(boolean): void,
	 *   setVolumes: function(!Int32Array, !Float32Array): void,
	 *   setPitchScale: function(number): void,
	 *   setHighshelf: function(number, number): void,
	 *   setHrtf: function(boolean, number, number, number, number=): void,
	 *   setOcclusion: function(number, number, number=, number=): void,
	 *   setReflections: function(number, !Float32Array, !Float32Array, number=): void,
	 *   setReverbSend: function(number, number=, number=, number=, number=): void,
	 *   refreshReverbSend: function(): void,
	 *   refreshHrtf: function(number=): void,
	 *   retryHrtf: function(): void,
	 *   getPlaybackPosition: function(): number,
	 * }}
	 */
	var GodotPlayback; // eslint-disable-line no-var, no-unassigned-vars

	/** @type {!Array<!GodotBus>} */
	const buses = [];
	/** @type {?GodotBus} The bus the reverb goes to, null for Master. */
	let reverbBus = null;
	/** @type {!Map<number, !GodotStream>} */
	const streams = new Map();
	/** @type {!Map<number, !GodotPlayback>} */
	const playbacks = new Map();
	/** @type {?function(number): void} */
	let finishedCallback = null;

	/** @param {?function(number): void} callback */
	function setFinishedCallback(callback) {
		finishedCallback = callback;
	}

	// HRTF panning of 3D sounds. The voices run in an AudioWorklet, which needs the table first: a playback keeps
	// what it was asked for and takes it as soon as the worklet has the table.
	/** @type {?Promise<void>} */
	let hrtfModule = null;
	/** @type {?AudioWorkletNode} */
	let hrtfLoader = null;
	let hrtfReady = false;
	let hrtfMessageId = 0;
	/** @type {?Object} What the worklet was last told: `taps` and `interpolate`, named in quotes (sendToHrtfLoader()). */
	let hrtfQuality = null;
	/** @type {!Map<number, function(): void>} */
	const hrtfAcks = new Map();
	// Voices made ahead: a worklet node is silent until its processor has been made on the worklet's thread, so a
	// playback takes one that says it is ready instead of making one and starting with a gap.
	const HRTF_POOL_SIZE = 8;
	/** @type {!Array<!AudioWorkletNode>} */
	const hrtfPool = [];
	/** @type {!Set<!AudioWorkletNode>} */
	const hrtfPoolReady = new Set();
	/** @type {?function(): void} */
	let hrtfPoolWaiter = null;

	/** @return {boolean} */
	function isHrtfSupported() {
		return typeof AudioWorkletNode !== 'undefined' && Boolean(ctx.audioWorklet)
			&& typeof Blob !== 'undefined' && typeof URL !== 'undefined' && typeof URL.createObjectURL === 'function';
	}
	/**
	 * Sends a message to the worklet's table holder and resolves when it has taken it. The worklet's code is text, which
	 * Closure does not rename: every field of a message to or from it is named in quotes.
	 * @param {!Object} message
	 * @return {!Promise<void>}
	 */
	function sendToHrtfLoader(message) {
		return new Promise((resolve) => {
			const id = ++hrtfMessageId;
			message['id'] = id;
			hrtfAcks.set(id, resolve);
			hrtfLoader.port.postMessage(message);
		});
	}
	/** @return {!Promise<void>} */
	function loadHrtfModule() {
		if (!hrtfModule) {
			const url = URL.createObjectURL(new Blob([HRTF_WORKLET_SOURCE], { type: 'text/javascript' }));
			hrtfModule = ctx.audioWorklet.addModule(url).then(() => {
				URL.revokeObjectURL(url);
				hrtfLoader = new AudioWorkletNode(ctx, 'godot-hrtf-table', { numberOfInputs: 0, numberOfOutputs: 1 });
				hrtfLoader.port.onmessage = (event) => {
					const ack = event.data['ack'];
					const resolve = hrtfAcks.get(ack);
					if (resolve) {
						hrtfAcks.delete(ack);
						resolve();
					}
				};
			});
		}
		return hrtfModule;
	}
	/** @return {!AudioWorkletNode} */
	function createHrtfVoice() {
		const node = new AudioWorkletNode(ctx, 'godot-hrtf-voice', {
			numberOfInputs: 1,
			numberOfOutputs: 1,
			outputChannelCount: [2],
			channelCount: 2,
			channelCountMode: 'explicit',
			channelInterpretation: 'speakers',
		});
		node.port.onmessage = (event) => {
			if (event.data['ready']) {
				hrtfPoolReady.add(node);
				if (hrtfPoolWaiter) {
					hrtfPoolWaiter();
					hrtfPoolWaiter = null;
				}
				// Playbacks that asked while none was ready.
				playbacks.forEach((playback) => playback.retryHrtf());
			}
		};
		return node;
	}
	function refillHrtfPool() {
		while (hrtfPool.length < HRTF_POOL_SIZE) {
			hrtfPool.push(createHrtfVoice());
		}
	}
	/**
	 * Gives the worklet the HRTF table AudioHRTFSet made for this context's sample rate.
	 * @param {{rate: number, taps: number, ringStep: number, ringAzimuths: !Int32Array, filters: !Float32Array, delays: !Float32Array}} table
	 *   Copies: the arrays are posted to the worklet as they are.
	 * @return {!Promise<void>} Resolves when voices can use it.
	 */
	function setHrtfTable(table) {
		if (!isHrtfSupported()) {
			return Promise.resolve();
		}
		return loadHrtfModule().then(() => {
			const quality = hrtfQuality;
			const message = {
				'table': {
					'rate': table.rate,
					'taps': table.taps,
					'ringStep': table.ringStep,
					'ringAzimuths': table.ringAzimuths,
					'filters': table.filters,
					'delays': table.delays,
				},
			};
			return sendToHrtfLoader(message).then(() => (quality ? sendToHrtfLoader({ 'quality': quality }) : undefined));
		}).then(() => new Promise((resolve) => {
			hrtfPoolWaiter = resolve;
			refillHrtfPool();
			if (hrtfPoolReady.size > 0) {
				hrtfPoolWaiter = null;
				resolve();
			}
		})).then(() => {
			hrtfReady = true;
			playbacks.forEach((playback) => playback.refreshHrtf());
		});
	}
	/**
	 * @param {number} taps The filter length AudioHRTFSet::get_quality_taps() gives at this context's rate.
	 * @param {boolean} interpolate
	 * @return {!Promise<void>}
	 */
	function setHrtfQuality(taps, interpolate) {
		hrtfQuality = { 'taps': taps, 'interpolate': interpolate };
		if (!hrtfLoader) {
			return Promise.resolve(); // Sent along with the table.
		}
		return sendToHrtfLoader({ 'quality': hrtfQuality });
	}
	/** @return {?AudioWorkletNode} A voice whose processor exists, or null. */
	function takeHrtfVoice() {
		const node = hrtfPool.find((n) => hrtfPoolReady.has(n));
		if (!node) {
			return null;
		}
		hrtfPool.splice(hrtfPool.indexOf(node), 1);
		hrtfPoolReady.delete(node);
		refillHrtfPool();
		return node;
	}
	/** @return {boolean} Whether voices can be made. */
	function isHrtfReady() {
		return hrtfReady;
	}

	/**
	 * @param {number} db
	 * @return {number}
	 */
	function dbToLinear(db) {
		return Math.exp(db * 0.11512925464970228420089957273422); // eslint-disable-line no-loss-of-precision
	}

	/** @return {!GodotBus} */
	function createBus() {
		const input = ctx.createGain(); // Bus volume.
		const output = ctx.createGain(); // Mute and solo.
		input.connect(output);
		return {
			input,
			output,
			send: null, // The bus this one sends to, null for Master.
			target: undefined, // The bus the output is connected to, null for the destination, undefined for nothing.
			mute: false,
			solo: false,
			volume: 1,
			outputGain: 1,
		};
	}
	/** @param {!GodotBus} bus */
	function clearBus(bus) {
		bus.input.disconnect();
		bus.output.disconnect();
	}
	/**
	 * @param {number} index
	 * @return {?GodotBus}
	 */
	function getBus(index) {
		return buses[index] ?? null;
	}

	/**
	 * What a bus lets through to the path-traced reverb, as AudioServer::_update_reverb_bus_gains(): the volume, mute and
	 * solo of the bus and of the buses it sends to, up to the first one the reverb itself goes through (its own apply to
	 * the wet signal there).
	 * @param {?GodotBus} from The sound's bus; Master when null or removed.
	 * @return {number}
	 */
	function getReverbBusGain(from) {
		/** @type {!Set<!GodotBus>} */
		const wet = new Set();
		for (let b = reverbBus && buses.includes(reverbBus) ? reverbBus : buses[0]; b; b = b.target) {
			wet.add(b);
		}
		let gain = 1;
		for (let b = from && buses.includes(from) ? from : buses[0]; b && !wet.has(b); b = b.target) {
			gain *= b.outputGain * b.volume;
		}
		return gain;
	}
	function refreshReverbSends() {
		playbacks.forEach((playback) => playback.refreshReverbSend());
	}
	/**
	 * Applies AudioServer::_mix_step()'s routing rules to the bus graph. A bus sends to Master when its target does
	 * not exist or is not before it (AudioServer mixes the buses from the last to the first). While any bus is soloed, the soloed buses and every bus down their send chains
	 * play and all others are silent, whether muted or not; otherwise the muted buses are silent.
	 */
	function updateRouting() {
		for (let i = 0; i < buses.length; i++) {
			const bus = buses[i];
			let target = null;
			if (i > 0) {
				const send = bus.send === null ? -1 : buses.indexOf(bus.send);
				target = send >= 0 && send < i ? bus.send : buses[0];
			}
			if (bus.target !== target) {
				if (bus.target !== undefined) {
					bus.output.disconnect();
				}
				bus.output.connect(target === null ? ctx.destination : target.input);
				bus.target = target;
			}
		}
		/** @type {!Set<!GodotBus>} */
		const soloed = new Set();
		for (const bus of buses) {
			if (!bus.solo) {
				continue;
			}
			for (let b = bus; b && !soloed.has(b); b = b.target) {
				soloed.add(b);
			}
		}
		for (const bus of buses) {
			let gain = bus.mute ? 0 : 1;
			if (soloed.size > 0) {
				gain = soloed.has(bus) ? 1 : 0;
			}
			if (bus.outputGain !== gain) {
				bus.outputGain = gain;
				bus.output.gain.value = gain;
			}
		}
		refreshReverbSends();
	}

	/** @param {number} count */
	function setBusCount(count) {
		buses.splice(count).forEach(clearBus);
		while (buses.length < count) {
			buses.push(createBus()); // New buses send to Master, like in AudioServer::set_bus_count().
		}
		updateRouting();
	}
	/** @param {number} index Already resolved by AudioServer::add_bus(): -1 appends. */
	function addBusAt(index) {
		const bus = createBus();
		if (index < 0 || index >= buses.length) {
			buses.push(bus);
		} else {
			buses.splice(index, 0, bus);
		}
		updateRouting();
	}
	/**
	 * Same as AudioServer::move_bus().
	 * @param {number} fromIndex
	 * @param {number} toIndex
	 */
	function moveBus(fromIndex, toIndex) {
		const bus = getBus(fromIndex);
		if (!bus || fromIndex === toIndex) {
			return;
		}
		buses.splice(fromIndex, 1);
		if (toIndex < 0) {
			buses.push(bus);
		} else if (toIndex < fromIndex) {
			buses.splice(toIndex, 0, bus);
		} else {
			buses.splice(toIndex - 1, 0, bus);
		}
		updateRouting();
	}
	/** @param {number} index */
	function removeBus(index) {
		const bus = getBus(index);
		if (!bus) {
			return;
		}
		buses.splice(index, 1);
		clearBus(bus);
		updateRouting(); // Buses that sent to it now send to Master.
	}
	/**
	 * @param {number} index
	 * @param {number} sendIndex -1 for Master.
	 */
	function setBusSend(index, sendIndex) {
		const bus = getBus(index);
		if (!bus) {
			return;
		}
		bus.send = getBus(sendIndex);
		updateRouting();
	}
	/**
	 * @param {number} index
	 * @param {number} db
	 */
	function setBusVolumeDb(index, db) {
		const bus = getBus(index);
		const linear = dbToLinear(db);
		if (bus && !Number.isNaN(linear)) {
			bus.input.gain.value = linear; // AudioServer applies bus volumes per block, without a ramp.
			bus.volume = linear;
			refreshReverbSends();
		}
	}
	/**
	 * @param {number} index
	 * @param {boolean} enable
	 */
	function setBusMute(index, enable) {
		const bus = getBus(index);
		if (bus) {
			bus.mute = enable;
			updateRouting();
		}
	}
	/**
	 * @param {number} index
	 * @param {boolean} enable
	 */
	function setBusSolo(index, enable) {
		const bus = getBus(index);
		if (bus) {
			bus.solo = enable;
			updateRouting();
		}
	}

	/**
	 * A stream with an ending after its loop. The buffer holds the ending first, then silence, then the stream up to the
	 * loop's end, then the crossfade that a pass of the loop starts with:
	 *
	 *     | ending | gap | 0 ... begin ... end | crossfade |
	 *                    base
	 *
	 * Looping goes from the crossfade's end back to begin + its length. Leaving the loop moves the loop points so that the
	 * loop's end goes to the start of the buffer, which is the ending, exact to the sample and with one copy of the audio.
	 * @param {number} streamId
	 * @param {!Float32Array} left
	 * @param {!Float32Array} right
	 * @param {boolean} looping
	 * @param {number} begin
	 * @param {number} end
	 * @param {number} loopFade
	 */
	function createStreamWithEnding(streamId, left, right, looping, begin, end, loopFade) {
		const frames = left.length;
		const fade = Math.min(loopFade, end - begin);
		const ending = frames - end;
		const base = ending + Math.ceil(ENDING_GAP * sampleRate);
		const buffer = ctx.createBuffer(2, base + end + fade, sampleRate);
		[left, right].forEach((src, ch) => {
			const data = buffer.getChannelData(ch);
			data.set(src.subarray(end));
			data.set(src.subarray(0, end), base);
			for (let i = 0; i < fade; i++) {
				const out = (fade - i) / fade;
				const tail = end + i < frames ? src[end + i] : 0;
				data[base + end + i] = src[begin + i] * (1 - out) + tail * out;
			}
		});
		streams.set(streamId, {
			buffer,
			loopMode: LoopMode.FORWARD,
			looping,
			loopBegin: begin,
			loopEnd: end,
			bufferLoopStart: base + begin + fade,
			bufferLoopEnd: base + end + fade,
			base,
			ending,
		});
	}
	/**
	 * Creates the AudioBuffer of a sample. Every playback of the stream shares it.
	 * @param {number} streamId
	 * @param {!Float32Array} left
	 * @param {!Float32Array} right
	 * @param {LoopMode} loopMode
	 * @param {number} loopBegin In frames at the context's sample rate.
	 * @param {number} loopEnd In frames at the context's sample rate, 0 for the end of the stream.
	 * @param {number=} loopFade In frames: what follows loopEnd fades into loopBegin over them, and a playback can leave
	 *     the loop and play the rest (loop_end of AudioStreamOggVorbis and AudioStreamMP3). 0 for a plain loop.
	 */
	function createStream(streamId, left, right, loopMode, loopBegin, loopEnd, loopFade = 0) {
		const frames = left.length;
		const end = loopEnd > 0 ? Math.min(loopEnd, frames) : frames;
		const begin = Math.min(Math.max(loopBegin, 0), end);
		if (loopFade > 0 && end < frames && end > begin) {
			createStreamWithEnding(streamId, left, right, loopMode !== LoopMode.DISABLED, begin, end, loopFade);
			return;
		}
		const looping = loopMode !== LoopMode.DISABLED && end > begin;
		// AudioStreamPlaybackWAV plays a ping-pong loop forward to loop_end, mirrors back down to loop_begin and so on
		// (..., end - 1, end, end - 1, ..., begin + 1, begin, begin + 1, ...), and a backward loop from its start
		// position down to loop_begin, then from loop_end - 1 down to loop_begin over and over. Lay both out in a
		// buffer that loops forward: ping-pong unrolled, backward reversed whole.
		let length = frames;
		let bufferLoopStart = begin;
		let bufferLoopEnd = end;
		if (looping && loopMode === LoopMode.PINGPONG) {
			length = end + (end - begin);
			bufferLoopEnd = length;
		} else if (looping && loopMode === LoopMode.BACKWARD) {
			bufferLoopStart = frames - end;
			bufferLoopEnd = frames - begin;
		}
		const buffer = ctx.createBuffer(2, Math.max(length, 1), sampleRate);
		// Writing through getChannelData() also accepts views of a SharedArrayBuffer heap, which copyToChannel() does not.
		[left, right].forEach((src, ch) => {
			const data = buffer.getChannelData(ch);
			if (looping && loopMode === LoopMode.PINGPONG) {
				data.set(src.subarray(0, end));
				for (let i = 0; i < end - begin; i++) {
					data[end + i] = src[Math.min(end - i, frames - 1)];
				}
			} else if (looping && loopMode === LoopMode.BACKWARD) {
				for (let i = 0; i < frames; i++) {
					data[i] = src[frames - 1 - i];
				}
			} else {
				data.set(src);
			}
		});
		streams.set(streamId, {
			buffer,
			loopMode: looping ? loopMode : LoopMode.DISABLED,
			looping,
			loopBegin: begin,
			loopEnd: end,
			bufferLoopStart,
			bufferLoopEnd,
			base: 0,
			ending: 0,
		});
	}
	/**
	 * @param {number} id
	 * @return {?GodotStream}
	 */
	function getStream(id) {
		return streams.get(id) ?? null;
	}
	/** @param {number} id */
	function removeStream(id) {
		streams.delete(id); // Playbacks still using the buffer keep it alive.
	}

	/**
	 * @param {!GodotStream} stream
	 * @param {number} position In frames, may be past the buffer's loop end.
	 * @return {number}
	 */
	function wrapBufferPosition(stream, position) {
		if (position < stream.bufferLoopEnd) {
			return position;
		}
		const start = stream.bufferLoopStart;
		return start + ((position - start) % (stream.bufferLoopEnd - start));
	}
	/**
	 * Maps a stream position (what AudioStreamPlaybackWAV seeks to) to the position in the stream's buffer.
	 * @param {!GodotStream} stream
	 * @param {number} position In frames.
	 * @return {number}
	 */
	function streamToBufferPosition(stream, position) {
		const begin = stream.loopBegin;
		const end = stream.loopEnd;
		if (stream.loopMode === LoopMode.BACKWARD) {
			// Played backward from the start position; below loop_begin it wraps to loop_end.
			const last = stream.buffer.length - 1;
			let pos = Math.min(position, last);
			while (pos < begin) {
				pos = end - (begin - pos);
			}
			return last - pos;
		}
		if (stream.base > 0) {
			return position < end ? stream.base + position : Math.min(position - end, stream.ending);
		}
		return stream.looping ? wrapBufferPosition(stream, position) : position;
	}
	/**
	 * Maps a position in the stream's buffer back to the stream position AudioStreamPlaybackWAV would report.
	 * @param {!GodotStream} stream
	 * @param {number} position In frames, inside the buffer.
	 * @return {number}
	 */
	function bufferToStreamPosition(stream, position) {
		const end = stream.loopEnd;
		if (stream.base > 0) {
			if (position < stream.base) {
				return end + Math.min(position, stream.ending);
			}
			const frames = position - stream.base;
			return frames < end ? frames : stream.loopBegin + (frames - end);
		}
		if (stream.loopMode === LoopMode.PINGPONG && position >= end) {
			return Math.max(2 * end - position, 0);
		} else if (stream.loopMode === LoopMode.BACKWARD) {
			return Math.max(stream.buffer.length - 1 - position, 0);
		}
		return position;
	}

	// Path-traced reverb (servers/audio/audio_reverb.h). Every playback that sends makes a mono mix of itself (a GainNode that
	// downmixes to one channel) into the input of a zone: zone 0 is the room the listener is in, and a sound that cannot see
	// the listener is in a zone of its own, whose impulse response was traced from where that sound is. A zone's input feeds a
	// ConvolverNode with that zone's impulse response, and the results of all the zones go to the reverb bus (Master by
	// default). A new impulse response gets a convolver of its own that fades in over REVERB_FADE_TIME while the old one fades
	// out, and one that arrives during a fade waits for it, as in AudioReverbConvolver. A ConvolverNode that is made at that
	// moment starts with no history, as the engine's does.
	const REVERB_FADE_TIME = 0.5;
	const REVERB_ZONES = 4;
	/** @typedef {{convolver: !ConvolverNode, fade: !GainNode, end: number}} ReverbSlot */
	/** @typedef {{input: !GainNode, current: ?ReverbSlot, outgoing: ?ReverbSlot, pending: ?{rate: number, left: !Float32Array, right: !Float32Array}}} ReverbZone */
	/** @type {!Array<?ReverbZone>} */
	const reverbZones = [];
	/** @type {?GainNode} */
	let reverbOutput = null;
	let reverbLevel = 1;
	let reverbTimer = 0;

	/** Connects the reverb's output to its bus's input, Master's when the bus is gone (as the engine's mixer does). */
	function connectReverbOutput() {
		if (!reverbOutput) {
			return;
		}
		reverbOutput.disconnect(); // Its one output: the bus it went to before.
		const bus = reverbBus && buses.includes(reverbBus) ? reverbBus : buses[0];
		reverbOutput.connect(bus ? bus.input : ctx.destination);
	}
	function ensureReverb() {
		if (reverbOutput) {
			return;
		}
		reverbOutput = ctx.createGain();
		reverbOutput.gain.value = reverbLevel;
		connectReverbOutput();
	}
	/**
	 * @param {number} zone
	 * @return {!ReverbZone}
	 */
	function ensureReverbZone(zone) {
		ensureReverb();
		let state = reverbZones[zone];
		if (!state) {
			const input = ctx.createGain();
			input.channelCount = 1;
			input.channelCountMode = 'explicit';
			input.channelInterpretation = 'speakers';
			state = { input, current: null, outgoing: null, pending: null };
			reverbZones[zone] = state;
		}
		return state;
	}
	/**
	 * AudioServer says which bus the wet signal goes to, again whenever the buses change (an index moves when a bus is
	 * added or removed, and a name can stop or start matching one).
	 * @param {number} index 0 is Master.
	 */
	function setReverbBus(index) {
		reverbBus = index > 0 ? getBus(index) : null;
		connectReverbOutput();
		refreshReverbSends();
	}
	/**
	 * @param {!ReverbZone} state
	 * @param {!ReverbSlot} slot
	 */
	function dropReverbSlot(state, slot) {
		state.input.disconnect(slot.convolver);
		slot.convolver.disconnect();
		slot.fade.disconnect();
	}
	/**
	 * Starts the pending impulse response of a zone if no fade is running there, and retires a convolver that has faded out.
	 * @param {!ReverbZone} state
	 * @param {number} now
	 */
	function reverbZoneHousekeeping(state, now) {
		if (state.outgoing && now >= state.outgoing.end) {
			dropReverbSlot(state, state.outgoing);
			state.outgoing = null;
		}
		if (state.pending && !state.outgoing && (!state.current || now >= state.current.end)) {
			const impulse = state.pending;
			state.pending = null;
			const buffer = ctx.createBuffer(2, impulse.left.length, impulse.rate);
			buffer.copyToChannel(impulse.left, 0);
			buffer.copyToChannel(impulse.right, 1);
			const convolver = ctx.createConvolver();
			convolver.normalize = false; // Before the buffer: the engine's convolution is not scaled.
			convolver.buffer = buffer;
			const fade = ctx.createGain();
			fade.gain.setValueAtTime(0, now);
			fade.gain.linearRampToValueAtTime(1, now + REVERB_FADE_TIME);
			state.input.connect(convolver);
			convolver.connect(fade);
			fade.connect(reverbOutput);
			if (state.current) {
				state.current.fade.gain.setValueAtTime(1, now);
				state.current.fade.gain.linearRampToValueAtTime(0, now + REVERB_FADE_TIME);
				state.outgoing = { convolver: state.current.convolver, fade: state.current.fade, end: now + REVERB_FADE_TIME };
			}
			state.current = { convolver, fade, end: now + REVERB_FADE_TIME };
		}
	}
	/**
	 * Starts the pending impulse responses if no fade is running, and retires the convolvers that have faded out.
	 * @param {number=} p_now Context time, now by default (tests drive it).
	 */
	function reverbHousekeeping(p_now) {
		if (!reverbOutput) {
			return;
		}
		const now = p_now ?? ctx.currentTime;
		let wake = -1;
		for (const state of reverbZones) {
			if (!state) {
				continue;
			}
			reverbZoneHousekeeping(state, now);
			if (state.pending || state.outgoing) {
				let end = now;
				if (state.outgoing) {
					end = state.outgoing.end;
				} else if (state.current) {
					end = state.current.end;
				}
				wake = wake < 0 ? end : Math.min(wake, end);
			}
		}
		// Real contexts look again when the fade has ended; an offline one is driven by the caller.
		if (wake >= 0 && !reverbTimer && typeof ctx.startRendering !== 'function') {
			reverbTimer = setTimeout(() => {
				reverbTimer = 0;
				if (ctx) {
					reverbHousekeeping();
				}
			}, Math.max(0, wake - now) * 1000 + 30);
		}
	}
	/**
	 * The impulse response of a reverb zone (the engine's, at the mix rate).
	 * @param {number} rate
	 * @param {!Float32Array} left
	 * @param {!Float32Array} right
	 * @param {number=} when Context time, now by default.
	 * @param {number=} zone 0 is the room the listener is in.
	 */
	function setReverbImpulse(rate, left, right, when, zone = 0) {
		if (!(zone >= 0 && zone < REVERB_ZONES)) {
			return;
		}
		ensureReverbZone(zone).pending = { rate, left, right };
		reverbHousekeeping(when);
	}
	/** @param {number} level Linear. */
	function setReverbLevel(level) {
		reverbLevel = level;
		if (reverbOutput) {
			reverbOutput.gain.value = level;
		}
	}

	/**
	 * Routes a playback to one bus, with one gain per output channel.
	 * @param {!GodotBus} bus
	 * @param {!AudioNode} from
	 */
	function createMixer(bus, from) {
		const splitter = ctx.createChannelSplitter(2);
		const merger = ctx.createChannelMerger(outputChannels);
		/** @type {!Array<!GainNode>} */
		const gains = [];
		// The last gain written per channel. Volumes only reach JS when they change, but a mixer only ramps the
		// channels that did.
		const written = new Float32Array(outputChannels);
		for (let ch = 0; ch < outputChannels; ch++) {
			const gain = ctx.createGain();
			gain.gain.value = 0;
			splitter.connect(gain, ch % 2);
			gain.connect(merger, 0, ch);
			gains.push(gain);
		}
		merger.connect(bus.input);
		from.connect(splitter);
		let active = false;
		return {
			/**
			 * @param {!Float32Array} volumes
			 * @param {number} offset
			 */
			setVolume(volumes, offset) {
				const now = ctx.currentTime;
				let audible = false;
				for (let ch = 0; ch < outputChannels; ch++) {
					const value = volumes[offset + ch];
					audible ||= value !== 0;
					if (written[ch] === value) {
						continue;
					}
					written[ch] = value;
					if (active) {
						gains[ch].gain.setTargetAtTime(value, now, RAMP_TIME_CONSTANT);
					} else {
						// A playback starts on a bus at full volume. 2D and 3D players start silent and get their
						// volumes on the next frame, which counts as the start.
						gains[ch].gain.value = value;
					}
				}
				active ||= audible;
			},
			/** Fades out of the bus, as when AudioServer stops mixing a playback to a bus. */
			fadeOut() {
				if (!active) {
					return;
				}
				const now = ctx.currentTime;
				for (let ch = 0; ch < outputChannels; ch++) {
					written[ch] = 0;
					gains[ch].gain.setTargetAtTime(0, now, RAMP_TIME_CONSTANT);
				}
				active = false;
			},
			/** Makes the first volumes fade in instead of applying at once. */
			fadeInFromSilence() {
				active = true;
			},
			/** @param {!AudioNode} newFrom */
			reconnect(newFrom) {
				newFrom.connect(splitter);
			},
			clear() {
				splitter.disconnect();
				gains.forEach((gain) => gain.disconnect());
				merger.disconnect();
			},
		};
	}

	/**
	 * @param {number} playbackId
	 * @param {number} streamId
	 * @param {number} pitchScale
	 * @return {?GodotPlayback}
	 */
	function createPlayback(playbackId, streamId, pitchScale) {
		const stream = getStream(streamId);
		if (!stream) {
			return null;
		}
		const source = ctx.createBufferSource();
		source.buffer = stream.buffer;
		let looping = stream.looping;
		/** Tells the source where to loop, or, for a stream with an ending, how to get to that ending. */
		function applyLoopPoints() {
			const leaving = stream.base > 0 && !looping;
			source.loop = looping || leaving;
			source.loopStart = leaving ? 0 : stream.bufferLoopStart / sampleRate;
			source.loopEnd = (leaving ? stream.base + stream.loopEnd : stream.bufferLoopEnd) / sampleRate;
		}
		applyLoopPoints();
		const fader = ctx.createGain();
		source.connect(fader);
		/** @type {?BiquadFilterNode} */
		let filter = null;
		// Dynamic occlusion: a low-pass and a gain after the fader, made when the engine first asks for them.
		/** @type {?BiquadFilterNode} */
		let occlusionFilter = null;
		/** @type {?GainNode} */
		let occlusionGain = null;
		// The low shelf ahead of the low-pass, made when the bass is first asked to differ from the rest.
		let occlusionShelf = null;
		// Path-traced reverb: a mono send of what the highshelf filter or the mixers would listen to (before the 3D
		// attenuation filter and the volumes), made when the engine first asks for one.
		/** @type {!Array<?GainNode>} One per reverb zone (0 is the listener's room), made when the engine first sends to it. */
		const reverbSends = [];
		// What the engine last asked for, and what the sound's bus lets through of it.
		const reverbWanted = { send: 0, zone: 0, listenerSend: 0 };
		/** @type {?GodotBus} */
		let reverbSource = null;
		let reverbBusGain = 1;
		// Early reflections: a mono mix of the fader (before occlusion, which is the straight line's alone), and for
		// each tap a delay and a mixer into the sound's bus, made when the engine first asks for one.
		/** @type {?GainNode} */
		let reflectionInput = null;
		/** @type {!Array<?{delay: !DelayNode, spread: !GainNode, mixer: !Object, bus: !GodotBus, audible: boolean}>} */
		const reflections = [];
		/** @type {!AudioNode} What the highshelf filter or the mixers listen to. */
		let head = fader;
		/** @type {!AudioNode} */
		let tail = fader; // What the mixers listen to.
		/** @type {!Map<!GodotBus, !Object>} */
		const mixers = new Map();

		let paused = false;
		let retired = false;
		let scale = pitchScale;
		// The position is (time - anchorTime) * rate frames after anchorFrames, in the buffer.
		let anchorTime = 0;
		let anchorFrames = 0;
		let rate = 0;
		/**
		 * @param {number} time
		 * @return {number}
		 */
		function framesAt(time) {
			const frames = anchorFrames + (Math.max(time - anchorTime, 0) * sampleRate * rate);
			if (stream.base > 0) {
				if (anchorFrames < stream.base) {
					return Math.min(frames, stream.ending);
				}
				const end = stream.base + stream.loopEnd;
				if (!looping) {
					return frames < end ? frames : Math.min(frames - end, stream.ending);
				}
			}
			return looping ? wrapBufferPosition(stream, frames) : frames;
		}
		/**
		 * The ending of a stream that has one is followed by silence and then by the rest of the buffer: stop in the silence.
		 * @param {number} time
		 */
		function scheduleEnd(time) {
			if (stream.base === 0) {
				return;
			}
			const frames = framesAt(time);
			const inEnding = frames < stream.base;
			if (rate === 0 || (looping && !inEnding)) {
				source.stop(NEVER);
				return;
			}
			const left = (inEnding ? 0 : stream.base + stream.loopEnd - frames) + stream.ending - (inEnding ? frames : 0);
			source.stop(time + (left / (sampleRate * rate)) + (ENDING_GAP / 2 / Math.max(rate, 1)));
		}
		/** @type {?number} */
		let loopingTimer = null;
		/** @type {?boolean} */
		let loopingWanted = null;
		/** Applies loopingWanted, now or once the playback is out of a crossfade, which has the next pass in it already. */
		function applyLooping() {
			loopingTimer = null;
			if (loopingWanted === null || retired || paused) {
				return;
			}
			const now = ctx.currentTime;
			const frames = framesAt(now);
			if (stream.base > 0) {
				if (frames < stream.base) {
					loopingWanted = null; // In the ending, which plays to the end either way.
					return;
				}
				// The position is an estimate: the audio thread can be a few blocks away from it.
				const margin = Math.min(0.02 * sampleRate * rate, (stream.loopEnd - stream.loopBegin) / 4);
				if (!looping && frames >= stream.base + stream.loopEnd - margin) {
					loopingWanted = null; // Too late, it is about to play the ending or has begun to.
					return;
				}
				const past = frames - stream.bufferLoopStart;
				if (looping && !loopingWanted && (frames >= stream.base + stream.loopEnd - margin || (past >= 0 && past < margin))) {
					loopingTimer = setTimeout(applyLooping, 10);
					return;
				}
			}
			anchorFrames = frames;
			anchorTime = now;
			looping = loopingWanted;
			loopingWanted = null;
			applyLoopPoints();
			scheduleEnd(now);
		}
		/**
		 * The "looping" parameter of a playback: leave the loop and play the rest, or loop after all.
		 * @param {boolean} enable
		 */
		function setLooping(enable) {
			if (retired || stream.loopMode === LoopMode.PINGPONG || stream.loopMode === LoopMode.BACKWARD) {
				return;
			}
			loopingWanted = enable === looping ? null : enable;
			if (loopingTimer === null) {
				applyLooping();
			}
		}
		/**
		 * @param {number} newRate
		 * @param {number} time
		 */
		function setRate(newRate, time) {
			anchorFrames = framesAt(time);
			anchorTime = time;
			rate = newRate;
		}

		/** @type {?AudioWorkletNode} */
		let hrtfNode = null;
		/** @type {?number} When the playback first had a non-zero volume, in context time. */
		let audibleSince = null;
		// What the engine last asked for, kept until the worklet has the table.
		const hrtfWanted = { enabled: false, x: 0, y: 0, z: -1 };

		function teardown() {
			source.disconnect();
			if (hrtfNode) {
				hrtfNode.disconnect();
				hrtfNode.port.postMessage({ 'stop': true });
				hrtfNode = null;
			}
			fader.disconnect();
			reverbSends.forEach((node) => node?.disconnect());
			if (occlusionFilter) {
				occlusionFilter.disconnect();
				occlusionGain.disconnect();
				if (occlusionShelf) {
					occlusionShelf.disconnect();
				}
			}
			if (filter) {
				filter.disconnect();
			}
			if (reflectionInput) {
				reflectionInput.disconnect();
				reflections.forEach((state) => {
					state.delay.disconnect();
					state.spread.disconnect();
					state.mixer.clear();
				});
			}
			mixers.forEach((mixer) => mixer.clear());
			mixers.clear();
		}
		/**
		 * Stops the playback for good.
		 * @param {boolean} fade Fade out over one mix block, like AudioServer::stop_playback_stream().
		 */
		function retire(fade) {
			if (retired) {
				return;
			}
			retired = true;
			if (loopingTimer !== null) {
				clearTimeout(loopingTimer);
				loopingTimer = null;
			}
			if (fade && !paused) {
				const now = ctx.currentTime;
				fader.gain.setTargetAtTime(0, now, RAMP_TIME_CONSTANT);
				source.onended = teardown;
				source.stop(now + RAMP_TIME);
			} else {
				source.onended = null;
				source.stop();
				teardown();
			}
		}
		/** @param {number} position In seconds, in the stream. */
		/**
		 * @param {number} position In seconds.
		 * @param {boolean=} startPaused Held silent at that position until unpaused, as AudioServer starts a playback
		 *     in the PAUSED state when its player cannot process: no fade, nothing heard.
		 */
		function start(position, startPaused = false) {
			const frames = streamToBufferPosition(stream, position * sampleRate);
			paused = startPaused;
			if (startPaused) {
				fader.gain.value = 0;
			}
			rate = startPaused ? 0 : scale;
			source.playbackRate.value = rate;
			if (stream.base > 0 && frames < stream.base) {
				source.loop = false; // Starts in the ending.
			}
			source.start(0, frames / sampleRate);
			anchorTime = ctx.currentTime;
			anchorFrames = frames;
			scheduleEnd(anchorTime);
		}
		/** @param {number} newScale */
		function setPitchScale(newScale) {
			if (scale === newScale) {
				return;
			}
			scale = newScale;
			if (paused || retired) {
				return;
			}
			setRate(scale, ctx.currentTime);
			source.playbackRate.value = scale;
			scheduleEnd(anchorTime);
		}
		/** @param {boolean} enable */
		function pause(enable) {
			if (paused === enable || retired) {
				return;
			}
			paused = enable;
			const now = ctx.currentTime;
			if (enable) {
				// Fade out over one block, then hold the source in place (AudioServer's FADE_OUT_TO_PAUSE).
				fader.gain.setTargetAtTime(0, now, RAMP_TIME_CONSTANT);
				source.playbackRate.setValueAtTime(0, now + RAMP_TIME);
				setRate(rate, now);
				setRate(0, now + RAMP_TIME);
				scheduleEnd(now);
			} else {
				source.playbackRate.cancelScheduledValues(now);
				source.playbackRate.value = scale;
				fader.gain.setTargetAtTime(1, now, RAMP_TIME_CONSTANT);
				anchorFrames = framesAt(now);
				anchorTime = now;
				rate = scale;
				scheduleEnd(now);
				if (loopingTimer === null) {
					applyLooping();
				}
			}
		}
		/**
		 * @param {!Int32Array} busIndexes
		 * @param {!Float32Array} volumes VOLUME_CHANNELS per bus. Not kept.
		 */
		function setVolumes(busIndexes, volumes) {
			if (retired) {
				return;
			}
			/** @type {!Set<!GodotBus>} */
			const wanted = new Set();
			for (let i = 0; i < busIndexes.length; i++) {
				const bus = getBus(busIndexes[i]);
				if (!bus || wanted.has(bus)) {
					continue;
				}
				wanted.add(bus);
				let mixer = mixers.get(bus);
				if (!mixer) {
					mixer = createMixer(bus, tail);
					mixers.set(bus, mixer);
				}
				mixer.setVolume(volumes, i * VOLUME_CHANNELS);
				if (audibleSince === null) {
					for (let ch = 0; ch < outputChannels; ch++) {
						if (volumes[i * VOLUME_CHANNELS + ch] !== 0) {
							audibleSince = ctx.currentTime;
							break;
						}
					}
				}
			}
			// A bus the playback no longer mixes to fades out; its mixer stays, silent, should it come back.
			mixers.forEach((mixer, bus) => {
				if (!wanted.has(bus)) {
					mixer.fadeOut();
				}
			});
		}
		/**
		 * The 3D attenuation filter of AudioServer::_mix_step_for_channel().
		 * @param {number} gain Linear; 0 for no filter.
		 * @param {number} cutoffHz
		 */
		function setHighshelf(gain, cutoffHz) {
			if (retired) {
				return;
			}
			// AudioFilterSW's high shelf uses the gain where the RBJ cookbook, and so BiquadFilterNode, use
			// A = 10^(dB / 40). Its transition is a little steeper (Q = 1 where BiquadFilterNode uses S = 1).
			const db = gain > 0 ? 40 * Math.log10(Math.max(gain, 0.001)) : 0;
			if (!filter) {
				if (gain === 0) {
					return;
				}
				filter = ctx.createBiquadFilter();
				filter.type = 'highshelf';
				filter.frequency.value = cutoffHz;
				filter.gain.value = db;
				head.disconnect();
				head.connect(filter);
				reverbSends.forEach((node) => node && head.connect(node));
				mixers.forEach((mixer) => mixer.reconnect(filter));
				tail = filter;
				return;
			}
			const now = ctx.currentTime;
			filter.frequency.setTargetAtTime(cutoffHz, now, RAMP_TIME_CONSTANT);
			filter.gain.setTargetAtTime(db, now, RAMP_TIME_CONSTANT);
		}
		/** Puts the reflections' input back on the fader, whose connections occlusion redoes. */
		function connectReflections() {
			if (reflectionInput) {
				fader.connect(reflectionInput);
			}
		}
		/**
		 * Dynamic occlusion: the gain and low-pass cutoff the engine's tracer measured (AudioOcclusionFilter does the
		 * same for Stream playback). Both approach the new values over about a mix block, like the volumes. A cutoff
		 * of 0 takes the playback out of occlusion: the filter stays, settled at open and gain 1, as it does natively.
		 * @param {number} gain Linear.
		 * @param {number} cutoffHz
		 * @param {number=} when Context time the change counts from, now by default (tests schedule ahead).
		 * @param {number=} lowGain What the band below 500 Hz keeps relative to the rest, 1 by default.
		 */
		function setOcclusion(gain, cutoffHz, when, lowGain = 1) {
			if (retired) {
				return;
			}
			const open = Math.min(OCCLUSION_OPEN_CUTOFF_HZ, 0.45 * sampleRate);
			const wants = cutoffHz > 0;
			const targetCutoff = wants ? Math.min(Math.max(cutoffHz, OCCLUSION_MIN_CUTOFF_HZ), open) : open;
			const targetGain = wants ? gain : 1;
			const now = when ?? ctx.currentTime;
			// A BiquadFilterNode's gain is in dB, and approaches its target in dB, as the native shelf does.
			const shelfDb = wants && lowGain !== 1 ? 20 * Math.log10(lowGain) : 0;
			const makeShelf = (db) => {
				occlusionShelf = ctx.createBiquadFilter();
				occlusionShelf.type = 'lowshelf';
				occlusionShelf.frequency.value = OCCLUSION_LOW_SHELF_HZ;
				occlusionShelf.gain.value = db;
				fader.disconnect();
				fader.connect(occlusionShelf);
				occlusionShelf.connect(occlusionFilter);
				connectReflections();
			};
			if (!occlusionFilter) {
				if (!wants) {
					return;
				}
				// BiquadFilterNode's Q is in dB. Blink clamps a lowpass's below 0 (a Butterworth) and the spec's formula
				// makes -3.01 dB one too, so this is Q = 1/sqrt(2) in every browser.
				occlusionFilter = ctx.createBiquadFilter();
				occlusionFilter.type = 'lowpass';
				occlusionFilter.Q.value = -3.010299956639812;
				occlusionFilter.frequency.value = targetCutoff;
				occlusionGain = ctx.createGain();
				occlusionGain.gain.value = targetGain;
				if (shelfDb !== 0) {
					makeShelf(shelfDb);
				} else {
					fader.disconnect();
					fader.connect(occlusionFilter);
					connectReflections();
				}
				occlusionFilter.connect(occlusionGain);
				head = occlusionGain;
				reverbSends.forEach((node) => node && occlusionGain.connect(node));
				if (filter) {
					occlusionGain.connect(filter);
				} else {
					mixers.forEach((mixer) => mixer.reconnect(occlusionGain));
					tail = occlusionGain;
				}
				return;
			}
			if (!occlusionShelf && shelfDb !== 0) {
				makeShelf(0);
			}
			if (occlusionShelf) {
				occlusionShelf.gain.setTargetAtTime(shelfDb, now, RAMP_TIME_CONSTANT);
			}
			occlusionFilter.frequency.setTargetAtTime(targetCutoff, now, RAMP_TIME_CONSTANT);
			occlusionGain.gain.setTargetAtTime(targetGain, now, RAMP_TIME_CONSTANT);
		}
		/**
		 * The early reflections of this sound, as AudioReflectionDelayLine mixes them for Stream playback: a delay and a
		 * volume on each channel of the bus for each tap. A tap that was silent starts at its delay and fades in; one that
		 * was heard moves to its delay (a little Doppler).
		 * @param {number} busIndex
		 * @param {!Float32Array} delays Seconds, one per tap. Not kept.
		 * @param {!Float32Array} volumes VOLUME_CHANNELS per tap. Not kept.
		 * @param {number=} when Context time the change counts from, now by default (tests schedule ahead).
		 */
		function setReflections(busIndex, delays, volumes, when) {
			const bus = getBus(busIndex);
			if (retired || !bus) {
				return;
			}
			const now = when ?? ctx.currentTime;
			for (let tap = 0; tap < delays.length; tap++) {
				let audible = false;
				for (let ch = 0; ch < outputChannels; ch++) {
					audible ||= volumes[tap * VOLUME_CHANNELS + ch] !== 0;
				}
				let state = reflections[tap];
				if (!state && !audible) {
					continue;
				}
				const seconds = Math.min(Math.max(delays[tap], 0), REFLECTION_MAX_DELAY);
				if (!state) {
					if (!reflectionInput) {
						reflectionInput = ctx.createGain();
						reflectionInput.channelCount = 1;
						reflectionInput.channelCountMode = 'explicit';
						reflectionInput.channelInterpretation = 'speakers';
						connectReflections();
					}
					const delay = ctx.createDelay(REFLECTION_MAX_DELAY);
					delay.delayTime.value = seconds;
					const spread = ctx.createGain();
					spread.channelCount = 2;
					spread.channelCountMode = 'explicit';
					spread.channelInterpretation = 'speakers';
					reflectionInput.connect(delay);
					delay.connect(spread);
					const mixer = createMixer(bus, spread);
					mixer.fadeInFromSilence();
					state = { delay, spread, mixer, bus, audible: false };
					reflections[tap] = state;
				} else if (state.bus !== bus) {
					state.mixer.clear();
					state.spread.disconnect();
					state.mixer = createMixer(bus, state.spread);
					state.mixer.fadeInFromSilence();
					state.bus = bus;
				}
				if (audible) {
					if (state.audible) {
						state.delay.delayTime.setTargetAtTime(seconds, now, REFLECTION_DELAY_TIME_CONSTANT);
					} else {
						state.delay.delayTime.cancelScheduledValues(now);
						state.delay.delayTime.setValueAtTime(seconds, now);
					}
				}
				state.mixer.setVolume(volumes, tap * VOLUME_CHANNELS);
				state.audible = audible;
			}
		}
		/**
		 * @param {number} z A reverb zone.
		 * @return {number} What the engine asked that zone to get, before the bus.
		 */
		function reverbTarget(z) {
			if (z === reverbWanted.zone) {
				return reverbWanted.send;
			}
			return z === 0 && reverbWanted.zone !== 0 ? reverbWanted.listenerSend : 0;
		}
		/**
		 * The reverb send: how much of this sound goes to the reverb of a zone. It follows the value over about a mix
		 * block, as AudioReverbSend does for Stream playback; the zones it is not in settle to 0 (a sound that moves to
		 * another room fades out of the old one's convolver as it fades into the new one's, as AudioReverbZoneSend does).
		 * A sound in a zone of its own also sends listenerSend to zone 0, the listener's room: what came through the wall
		 * or the door rings there too (AudioReverbZoneSend::get_target()).
		 * The sound's bus scales the sends (getReverbBusGain()); a change to the buses reaches them by refreshReverbSend().
		 * @param {number} send Linear; 0 for none.
		 * @param {number=} when Context time the change counts from, now by default (tests schedule ahead).
		 * @param {number=} zone The reverb zone, 0 (the listener's room) by default.
		 * @param {number=} listenerSend Linear, what goes to zone 0 when the zone is another; 0 by default.
		 * @param {number=} bus The index of the bus the sound plays on, 0 (Master) by default.
		 */
		function setReverbSend(send, when, zone = 0, listenerSend = 0, bus = 0) {
			if (retired) {
				return;
			}
			reverbWanted.send = send;
			reverbWanted.zone = zone;
			reverbWanted.listenerSend = listenerSend;
			reverbSource = getBus(bus);
			reverbBusGain = getReverbBusGain(reverbSource);
			const at = when ?? ctx.currentTime;
			const zones = Math.max(reverbSends.length, zone + 1);
			for (let z = 0; z < zones; z++) {
				const wanted = reverbTarget(z);
				const target = wanted * reverbBusGain;
				const existing = reverbSends[z];
				if (existing) {
					existing.gain.setTargetAtTime(target, at, RAMP_TIME_CONSTANT);
					continue;
				}
				if (!(wanted > 0)) {
					continue;
				}
				const zoneState = ensureReverbZone(z);
				// One channel, whatever comes in: the mono mix is half of left plus right.
				const node = ctx.createGain();
				node.channelCount = 1;
				node.channelCountMode = 'explicit';
				node.channelInterpretation = 'speakers';
				if (when === undefined) {
					node.gain.value = target;
				} else {
					// Tests schedule a send ahead of time: it starts at that time.
					node.gain.value = 0;
					node.gain.setValueAtTime(target, when);
				}
				head.connect(node);
				node.connect(zoneState.input);
				reverbSends[z] = node;
			}
		}
		/** The buses changed: the sends follow what this sound's bus now lets through, over about a mix block. */
		function refreshReverbSend() {
			if (retired || reverbSends.length === 0) {
				return;
			}
			const gain = getReverbBusGain(reverbSource);
			if (gain === reverbBusGain) {
				return;
			}
			reverbBusGain = gain;
			const now = ctx.currentTime;
			reverbSends.forEach((node, z) => node?.gain.setTargetAtTime(reverbTarget(z) * gain, now, RAMP_TIME_CONSTANT));
		}
		/** @param {number=} when Context time the change counts from, now by default (tests schedule ahead). */
		function refreshHrtf(when) {
			if (retired || !hrtfReady) {
				return;
			}
			const now = when ?? ctx.currentTime;
			if (!hrtfNode) {
				if (!hrtfWanted.enabled) {
					return;
				}
				hrtfNode = takeHrtfVoice();
				if (!hrtfNode) {
					return; // Tried again when one is ready.
				}
				source.disconnect(fader);
				source.connect(hrtfNode);
				hrtfNode.connect(fader);
			}
			const params = hrtfNode.parameters;
			// A hair in the past: an event at exactly the time of a render quantum can land in the next one.
			const at = Math.max(now - 1e-6, 0);
			params.get('x').setValueAtTime(hrtfWanted.x, at);
			params.get('y').setValueAtTime(hrtfWanted.y, at);
			params.get('z').setValueAtTime(hrtfWanted.z, at);
			params.get('on').setValueAtTime(hrtfWanted.enabled ? 1 : 0, at);
			// A playback that has not been heard yet starts in its direction (as AudioHRTFVoice does for one that has
			// not played), one that has fades in.
			const fresh = audibleSince === null || now - audibleSince < RAMP_TIME;
			params.get('instant').setValueAtTime(fresh ? 1 : 0, at);
		}
		/** Takes a voice for a playback that asked for HRTF when none was ready. */
		function retryHrtf() {
			if (!hrtfNode && hrtfWanted.enabled) {
				refreshHrtf();
			}
		}
		/**
		 * HRTF panning of this playback: the worklet filters it for the direction (in the listener's frame) and the
		 * volumes then only scale it. The change counts at the worklet's next block, and fades over one mix block.
		 * @param {boolean} enabled
		 * @param {number} x
		 * @param {number} y
		 * @param {number} z
		 * @param {number=} when Context time the change counts from, now by default.
		 */
		function setHrtf(enabled, x, y, z, when) {
			hrtfWanted.enabled = enabled;
			if (enabled) {
				hrtfWanted.x = x;
				hrtfWanted.y = y;
				hrtfWanted.z = z;
			}
			refreshHrtf(when);
		}
		/** @return {number} In seconds. */
		function getPlaybackPosition() {
			let frames = framesAt(ctx.currentTime);
			if (!looping) {
				frames = Math.min(frames, stream.buffer.length);
			}
			return bufferToStreamPosition(stream, frames) / sampleRate;
		}

		const node = {
			start,
			retire,
			pause,
			setLooping,
			setVolumes,
			setPitchScale,
			setHighshelf,
			setOcclusion,
			setReflections,
			setReverbSend,
			refreshReverbSend,
			setHrtf,
			refreshHrtf,
			retryHrtf,
			getPlaybackPosition,
		};
		source.onended = () => {
			// Reached the end of a non-looping stream.
			if (retired) {
				return;
			}
			retire(false);
			if (playbacks.get(playbackId) === node) {
				playbacks.delete(playbackId);
			}
			if (finishedCallback) {
				finishedCallback(playbackId);
			}
		};
		return node;
	}
	/**
	 * @param {number} id
	 * @return {?GodotPlayback}
	 */
	function getPlayback(id) {
		return playbacks.get(id) ?? null;
	}
	/** @param {number} id */
	function removePlayback(id) {
		const playback = playbacks.get(id);
		if (playback) {
			playbacks.delete(id);
			playback.retire(true);
		}
	}

	/**
	 * Starts a new playback, replacing (and fading out) the one with that ID, if any.
	 * @param {number} playbackId
	 * @param {number} streamId
	 * @param {number} position In seconds.
	 * @param {number} pitchScale
	 * @param {!Int32Array} busIndexes
	 * @param {!Float32Array} volumes
	 * @param {boolean=} paused Start paused (the player node cannot process).
	 */
	function startPlayback(playbackId, streamId, position, pitchScale, busIndexes, volumes, paused = false) {
		removePlayback(playbackId);
		const playback = createPlayback(playbackId, streamId, pitchScale);
		if (!playback) {
			return;
		}
		playback.setVolumes(busIndexes, volumes);
		playback.start(position, paused);
		playbacks.set(playbackId, playback);
	}
	function clear() {
		if (reverbTimer) {
			clearTimeout(reverbTimer);
			reverbTimer = 0;
		}
		hrtfPool.splice(0).forEach((node) => {
			node.port.postMessage({ 'stop': true });
		});
		hrtfPoolReady.clear();
		playbacks.forEach((p) => p.retire(false));
		playbacks.clear();
		streams.clear();
		buses.splice(0).forEach(clearBus);
		ctx = null;
	}

	const driver = /** @struct */ {
		setFinishedCallback,
		clear,
		// Streams
		createStream,
		getStream,
		removeStream,
		// Playbacks
		startPlayback,
		getPlayback,
		removePlayback,
		// Path-traced reverb
		setReverbImpulse,
		setReverbLevel,
		setReverbBus,
		reverbHousekeeping,
		// HRTF panning
		isHrtfSupported,
		isHrtfReady,
		setHrtfTable,
		setHrtfQuality,
		// Buses
		setBusCount,
		addBusAt,
		moveBus,
		removeBus,
		setBusSend,
		setBusVolumeDb,
		setBusMute,
		setBusSolo,
		// So they survive pre-stripping.
		_: { GodotBus, GodotStream, GodotPlayback },
	};
	return driver;
}

const _GodotAudio = {
	$GodotAudio__deps: ['$GodotRuntime', '$GodotOS'],
	$GodotAudio: {
		/** @type {AudioContext} */
		ctx: null,
		input: null,
		driver: null,
		sample_driver: null,
		interval: 0,

		GodotSampleDriver,
		init: function (mix_rate, latency, onstatechange, onlatencyupdate) {
			const opts = {};
			// If mix_rate is 0, let the browser choose.
			if (mix_rate) {
				GodotAudio.sampleRate = mix_rate;
				opts['sampleRate'] = mix_rate;
			}
			// Do not specify, leave 'interactive' for good performance.
			// opts['latencyHint'] = latency / 1000;
			const ctx = new (window.AudioContext || window.webkitAudioContext)(opts);
			GodotAudio.ctx = ctx;
			// Use the device's channels, like the native drivers do, but only in the layouts where Godot's channel
			// order (L, R, C, LFE, RL, RR, SL, SR) is also Web Audio's: stereo, 5.1 and 7.1.
			const maxChannels = ctx.destination.maxChannelCount;
			let channels = 2;
			if (maxChannels >= 8) {
				channels = 8;
			} else if (maxChannels >= 6) {
				channels = 6;
			}
			if (ctx.destination.channelCount !== channels) {
				try {
					ctx.destination.channelCount = channels;
				} catch (e) {
					GodotRuntime.print(`Could not output ${channels} audio channels, using ${ctx.destination.channelCount}.`);
				}
			}
			ctx.onstatechange = function () {
				let state = 0;
				switch (ctx.state) {
				case 'suspended':
					state = 0;
					break;
				case 'running':
					state = 1;
					break;
				case 'closed':
					state = 2;
					break;
				default:
					// Do nothing.
				}
				onstatechange(state);
			};
			ctx.onstatechange(); // Immediately notify state.
			// Update computed latency
			GodotAudio.interval = setInterval(function () {
				let computed_latency = 0;
				if (ctx.baseLatency) {
					computed_latency += GodotAudio.ctx.baseLatency;
				}
				if (ctx.outputLatency) {
					computed_latency += GodotAudio.ctx.outputLatency;
				}
				onlatencyupdate(computed_latency);
			}, 1000);
			GodotOS.atexit(GodotAudio.close_async);

			// Initialize sample driver.
			GodotAudio.sample_driver = GodotAudio.GodotSampleDriver(ctx);

			return ctx.destination.channelCount;
		},

		create_input: function (callback) {
			if (GodotAudio.input) {
				return 0; // Already started.
			}
			function gotMediaInput(stream) {
				try {
					GodotAudio.input = GodotAudio.ctx.createMediaStreamSource(stream);
					callback(GodotAudio.input);
				} catch (e) {
					GodotRuntime.error('Failed creating input.', e);
				}
			}
			if (navigator.mediaDevices && navigator.mediaDevices.getUserMedia) {
				navigator.mediaDevices.getUserMedia({
					'audio': true,
				}).then(gotMediaInput, function (e) {
					GodotRuntime.error('Error getting user media.', e);
				});
			} else {
				if (!navigator.getUserMedia) {
					navigator.getUserMedia = navigator.webkitGetUserMedia || navigator.mozGetUserMedia;
				}
				if (!navigator.getUserMedia) {
					GodotRuntime.error('getUserMedia not available.');
					return 1;
				}
				navigator.getUserMedia({
					'audio': true,
				}, gotMediaInput, function (e) {
					GodotRuntime.print(e);
				});
			}
			return 0;
		},

		close_async: function (resolve, reject) {
			const ctx = GodotAudio.ctx;
			GodotAudio.ctx = null;
			// Audio was not initialized.
			if (!ctx) {
				resolve();
				return;
			}
			// Clear audio driver
			if (GodotAudio.sample_driver) {
				GodotAudio.sample_driver.clear();
				GodotAudio.sample_driver = null;
			}
			// Remove latency callback
			if (GodotAudio.interval) {
				clearInterval(GodotAudio.interval);
				GodotAudio.interval = 0;
			}
			// Disconnect input, if it was started.
			if (GodotAudio.input) {
				GodotAudio.input.disconnect();
				GodotAudio.input = null;
			}
			// Disconnect output
			let closed = Promise.resolve();
			if (GodotAudio.driver) {
				closed = GodotAudio.driver.close();
			}
			closed.then(function () {
				return ctx.close();
			}).then(function () {
				ctx.onstatechange = null;
				resolve();
			}).catch(function (e) {
				ctx.onstatechange = null;
				GodotRuntime.error('Error closing AudioContext', e);
				resolve();
			});
		},
	},

	godot_audio_is_available__sig: 'i',
	godot_audio_is_available__proxy: 'sync',
	godot_audio_is_available: function () {
		if (!(window.AudioContext || window.webkitAudioContext)) {
			return 0;
		}
		return 1;
	},

	godot_audio_has_worklet__proxy: 'sync',
	godot_audio_has_worklet__sig: 'i',
	godot_audio_has_worklet: function () {
		return GodotAudio.ctx && GodotAudio.ctx.audioWorklet ? 1 : 0;
	},

	godot_audio_has_script_processor__proxy: 'sync',
	godot_audio_has_script_processor__sig: 'i',
	godot_audio_has_script_processor: function () {
		return GodotAudio.ctx && GodotAudio.ctx.createScriptProcessor ? 1 : 0;
	},

	godot_audio_init__proxy: 'sync',
	godot_audio_init__sig: 'iiiii',
	godot_audio_init: function (
		p_mix_rate,
		p_latency,
		p_state_change,
		p_latency_update
	) {
		const statechange = GodotRuntime.get_func(p_state_change);
		const latencyupdate = GodotRuntime.get_func(p_latency_update);
		const mix_rate = GodotRuntime.getHeapValue(p_mix_rate, 'i32');
		const channels = GodotAudio.init(
			mix_rate,
			p_latency,
			statechange,
			latencyupdate
		);
		GodotRuntime.setHeapValue(p_mix_rate, GodotAudio.ctx.sampleRate, 'i32');
		return channels;
	},

	godot_audio_resume__proxy: 'sync',
	godot_audio_resume__sig: 'v',
	godot_audio_resume: function () {
		if (GodotAudio.ctx && GodotAudio.ctx.state !== 'running') {
			GodotAudio.ctx.resume();
		}
	},

	godot_audio_input_start__proxy: 'sync',
	godot_audio_input_start__sig: 'i',
	godot_audio_input_start: function () {
		return GodotAudio.create_input(function (input) {
			input.connect(GodotAudio.driver.get_node());
		});
	},

	godot_audio_input_stop__proxy: 'sync',
	godot_audio_input_stop__sig: 'v',
	godot_audio_input_stop: function () {
		if (GodotAudio.input) {
			const tracks = GodotAudio.input['mediaStream']['getTracks']();
			for (let i = 0; i < tracks.length; i++) {
				tracks[i]['stop']();
			}
			GodotAudio.input.disconnect();
			GodotAudio.input = null;
		}
	},
};

autoAddDeps(_GodotAudio, '$GodotAudio');
mergeInto(LibraryManager.library, _GodotAudio);

/**
 * The audio sample driver used by AudioStreamPlayer with playback_type = Sample.
 * Streams and playbacks are identified by small integer handles that AudioDriverWeb assigns.
 */
const _GodotAudioSampleDriver = {
	$GodotAudioSampleDriver__deps: ['$GodotAudio', '$GodotRuntime'],
	$GodotAudioSampleDriver: {},

	godot_audio_sample_register_stream__proxy: 'sync',
	godot_audio_sample_register_stream__sig: 'viiiiiii',
	godot_audio_sample_register_stream: function (p_id, p_frames, p_frames_count, p_loop_mode, p_loop_begin, p_loop_end, p_loop_fade) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const BYTES_PER_FLOAT32 = 4;
		const left = GodotRuntime.heapSub(HEAPF32, p_frames, p_frames_count);
		const right = GodotRuntime.heapSub(HEAPF32, p_frames + p_frames_count * BYTES_PER_FLOAT32, p_frames_count);
		const loopMode = GodotRuntime.parseString(p_loop_mode);
		GodotAudio.sample_driver.createStream(p_id, left, right, loopMode, p_loop_begin, p_loop_end, p_loop_fade);
	},

	godot_audio_sample_unregister_stream__proxy: 'sync',
	godot_audio_sample_unregister_stream__sig: 'vi',
	godot_audio_sample_unregister_stream: function (p_id) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.removeStream(p_id);
	},

	godot_audio_sample_start__proxy: 'sync',
	godot_audio_sample_start__sig: 'viiiffii',
	godot_audio_sample_start: function (p_playback, p_stream, p_bus, p_offset, p_pitch_scale, p_volume, p_paused) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const VOLUME_CHANNELS = 8;
		const volume = GodotRuntime.heapSub(HEAPF32, p_volume, VOLUME_CHANNELS); // Not kept.
		GodotAudio.sample_driver.startPlayback(p_playback, p_stream, p_offset, p_pitch_scale, Int32Array.of(p_bus), volume, Boolean(p_paused));
	},

	godot_audio_sample_stop__proxy: 'sync',
	godot_audio_sample_stop__sig: 'vi',
	godot_audio_sample_stop: function (p_id) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.removePlayback(p_id);
	},

	godot_audio_sample_set_pause__proxy: 'sync',
	godot_audio_sample_set_pause__sig: 'vii',
	godot_audio_sample_set_pause: function (p_id, p_pause) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const playback = GodotAudio.sample_driver.getPlayback(p_id);
		if (playback) {
			playback.pause(Boolean(p_pause));
		}
	},

	godot_audio_sample_set_looping__proxy: 'sync',
	godot_audio_sample_set_looping__sig: 'vii',
	godot_audio_sample_set_looping: function (p_id, p_looping) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const playback = GodotAudio.sample_driver.getPlayback(p_id);
		if (playback) {
			playback.setLooping(Boolean(p_looping));
		}
	},

	godot_audio_get_sample_playback_position__proxy: 'sync',
	godot_audio_get_sample_playback_position__sig: 'di',
	godot_audio_get_sample_playback_position: function (p_id) {
		if (!GodotAudio.sample_driver) {
			return 0;
		}
		const playback = GodotAudio.sample_driver.getPlayback(p_id);
		return playback ? playback.getPlaybackPosition() : 0;
	},

	godot_audio_sample_update_pitch_scale__proxy: 'sync',
	godot_audio_sample_update_pitch_scale__sig: 'vif',
	godot_audio_sample_update_pitch_scale: function (p_id, p_pitch_scale) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const playback = GodotAudio.sample_driver.getPlayback(p_id);
		if (playback) {
			playback.setPitchScale(p_pitch_scale);
		}
	},

	godot_audio_sample_set_volumes_linear__proxy: 'sync',
	godot_audio_sample_set_volumes_linear__sig: 'viiiii',
	godot_audio_sample_set_volumes_linear: function (p_id, p_buses, p_buses_size, p_volume, p_volume_size) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const playback = GodotAudio.sample_driver.getPlayback(p_id);
		if (!playback) {
			return;
		}
		// Views, not copies: the playback does not keep them.
		const buses = GodotRuntime.heapSub(HEAP32, p_buses, p_buses_size);
		const volumes = GodotRuntime.heapSub(HEAPF32, p_volume, p_volume_size);
		playback.setVolumes(buses, volumes);
	},

	godot_audio_sample_set_highshelf__proxy: 'sync',
	godot_audio_sample_set_highshelf__sig: 'viff',
	godot_audio_sample_set_highshelf: function (p_id, p_gain, p_cutoff_hz) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const playback = GodotAudio.sample_driver.getPlayback(p_id);
		if (playback) {
			playback.setHighshelf(p_gain, p_cutoff_hz);
		}
	},

	godot_audio_sample_set_reflections__proxy: 'sync',
	godot_audio_sample_set_reflections__sig: 'viiiii',
	godot_audio_sample_set_reflections: function (p_id, p_bus, p_delays, p_volumes, p_taps) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const playback = GodotAudio.sample_driver.getPlayback(p_id);
		if (playback) {
			const VOLUME_CHANNELS = 8;
			const delays = GodotRuntime.heapSub(HEAPF32, p_delays, p_taps); // Not kept.
			const volumes = GodotRuntime.heapSub(HEAPF32, p_volumes, p_taps * VOLUME_CHANNELS); // Not kept.
			playback.setReflections(p_bus, delays, volumes);
		}
	},

	godot_audio_sample_set_occlusion__proxy: 'sync',
	godot_audio_sample_set_occlusion__sig: 'vifff',
	godot_audio_sample_set_occlusion: function (p_id, p_gain, p_cutoff_hz, p_low_gain) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const playback = GodotAudio.sample_driver.getPlayback(p_id);
		if (playback) {
			playback.setOcclusion(p_gain, p_cutoff_hz, undefined, p_low_gain);
		}
	},

	godot_audio_sample_set_reverb_send__proxy: 'sync',
	godot_audio_sample_set_reverb_send__sig: 'vififi',
	godot_audio_sample_set_reverb_send: function (p_id, p_send, p_zone, p_listener_send, p_bus) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const playback = GodotAudio.sample_driver.getPlayback(p_id);
		if (playback) {
			playback.setReverbSend(p_send, undefined, p_zone, p_listener_send, p_bus);
		}
	},

	godot_audio_sample_reverb_set_impulse__proxy: 'sync',
	godot_audio_sample_reverb_set_impulse__sig: 'viiiii',
	godot_audio_sample_reverb_set_impulse: function (p_zone, p_rate, p_frames, p_left, p_right) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		// Copies: the heap can move, and the AudioBuffer takes its own copy anyway.
		GodotAudio.sample_driver.setReverbImpulse(p_rate, GodotRuntime.heapSub(HEAPF32, p_left, p_frames).slice(), GodotRuntime.heapSub(HEAPF32, p_right, p_frames).slice(), undefined, p_zone);
	},

	godot_audio_sample_reverb_set_level__proxy: 'sync',
	godot_audio_sample_reverb_set_level__sig: 'vf',
	godot_audio_sample_reverb_set_level: function (p_level) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.setReverbLevel(p_level);
	},

	godot_audio_sample_reverb_set_bus__proxy: 'sync',
	godot_audio_sample_reverb_set_bus__sig: 'vi',
	godot_audio_sample_reverb_set_bus: function (p_bus) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.setReverbBus(p_bus);
	},

	godot_audio_sample_has_hrtf__proxy: 'sync',
	godot_audio_sample_has_hrtf__sig: 'i',
	godot_audio_sample_has_hrtf: function () {
		return GodotAudio.sample_driver && GodotAudio.sample_driver.isHrtfSupported() ? 1 : 0;
	},

	godot_audio_sample_hrtf_set_table__proxy: 'sync',
	godot_audio_sample_hrtf_set_table__sig: 'viifiiiiii',
	godot_audio_sample_hrtf_set_table: function (p_rate, p_taps, p_ring_step_deg, p_ring_count, p_ring_azimuths, p_filters, p_filter_count, p_delays, p_delay_count) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		// Copies (slice): the worklet gets the arrays as they are, and a view of the heap would send the whole heap.
		GodotAudio.sample_driver.setHrtfTable({
			rate: p_rate,
			taps: p_taps,
			ringStep: p_ring_step_deg,
			ringAzimuths: GodotRuntime.heapSub(HEAP32, p_ring_azimuths, p_ring_count).slice(),
			filters: GodotRuntime.heapSub(HEAPF32, p_filters, p_filter_count).slice(),
			delays: GodotRuntime.heapSub(HEAPF32, p_delays, p_delay_count).slice(),
		});
	},

	godot_audio_sample_hrtf_set_quality__proxy: 'sync',
	godot_audio_sample_hrtf_set_quality__sig: 'vii',
	godot_audio_sample_hrtf_set_quality: function (p_taps, p_interpolate) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.setHrtfQuality(p_taps, Boolean(p_interpolate));
	},

	godot_audio_sample_set_hrtf__proxy: 'sync',
	godot_audio_sample_set_hrtf__sig: 'viifff',
	godot_audio_sample_set_hrtf: function (p_id, p_enabled, p_x, p_y, p_z) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		const playback = GodotAudio.sample_driver.getPlayback(p_id);
		if (playback) {
			playback.setHrtf(Boolean(p_enabled), p_x, p_y, p_z);
		}
	},

	godot_audio_sample_bus_set_count__proxy: 'sync',
	godot_audio_sample_bus_set_count__sig: 'vi',
	godot_audio_sample_bus_set_count: function (p_count) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.setBusCount(p_count);
	},

	godot_audio_sample_bus_remove__proxy: 'sync',
	godot_audio_sample_bus_remove__sig: 'vi',
	godot_audio_sample_bus_remove: function (p_index) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.removeBus(p_index);
	},

	godot_audio_sample_bus_add__proxy: 'sync',
	godot_audio_sample_bus_add__sig: 'vi',
	godot_audio_sample_bus_add: function (p_index) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.addBusAt(p_index);
	},

	godot_audio_sample_bus_move__proxy: 'sync',
	godot_audio_sample_bus_move__sig: 'vii',
	godot_audio_sample_bus_move: function (p_from, p_to) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.moveBus(p_from, p_to);
	},

	godot_audio_sample_bus_set_send__proxy: 'sync',
	godot_audio_sample_bus_set_send__sig: 'vii',
	godot_audio_sample_bus_set_send: function (p_index, p_send_index) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.setBusSend(p_index, p_send_index);
	},

	godot_audio_sample_bus_set_volume_db__proxy: 'sync',
	godot_audio_sample_bus_set_volume_db__sig: 'vif',
	godot_audio_sample_bus_set_volume_db: function (p_bus, p_volume_db) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.setBusVolumeDb(p_bus, p_volume_db);
	},

	godot_audio_sample_bus_set_solo__proxy: 'sync',
	godot_audio_sample_bus_set_solo__sig: 'vii',
	godot_audio_sample_bus_set_solo: function (p_bus, p_enable) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.setBusSolo(p_bus, Boolean(p_enable));
	},

	godot_audio_sample_bus_set_mute__proxy: 'sync',
	godot_audio_sample_bus_set_mute__sig: 'vii',
	godot_audio_sample_bus_set_mute: function (p_bus, p_enable) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.setBusMute(p_bus, Boolean(p_enable));
	},

	godot_audio_sample_set_finished_callback__proxy: 'sync',
	godot_audio_sample_set_finished_callback__sig: 'vi',
	godot_audio_sample_set_finished_callback: function (p_callback) {
		if (!GodotAudio.sample_driver) {
			return;
		}
		GodotAudio.sample_driver.setFinishedCallback(GodotRuntime.get_func(p_callback));
	},
};

autoAddDeps(_GodotAudioSampleDriver, '$GodotAudioSampleDriver');
mergeInto(LibraryManager.library, _GodotAudioSampleDriver);

/**
 * The AudioWorklet API driver, used when threads are available.
 */
const GodotAudioWorklet = {
	$GodotAudioWorklet__deps: ['$GodotAudio', '$GodotConfig'],
	$GodotAudioWorklet: {
		promise: null,
		worklet: null,
		ring_buffer: null,

		create: function (channels) {
			const path = GodotConfig.locate_file('godot.audio.worklet.js');
			GodotAudioWorklet.promise = GodotAudio.ctx.audioWorklet
				.addModule(path)
				.then(function () {
					GodotAudioWorklet.worklet = new AudioWorkletNode(
						GodotAudio.ctx,
						'godot-processor',
						{
							outputChannelCount: [channels],
							// Godot's input buffer is interleaved stereo: up-mix a mono microphone instead of
							// handing over its samples as if they were stereo frames.
							channelCount: 2,
							channelCountMode: 'explicit',
							channelInterpretation: 'speakers',
						}
					);
					return Promise.resolve();
				});
			GodotAudio.driver = GodotAudioWorklet;
		},

		start: function (in_buf, out_buf, state) {
			GodotAudioWorklet.promise.then(function () {
				const node = GodotAudioWorklet.worklet;
				node.connect(GodotAudio.ctx.destination);
				node.port.postMessage({
					'cmd': 'start',
					'data': [state, in_buf, out_buf],
				});
				node.port.onmessage = function (event) {
					GodotRuntime.error(event.data);
				};
			});
		},

		start_no_threads: function (
			p_out_buf,
			p_out_size,
			out_callback,
			p_in_buf,
			p_in_size,
			in_callback
		) {
			/** @constructor */
			function RingBuffer() {
				let wpos = 0;
				let rpos = 0;
				let pending_samples = 0;
				const wbuf = new Float32Array(p_out_size);

				function send(port) {
					if (pending_samples === 0) {
						return;
					}
					const buffer = GodotRuntime.heapSub(HEAPF32, p_out_buf, p_out_size);
					const size = buffer.length;
					const tot_sent = pending_samples;
					out_callback(wpos, pending_samples);
					if (wpos + pending_samples >= size) {
						const high = size - wpos;
						wbuf.set(buffer.subarray(wpos, size));
						pending_samples -= high;
						wpos = 0;
					}
					if (pending_samples > 0) {
						wbuf.set(
							buffer.subarray(wpos, wpos + pending_samples),
							tot_sent - pending_samples
						);
					}
					port.postMessage({ 'cmd': 'chunk', 'data': wbuf.subarray(0, tot_sent) });
					wpos += pending_samples;
					pending_samples = 0;
				}
				this.receive = function (recv_buf) {
					const buffer = GodotRuntime.heapSub(HEAPF32, p_in_buf, p_in_size);
					const from = rpos;
					let to_write = recv_buf.length;
					let high = 0;
					if (rpos + to_write >= p_in_size) {
						high = p_in_size - rpos;
						buffer.set(recv_buf.subarray(0, high), rpos);
						to_write -= high;
						rpos = 0;
					}
					if (to_write) {
						buffer.set(recv_buf.subarray(high, high + to_write), rpos);
					}
					in_callback(from, recv_buf.length);
					rpos += to_write;
				};
				this.consumed = function (size, port) {
					pending_samples += size;
					send(port);
				};
			}
			GodotAudioWorklet.ring_buffer = new RingBuffer();
			GodotAudioWorklet.promise.then(function () {
				const node = GodotAudioWorklet.worklet;
				const buffer = GodotRuntime.heapSlice(HEAPF32, p_out_buf, p_out_size);
				node.connect(GodotAudio.ctx.destination);
				node.port.postMessage({
					'cmd': 'start_nothreads',
					'data': [buffer, p_in_size],
				});
				node.port.onmessage = function (event) {
					if (!GodotAudioWorklet.worklet) {
						return;
					}
					if (event.data['cmd'] === 'read') {
						const read = event.data['data'];
						GodotAudioWorklet.ring_buffer.consumed(
							read,
							GodotAudioWorklet.worklet.port
						);
					} else if (event.data['cmd'] === 'input') {
						const buf = event.data['data'];
						if (buf.length > p_in_size) {
							GodotRuntime.error('Input chunk is too big');
							return;
						}
						GodotAudioWorklet.ring_buffer.receive(buf);
					} else {
						GodotRuntime.error(event.data);
					}
				};
			});
		},

		get_node: function () {
			return GodotAudioWorklet.worklet;
		},

		close: function () {
			return new Promise(function (resolve, reject) {
				if (GodotAudioWorklet.promise === null) {
					return;
				}
				const p = GodotAudioWorklet.promise;
				p.then(function () {
					GodotAudioWorklet.worklet.port.postMessage({
						'cmd': 'stop',
						'data': null,
					});
					GodotAudioWorklet.worklet.disconnect();
					GodotAudioWorklet.worklet.port.onmessage = null;
					GodotAudioWorklet.worklet = null;
					GodotAudioWorklet.promise = null;
					resolve();
				}).catch(function (err) {
					// Aborted?
					GodotRuntime.error(err);
				});
			});
		},
	},

	godot_audio_worklet_create__proxy: 'sync',
	godot_audio_worklet_create__sig: 'ii',
	godot_audio_worklet_create: function (channels) {
		try {
			GodotAudioWorklet.create(channels);
		} catch (e) {
			GodotRuntime.error('Error starting AudioDriverWorklet', e);
			return 1;
		}
		return 0;
	},

	godot_audio_worklet_start__proxy: 'sync',
	godot_audio_worklet_start__sig: 'viiiii',
	godot_audio_worklet_start: function (
		p_in_buf,
		p_in_size,
		p_out_buf,
		p_out_size,
		p_state
	) {
		const out_buffer = GodotRuntime.heapSub(HEAPF32, p_out_buf, p_out_size);
		const in_buffer = GodotRuntime.heapSub(HEAPF32, p_in_buf, p_in_size);
		const state = GodotRuntime.heapSub(HEAP32, p_state, 4);
		GodotAudioWorklet.start(in_buffer, out_buffer, state);
	},

	godot_audio_worklet_start_no_threads__proxy: 'sync',
	godot_audio_worklet_start_no_threads__sig: 'viiiiii',
	godot_audio_worklet_start_no_threads: function (
		p_out_buf,
		p_out_size,
		p_out_callback,
		p_in_buf,
		p_in_size,
		p_in_callback
	) {
		const out_callback = GodotRuntime.get_func(p_out_callback);
		const in_callback = GodotRuntime.get_func(p_in_callback);
		GodotAudioWorklet.start_no_threads(
			p_out_buf,
			p_out_size,
			out_callback,
			p_in_buf,
			p_in_size,
			in_callback
		);
	},

	godot_audio_worklet_state_wait__sig: 'iiii',
	godot_audio_worklet_state_wait: function (
		p_state,
		p_idx,
		p_expected,
		p_timeout
	) {
		Atomics.wait(HEAP32, (p_state >> 2) + p_idx, p_expected, p_timeout);
		return Atomics.load(HEAP32, (p_state >> 2) + p_idx);
	},

	godot_audio_worklet_state_add__sig: 'iiii',
	godot_audio_worklet_state_add: function (p_state, p_idx, p_value) {
		return Atomics.add(HEAP32, (p_state >> 2) + p_idx, p_value);
	},

	godot_audio_worklet_state_get__sig: 'iii',
	godot_audio_worklet_state_get: function (p_state, p_idx) {
		return Atomics.load(HEAP32, (p_state >> 2) + p_idx);
	},
};

autoAddDeps(GodotAudioWorklet, '$GodotAudioWorklet');
mergeInto(LibraryManager.library, GodotAudioWorklet);

/*
 * The ScriptProcessorNode API, used as a fallback if AudioWorklet is not available.
 */
const GodotAudioScript = {
	$GodotAudioScript__deps: ['$GodotAudio'],
	$GodotAudioScript: {
		script: null,

		create: function (buffer_length, channel_count) {
			GodotAudioScript.script = GodotAudio.ctx.createScriptProcessor(
				buffer_length,
				2,
				channel_count
			);
			GodotAudio.driver = GodotAudioScript;
			return GodotAudioScript.script.bufferSize;
		},

		start: function (p_in_buf, p_in_size, p_out_buf, p_out_size, onprocess) {
			GodotAudioScript.script.onaudioprocess = function (event) {
				// Read input
				const inb = GodotRuntime.heapSub(HEAPF32, p_in_buf, p_in_size);
				const input = event.inputBuffer;
				if (GodotAudio.input) {
					const inlen = input.getChannelData(0).length;
					for (let ch = 0; ch < 2; ch++) {
						const data = input.getChannelData(ch);
						for (let s = 0; s < inlen; s++) {
							inb[s * 2 + ch] = data[s];
						}
					}
				}

				// Let Godot process the input/output.
				onprocess();

				// Write the output.
				const outb = GodotRuntime.heapSub(HEAPF32, p_out_buf, p_out_size);
				const output = event.outputBuffer;
				const channels = output.numberOfChannels;
				for (let ch = 0; ch < channels; ch++) {
					const data = output.getChannelData(ch);
					// Loop through samples and assign computed values.
					for (let sample = 0; sample < data.length; sample++) {
						data[sample] = outb[sample * channels + ch];
					}
				}
			};
			GodotAudioScript.script.connect(GodotAudio.ctx.destination);
		},

		get_node: function () {
			return GodotAudioScript.script;
		},

		close: function () {
			return new Promise(function (resolve, reject) {
				GodotAudioScript.script.disconnect();
				GodotAudioScript.script.onaudioprocess = function () {};
				GodotAudioScript.script = null;
				resolve();
			});
		},
	},

	godot_audio_script_create__proxy: 'sync',
	godot_audio_script_create__sig: 'iii',
	godot_audio_script_create: function (buffer_length, channel_count) {
		const buf_len = GodotRuntime.getHeapValue(buffer_length, 'i32');
		try {
			const out_len = GodotAudioScript.create(buf_len, channel_count);
			GodotRuntime.setHeapValue(buffer_length, out_len, 'i32');
		} catch (e) {
			GodotRuntime.error('Error starting AudioDriverScriptProcessor', e);
			return 1;
		}
		return 0;
	},

	godot_audio_script_start__proxy: 'sync',
	godot_audio_script_start__sig: 'viiiii',
	godot_audio_script_start: function (
		p_in_buf,
		p_in_size,
		p_out_buf,
		p_out_size,
		p_cb
	) {
		const onprocess = GodotRuntime.get_func(p_cb);
		GodotAudioScript.start(
			p_in_buf,
			p_in_size,
			p_out_buf,
			p_out_size,
			onprocess
		);
	},
};

autoAddDeps(GodotAudioScript, '$GodotAudioScript');
mergeInto(LibraryManager.library, GodotAudioScript);
