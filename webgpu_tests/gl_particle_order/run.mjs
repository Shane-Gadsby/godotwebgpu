// Particle draw order and camera alignment in the Compatibility renderer (task 877). See run.sh.
//
// Counts, from the page's own WebGL calls: getBufferSubData on a buffer written since the last fence that was seen
// signalled (the browser then has to wait for the GPU), bytes read back and uploaded a frame, and the warnings Chrome
// logs. Pictures: taken by the page itself, each of one known frame, against the same frame from native Forward+.
import { mkdirSync, writeFileSync, readFileSync, readdirSync, existsSync } from 'node:fs';
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const init = () => {
	const c = window.__gl = { frames: 0, reads: 0, waits: 0, read: 0, upload: 0 };
	const P = WebGL2RenderingContext.prototype;
	const bound = new Map();
	const written = new Map(); // buffer -> serial of its last write by the GPU or the page.
	const fences = new Map(); // sync -> serial when it was made.
	let serial = 0;
	let done = 0; // Newest fence serial seen signalled.
	let feedback = null;
	const wrap = (name, before, after) => {
		const real = P[name];
		P[name] = function (...a) {
			if (before) {
				before(this, ...a);
			}
			const result = real.apply(this, a);
			if (after) {
				after(this, result, ...a);
			}
			return result;
		};
	};
	const write = (buffer) => buffer && written.set(buffer, ++serial);
	wrap('bindBuffer', (gl, target, buffer) => bound.set(target, buffer));
	wrap('bindBufferBase', (gl, target, index, buffer) => {
		bound.set(target, buffer);
		if (target === gl.TRANSFORM_FEEDBACK_BUFFER) {
			feedback = buffer;
		}
	});
	wrap('bindBufferRange', (gl, target, index, buffer) => {
		bound.set(target, buffer);
		if (target === gl.TRANSFORM_FEEDBACK_BUFFER) {
			feedback = buffer;
		}
	});
	wrap('beginTransformFeedback', () => write(feedback));
	wrap('bufferData', (gl, target, data) => {
		if (data && typeof data !== 'number') {
			c.upload += target === gl.UNIFORM_BUFFER ? 0 : data.byteLength;
			write(bound.get(target));
		}
	});
	wrap('bufferSubData', (gl, target, at, data, offset, length) => {
		if (target !== gl.UNIFORM_BUFFER) {
			c.upload += (length || data.length - (offset || 0)) * (data.BYTES_PER_ELEMENT || 1);
		}
		write(bound.get(target));
	});
	wrap('copyBufferSubData', (gl, from, to) => write(bound.get(to)));
	wrap('fenceSync', null, (gl, sync) => fences.set(sync, ++serial));
	wrap('clientWaitSync', null, (gl, status, sync) => {
		if (status === gl.ALREADY_SIGNALED || status === gl.CONDITION_SATISFIED) {
			done = Math.max(done, fences.get(sync) || 0);
		}
	});
	wrap('getBufferSubData', (gl, target, at, data, offset, length) => {
		c.reads++;
		c.read += (length || data.length - (offset || 0)) * (data.BYTES_PER_ELEMENT || 1);
		if ((written.get(bound.get(target)) || 0) > done) {
			c.waits++;
		}
	});
	const tick = () => {
		c.frames++;
		requestAnimationFrame(tick);
	};
	requestAnimationFrame(tick);
};

const errors = [];
async function open(query) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
	const warnings = [];
	const note = (text) => {
		if (/performance warning|READ-usage|GL Driver Message|too many errors|GL_INVALID|WebGL: |INVALID_[A-Z]+/i.test(text)) {
			warnings.push(text);
		}
		if (/GL_INVALID|WebGL: |INVALID_[A-Z]+|SHADER ERROR|USER ERROR|^ERROR/i.test(text) && !/too many errors|performance warning/.test(text)) {
			errors.push(`${query}: ${text}`);
		}
	};
	const cdp = await page.context().newCDPSession(page);
	cdp.on('Log.entryAdded', (e) => note(e.entry.text));
	await cdp.send('Log.enable');
	page.on('console', (m) => note(m.text()));
	page.on('pageerror', (e) => errors.push(`${query}: ${e.message}`));
	await page.addInitScript(init);
	await page.goto(`${url}?${query}`);
	await page.waitForFunction(() => window.__ready === true, null, { timeout: 180000 });
	return { page, warnings };
}

let failed = 0;
const check = (ok, text) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${text}`);
	if (!ok) {
		failed++;
	}
};
const shots = arg('shots');
if (shots) {
	mkdirSync(shots, { recursive: true });
}

for (const [order, n, amount] of [['depth', 1, 64], ['depth', 200, 64], ['depth', 20, 2000], ['reverse', 1, 64], ['reverse', 200, 64], ['index', 1, 64], ['index', 200, 64]]) {
	const { page, warnings } = await open(`mode=count&order=${order}&n=${n}&amount=${amount}`);
	await sleep(1000);
	const a = await page.evaluate(() => ({ ...window.__gl }));
	await sleep(8000);
	const b = await page.evaluate(() => ({ ...window.__gl }));
	await page.close();
	const frames = b.frames - a.frames;
	const per = (k) => (b[k] - a[k]) / frames;
	const label = `${order} ${n}x${amount}`;
	console.log(`COUNT ${label}: ${per('reads').toFixed(2)} read-backs/frame (${per('waits').toFixed(2)} that wait), ${Math.round(per('read'))} B read/frame, ${Math.round(per('upload'))} B uploaded/frame, ${warnings.length} console warnings (${frames} frames)`);
	check(b.waits === 0, `${label}: ${b.waits} read-backs of data the GPU may still be writing, none expected`);
	check(warnings.length === 0, `${label}: ${warnings.length} console warnings, none expected${warnings.length ? ` (${warnings[0].slice(0, 120)})` : ''}`);
	if (order === 'depth') {
		check(per('reads') > 0.3 && per('reads') < 1.01, `${label}: the order is read back, in one call for all systems (${per('reads').toFixed(2)} a frame)`);
		check(per('read') <= 12 * n * amount && per('upload') <= 4.5 * n * amount, `${label}: at most 12 B read and 4 B uploaded a particle`);
	} else {
		check(per('reads') === 0, `${label}: no read-back (${per('reads').toFixed(2)} a frame)`);
	}
}

const diff = (a, b) => {
	let off = 0;
	let drawn = 0;
	for (let i = 0; i < a.data.length; i += 4) {
		let d = 0;
		for (let k = 0; k < 3; k++) {
			d = Math.max(d, Math.abs(a.data[i + k] - b.data[i + k]));
		}
		if (Math.abs(b.data[i] - b.data[0]) + Math.abs(b.data[i + 1] - b.data[1]) > 4) {
			drawn++;
		}
		if (d > 8) {
			off++;
		}
	}
	return { off: off / (a.width * a.height), drawn: drawn / (a.width * a.height) };
};

if (!flag('counts-only')) {
	const percent = (v) => `${(v * 100).toFixed(2)}%`;
	// Every frame must equal Forward+'s, the first one after the camera jumped included: the order is sorted anew from
	// positions, which no camera changes.
	for (const name of ['depth', 'reverse', 'reverse2d', 'align', 'cams']) {
		const { page } = await open(`mode=shot&case=${name}`);
		const pictures = await page.evaluate(() => window.__shots);
		await page.close();
		for (const [shot, data] of Object.entries(pictures)) {
			const png = Buffer.from(data, 'base64');
			if (shots) {
				writeFileSync(`${shots}/${name}_${shot}.png`, png);
			}
			const d = diff(decodePng(png), decodePng(readFileSync(`${arg('reference')}/${name}_${shot}.png`)));
			const text = `${name} ${shot}: as Forward+ draws it (${percent(d.off)} of pixels differ, ${percent(d.drawn)} drawn)`;
			// Of the pixels drawn, at most one in fifty may differ: edges.
			check(d.drawn > 0.03 && d.off < d.drawn * 0.02, text);
		}
	}
}
if (!flag('counts-only')) {
	for (const file of readdirSync(arg('reference')).filter((f) => f.endsWith('.png'))) {
		const path = `${arg('native-gl')}/${file}`;
		const d = existsSync(path) && diff(decodePng(readFileSync(path)), decodePng(readFileSync(`${arg('reference')}/${file}`)));
		// llvmpipe differs in a few quads from the card, the same with the old draw code.
		const text = `native Compatibility ${file}: ${d ? `${(d.off * 100).toFixed(2)}% of pixels differ` : 'no picture'}`;
		// Native GL keeps the old view depth sort, which draws the frame before's records: a system that is also camera
		// aligned lags there, so these two show the other camera's or the earlier alignment. Only printed.
		if (d && ['cams_a.png', 'cams_snap.png'].includes(file)) {
			console.log(`INFO ${text}`);
			continue;
		}
		check(d && d.off < d.drawn * 0.04, text);
	}
}
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 5).join(' | ')}` : ''}`);

await browser.close();
server.close();
console.log(failed ? `gl_particle_order: ${failed} FAILED` : 'gl_particle_order: passed');
process.exit(failed ? 1 : 0);
