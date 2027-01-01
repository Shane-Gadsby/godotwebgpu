// The WebGL 2 export draws a frame only when the picture can have changed (task 833): GL draw calls per animation frame and
// pictures, for an idle scene, for everything which animates without a call to the RenderingServer, and for what ends idleness
// (a key, a resize, `await frame_post_draw`). The control export has the setting off and draws every frame.
//
//   run.sh <webgl template zip> <work dir> [editor]      (exports ./project twice, then runs this under xvfb-run)
//   node run.mjs --on <site> --off <site> [--browser chrome|firefox]
import { serve, arg, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome, launchFirefox } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const which = arg('browser', 'chrome');
const sites = { on: await serve(arg('on')), off: await serve(arg('off')) };
const browser = which === 'firefox'
	? await launchFirefox({ headless: false, webgpu: false })
	: await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const init = () => {
	window.__draws = 0;
	window.__frames = 0;
	for (const n of ['drawArrays', 'drawElements', 'drawArraysInstanced', 'drawElementsInstanced', 'drawRangeElements', 'blitFramebuffer', 'clear', 'clearBufferfv']) {
		const real = WebGL2RenderingContext.prototype[n];
		WebGL2RenderingContext.prototype[n] = function (...a) {
			window.__draws++;
			return real.apply(this, a);
		};
	}
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => {
		window.__frames++;
		cb(t);
	});
};

const failures = [];
const check = (ok, what) => {
	console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`);
	if (!ok) {
		failures.push(what);
	}
};

async function open(site, mode) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 }, deviceScaleFactor: 1 });
	page.errors = [];
	page.on('pageerror', (e) => page.errors.push(e.message));
	page.on('console', (m) => {
		if (m.type() === 'error' && !m.text().startsWith('Failed to load resource')) {
			page.errors.push(m.text());
		}
	});
	await page.addInitScript(init);
	await page.goto(`${sites[site].url}index.html?mode=${mode}`);
	await page.waitForFunction(() => window.idleState === 'ready', null, { timeout: 120000 });
	await sleep(1500);
	return page;
}

// GL draw calls per animation frame over `ms`.
async function rate(page, ms = 1500) {
	const a = await page.evaluate(() => [window.__draws, window.__frames]);
	await sleep(ms);
	const b = await page.evaluate(() => [window.__draws, window.__frames]);
	return { per: +((b[0] - a[0]) / Math.max(b[1] - a[1], 1)).toFixed(2), frames: b[1] - a[1] };
}

// --shots <dir> keeps the last screenshot of each mode, to see what a failure saw.
const shots = arg('shots', '');
const shoot = async (page, name) => decodePng(await page.screenshot(shots && name ? { path: `${shots}/${name}.png` } : {}));
const pixel = (shot, x, y) => [...shot.data.slice((y * shot.width + x) * 4, (y * shot.width + x) * 4 + 3)];
const near = (got, want) => got.every((v, k) => Math.abs(v - want[k]) < 40);
const is = (shot, x, y, want, what) => check(near(pixel(shot, x, y), want), `${what}: pixel ${x},${y} is ${pixel(shot, x, y)} (want ${want})`);
const RED = [255, 0, 0];
const GREEN = [0, 255, 0];
const BACK = [26, 26, 26];

async function done(page, mode) {
	check(page.errors.length === 0, `${mode}: no console errors ${page.errors.slice(0, 3).join(' | ')}`);
	await page.close();
}

// Idle: nothing drawn, the picture kept; with the setting off the same scene draws every frame.
for (const site of ['off', 'on']) {
	const page = await open(site, 'static');
	const r = await rate(page, 2000);
	console.log(`static, setting ${site}: ${r.per} GL draw calls per frame over ${r.frames} frames`);
	check(r.frames > 30, `the main loop runs (${r.frames} frames)`);
	check(site === 'on' ? r.per === 0 : r.per > 1, site === 'on' ? 'nothing is drawn on an idle scene' : 'the control draws every frame');
	let shot = await shoot(page);
	is(shot, 100, 100, RED, `static ${site}`);
	is(shot, 500, 100, GREEN, `static ${site}`);
	is(shot, 250, 230, [0, 0, 255], `static ${site} (SubViewport)`);
	// Input wakes it: the green box moves down.
	await page.keyboard.press('a');
	await sleep(500);
	shot = await shoot(page);
	is(shot, 500, 280, GREEN, `static ${site} after a key`);
	is(shot, 500, 80, BACK, `static ${site} after a key`);
	if (site === 'on') {
		check((await rate(page)).per === 0, 'idle again after the key');
		// A resize clears the canvas, so it must be drawn again.
		await page.setViewportSize({ width: 800, height: 450 });
		await sleep(700);
		shot = await shoot(page);
		is(shot, 125, 125, RED, 'after a resize');
		check((await rate(page)).per === 0, 'idle again after the resize');
		await page.keyboard.press('w');
		await sleep(700);
		check((await page.evaluate(() => window.idleEvents)).includes('drawn'), 'await RenderingServer.frame_post_draw returns on an idle scene');
	}
	await done(page, `static ${site}`);
}

// Animation without a call to the RenderingServer: each must go on drawing, and the picture change.
const ANIMATED = {
	time2d: [240, 200, 160, 120],
	time3d: [240, 200, 160, 120],
	particles2d: [240, 190, 160, 140],
	cpuparticles: [240, 190, 160, 140],
	particles3d: [200, 100, 240, 200],
	animated_texture: [240, 200, 160, 120],
	accumulate: [240, 200, 160, 120],
};
const changed = (a, b, [x0, y0, w, h]) => {
	let n = 0;
	for (let y = y0; y < y0 + h; y++) {
		for (let x = x0; x < x0 + w; x++) {
			n += near(pixel(a, x, y), pixel(b, x, y)) ? 0 : 1;
		}
	}
	return n;
};
for (const [mode, region] of Object.entries(ANIMATED)) {
	const page = await open('on', mode);
	// Several shots, so that no animation comes back to where it was at just the time of the second one.
	const first = await shoot(page, `${mode}_first`);
	const r = await rate(page, 500);
	let n = changed(first, await shoot(page, mode), region);
	for (let i = 0; i < 2; i++) {
		await sleep(330);
		n = Math.max(n, changed(first, await shoot(page), region));
	}
	console.log(`${mode}: ${r.per} GL draw calls per frame, ${n} pixels changed`);
	// AnimatedTexture draws only when its frame changes.
	check(mode === 'animated_texture' || r.per > 0.5, `${mode} goes on drawing`);
	check(n > 100, `${mode} moves on screen`);
	await done(page, mode);
}

{
	const page = await open('on', 'clock');
	await sleep(2500);
	check((await rate(page, 500)).per === 0, 'clock: idle while hidden');
	await page.keyboard.press('g');
	await sleep(400);
	const red = pixel(await shoot(page), 320, 260)[0];
	// Loaded, settled 1.5 s and waited 3 s: TIME is past 4 s only if it counted the frames which were not drawn.
	check(red > 100, `clock: TIME counted while idle (${(red / 25.5).toFixed(1)} s)`);
	await done(page, 'clock');
}

{
	const page = await open('on', 'notifier');
	await page.keyboard.press('a');
	await sleep(1000);
	const events = await page.evaluate(() => window.idleEvents);
	check(events.includes('exited'), `notifier: screen_exited arrives (${events})`);
	check((await rate(page)).per === 0, 'notifier: idle afterwards');
	await done(page, 'notifier');
}

await browser.close();
sites.on.server.close();
sites.off.server.close();
console.log(failures.length ? `web idle frames: ${failures.length} FAILED` : 'web idle frames: passed');
process.exit(failures.length ? 1 : 0);
