/**
 * Renders the listening clips of the path-traced reverb through the web driver (a send into a ConvolverNode), for a
 * person to judge by ear: a clap, a plucked phrase and a chord four metres (fifteen in the hall) in front of the listener, in a small room, a hall
 * and on open ground, with the reverb off and on, and (if the native run made them) the "next room" clips: the sound in a hall behind
 * a wall, heard with the reverb off, with the listener's room's reverb for every sound, and with the hall's own (without and with the
 * listener's room ringing from what came through the wall), and the "door" clips: the same rooms with a door, the sound seen through it,
 * with the listener's room's reverb (how it was) and with the hall's own at the share the listener sees plus the listener's room at
 * what reaches it. The impulse response it plays is the one the engine's tracer made
 * natively (reverb_clips/make_native.sh writes native_<room>.ir.f32 and source.f32): the same C++ runs on both
 * platforms, so the web only has to convolve.
 *
 *   node reverb_clips.mjs <native clips dir> <output dir> [--chrome <path>]
 */

import { mkdirSync, readFileSync, writeFileSync } from 'fs';
import { join } from 'path';
import { openPage } from './harness.mjs';

const [nativeDir, outDir] = process.argv.slice(2);
if (!nativeDir || !outDir) {
	console.error('usage: node reverb_clips.mjs <native clips dir> <output dir> [--chrome <path>]');
	process.exit(2);
}
mkdirSync(outDir, { recursive: true });
const floats = (path) => {
	const bytes = readFileSync(path);
	return Array.from(new Float32Array(bytes.buffer, bytes.byteOffset, bytes.length / 4));
};
const source = floats(join(nativeDir, 'source.f32'));
// The sound and the impulse responses were made at the native mix rate, which the clip's stats file records. They are rendered
// at that rate: rendered in a 48 kHz context, the first set of clips played 8.8% fast, a pitch 1.5 semitones high.
const nativeRate = JSON.parse(readFileSync(join(nativeDir, 'native_small_on.json'), 'utf8')).rate;
const rooms = {};
for (const room of ['small', 'hall', 'outdoor']) {
	const both = floats(join(nativeDir, `native_${room}.ir.f32`));
	const half = both.length / 2;
	rooms[room] = { left: both.slice(0, half), right: both.slice(half) };
}
// The next room (per-room reverb), when make_native.sh made it: the listener's room's impulse response (both modes), the hall's
// own, and what occlusion did to the sound behind the wall.
const twoRooms = (scene) => {
	const one = floats(join(nativeDir, `native_${scene}_one.ir.f32`));
	const hall = floats(join(nativeDir, `native_${scene}_per.zone.ir.f32`));
	const stats = JSON.parse(readFileSync(join(nativeDir, `native_${scene}_per.json`), 'utf8'));
	return {
		closet: { left: one.slice(0, one.length / 2), right: one.slice(one.length / 2) },
		hall: { left: hall.slice(0, hall.length / 2), right: hall.slice(hall.length / 2) },
		offset: stats.offset, // the sound's x and z from the listener, as the native clip had it
		gain: stats.occlusion_gain,
		cutoff: stats.occlusion_cutoff_hz,
		// What the native run sent to the hall's zone and to the listener's room (an engine from before 2026-12-08 had 1 and 0).
		zoneSend: stats.zone_send ?? 1,
		listenerSend: stats.listener_send ?? 0,
	};
};
let next = null;
let door = null;
try {
	next = twoRooms('next');
} catch (error) {
	console.log('no next-room clips (' + error.code + ')');
}
try {
	door = twoRooms('door');
} catch (error) {
	console.log('no doorway clips (' + error.code + ')');
}
const chromeIndex = process.argv.indexOf('--chrome');
const { browser, page } = await openPage(chromeIndex >= 0 ? process.argv[chromeIndex + 1] : undefined);

const rendered = await page.evaluate(async ({ source, rooms, nativeRate, next, door }) => {
	// The native clips wait 0.8 s after the first impulse response, so that it has faded in; the same here.
	const lead = Math.round(1.3 * nativeRate);
	const tail = Math.round(3.5 * nativeRate); // clip.gd's RING_OUT
	const frames = lead + source.length + tail;
	const dry = new Float32Array(frames);
	dry.set(source, lead);
	// _calc_output_vol_stereo() with panning strength 0.5 (the project default), for a source 0.3 m left of straight ahead
	// at 4 m (15 m in the hall), and the inverse-distance attenuation of a unit size of 10 limited to +3 dB.
	const pan = (x, z) => {
		const flat = Math.hypot(x, z);
		const g = Math.min(Math.max((1 - 0.5) * (1 - 0.5), 0), 1);
		const f = (1 - g) / (1 + g);
		const cosx = Math.min(Math.max(x / (flat === 0 ? 1 : flat), -1), 1);
		const attenuation = Math.min(Math.SQRT2, 10 / flat);
		return [Math.sqrt((-f * cosx + 1) / 2) * attenuation, Math.sqrt((f * cosx + 1) / 2) * attenuation];
	};
	const distances = { small: 4, hall: 15, outdoor: 4 };
	const result = {};
	for (const room of ['small', 'hall', 'outdoor']) {
		for (const mode of ['off', 'on']) {
			const { out } = await render({
				frames,
				rate: nativeRate,
				async setup(d) {
					d.createStream(1, dry, dry, 'disabled', 0, 0);
					play(d, 1, 1, { vol: volumes(...pan(-0.3, -distances[room])) });
					if (mode === 'on') {
						d.getPlayback(1).setReverbSend(1);
						d.setReverbImpulse(nativeRate, Float32Array.from(rooms[room].left), Float32Array.from(rooms[room].right), 0);
					}
				},
			});
			result[`${room}_${mode}`] = [Array.from(out[0].subarray(lead)), Array.from(out[1].subarray(lead))];
		}
	}
	// The two-room scenes: off; 'one', the listener's room's reverb for the sound (send 1, zone 0); 'before', the hall's own (send 1,
	// zone 1, nothing to the listener's room: per-room reverb as it was on 2026-12-08 before the follow-ups); 'per', what the native
	// run sent (the hall's zone at its zone send, the listener's room at its listener send).
	const twoRoomClips = async (name, scene, modes) => {
		for (const mode of modes) {
			const { out } = await render({
				frames,
				rate: nativeRate,
				async setup(d) {
					d.createStream(1, dry, dry, 'disabled', 0, 0);
					play(d, 1, 1, { vol: volumes(...pan(...scene.offset)) });
					const playback = d.getPlayback(1);
					playback.setOcclusion(scene.gain, scene.cutoff);
					if (mode !== 'off') {
						d.setReverbImpulse(nativeRate, Float32Array.from(scene.closet.left), Float32Array.from(scene.closet.right), 0, 0);
						d.setReverbImpulse(nativeRate, Float32Array.from(scene.hall.left), Float32Array.from(scene.hall.right), 0, 1);
					}
					if (mode === 'one') {
						playback.setReverbSend(1);
					}
					if (mode === 'before') {
						playback.setReverbSend(1, undefined, 1, 0);
					}
					if (mode === 'per') {
						playback.setReverbSend(scene.zoneSend, undefined, 1, scene.listenerSend);
					}
				},
			});
			result[`${name}_${mode}`] = [Array.from(out[0].subarray(lead)), Array.from(out[1].subarray(lead))];
		}
	};
	if (next) {
		// The sound is in the hall next door, through a wall: the position, gain and cutoff occlusion the native clip had.
		await twoRoomClips('next', next, ['off', 'one', 'before', 'per']);
	}
	if (door) {
		// The sound is in the hall, seen through the door.
		await twoRoomClips('door', door, ['off', 'one', 'per']);
	}
	// Kept in the page and fetched one clip at a time: all of them in one answer is too big for the page to send.
	window.reverbClips = result;
	return { rate: nativeRate, names: Object.keys(result) };
}, { source, rooms, nativeRate, next, door });

for (const name of rendered.names) {
	const [left, right] = await page.evaluate((n) => window.reverbClips[n], name);
	const gain = 0.4; // clip.gd's OUTPUT_GAIN: the small room's reverb peaks at twice the dry sound
	let peak = 0;
	const data = Buffer.alloc(left.length * 4);
	for (let i = 0; i < left.length; i++) {
		peak = Math.max(peak, Math.abs(left[i]), Math.abs(right[i]));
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
	console.log(`web_${name}.wav peak ${peak.toFixed(2)}`);
}
await browser.close();
