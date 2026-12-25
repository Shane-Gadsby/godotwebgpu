// The size of a web export's canvas: the ceilings on a canvas that follows the window (html/canvas_max_pixel_ratio and
// canvas_max_pixels), no DOM reads on a frame in which nothing about the size changed, and one reallocation per resize.
//
//   run.sh <webgl template zip> <work dir> [editor]      (exports ./project four ways, then runs this under xvfb-run)
//   node run.mjs --dir <work dir> [--counts-only]
//
// --counts-only prints the sizes and counts and checks nothing (for a template without the change).
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });
const failures = [];
const check = (ok, what) => {
	if (flag('counts-only')) {
		return;
	}
	console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`);
	if (!ok) {
		failures.push(what);
	}
};

// Counts what the page's scripts read of the canvas's size and its surroundings, and every size the canvas is given.
const init = () => {
	const c = window.__count = { reads: 0, sets: 0 };
	const wrap = (object, name) => {
		let owner = object;
		while (owner && !Object.getOwnPropertyDescriptor(owner, name)) {
			owner = Object.getPrototypeOf(owner);
		}
		const d = Object.getOwnPropertyDescriptor(owner, name);
		Object.defineProperty(object, name, {
			configurable: true,
			enumerable: d.enumerable,
			get() {
				c.reads++;
				return d.get ? d.get.call(this) : d.value;
			},
			set(v) {
				if (name === 'width' && this instanceof HTMLCanvasElement && this.id === 'canvas') {
					c.sets++;
				}
				if (d.set) {
					d.set.call(this, v);
				}
			},
		});
	};
	['innerWidth', 'innerHeight', 'devicePixelRatio'].forEach((n) => wrap(window, n));
	wrap(Document.prototype, 'fullscreenElement');
	wrap(HTMLElement.prototype, 'style');
	wrap(HTMLCanvasElement.prototype, 'width');
	wrap(HTMLCanvasElement.prototype, 'height');
	window.__queries = [];
	const match = window.matchMedia.bind(window);
	window.matchMedia = (q) => {
		const list = match(q);
		window.__queries.push(list);
		return list;
	};
	window.__frames = 0;
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => {
		window.__frames++;
		cb(t);
	});
};

// The counters read the canvas themselves, so they are fetched before the size is.
const counts = (page) => page.evaluate(() => ({ ...window.__count, frames: window.__frames }));
const sizes = (page) => page.evaluate(() => {
	const c = document.getElementById('canvas');
	// offsetWidth, not the bounding box: the default shell scales a project-sized canvas with a CSS transform.
	return { canvas: [c.width, c.height], css: [c.offsetWidth, c.offsetHeight], state: window.canvasState };
});
const same = (a, b) => a[0] === b[0] && a[1] === b[1];

async function open(name, viewport, dpr) {
	const { server, url } = await serve(`${arg('dir')}/${name}/site`);
	const page = await browser.newPage({ viewport, deviceScaleFactor: dpr });
	const errors = [];
	page.on('pageerror', (e) => errors.push(e.message));
	await page.addInitScript(init);
	await page.goto(`${url}index.html`);
	await page.waitForFunction(() => window.canvasState, null, { timeout: 120000 });
	await sleep(1000);
	return {
		page, errors, close: async () => {
			await page.close();
			server.close();
		},
	};
}

// The red box at the top left and the green one at the bottom right both show: the picture covers the window.
async function checkPicture(page, what) {
	const shot = decodePng(await page.screenshot({ scale: 'css' }));
	const at = (x, y) => [...shot.data.subarray((y * shot.width + x) * 4, (y * shot.width + x) * 4 + 3)];
	const [a, b] = [at(8, 8), at(shot.width - 9, shot.height - 9)];
	check(a[0] > 200 && a[1] < 60 && b[1] > 200 && b[0] < 60, `${what}: both corners are drawn (${a} and ${b})`);
}

// name, viewport, device pixel ratio, expected canvas size
const CASES = [
	['auto', { width: 1280, height: 720 }, 1, [1280, 720]],
	['auto', { width: 1280, height: 720 }, 2, [1920, 1080]],
	['auto', { width: 1280, height: 720 }, 3, [1920, 1080]],
	['auto', { width: 390, height: 844 }, 3, [780, 1688]],
	['none', { width: 1280, height: 720 }, 2, [2560, 1440]],
	['none', { width: 1280, height: 720 }, 3, [3840, 2160]],
	['own', { width: 800, height: 600 }, 2, [1000, 750]],
	['project', { width: 800, height: 600 }, 2, [640, 360]],
];
for (const [name, viewport, dpr, want] of CASES) {
	const t = await open(name, viewport, dpr);
	const a = await counts(t.page);
	await sleep(1500);
	const b = await counts(t.page);
	const s = await sizes(t.page);
	const frames = Math.max(b.frames - a.frames, 1);
	const reads = (b.reads - a.reads) / frames;
	const what = `${name} ${viewport.width}x${viewport.height} at ratio ${dpr}`;
	console.log(`${what}: canvas ${s.canvas.join('x')} (${s.canvas[0] * s.canvas[1]} px), css ${s.css.join('x')}, screen_get_scale ${+s.state.scale.toFixed(3)}, `
		+ `${+reads.toFixed(2)} DOM reads a frame over ${frames} frames, ${b.sets - a.sets} sizes set`);
	check(same(s.canvas, want), `${what}: canvas is ${want.join('x')}`);
	check(same(s.state.size, s.canvas), `${what}: the window is the canvas's size (${s.state.size.join('x')})`);
	check(same(s.css, name === 'project' ? [320, 180] : [viewport.width, viewport.height]), `${what}: css size ${s.css.join('x')}`);
	check(frames > 30 && reads === 0, `${what}: no DOM reads on a steady frame`);
	if (name !== 'project') {
		await checkPicture(t.page, what);
		// A press near the bottom right corner arrives in canvas pixels.
		await t.page.mouse.click(viewport.width - 10, viewport.height - 10);
		await sleep(300);
		const press = await t.page.evaluate(() => window.lastPress);
		const expect = [(viewport.width - 10) * want[0] / viewport.width, (viewport.height - 10) * want[1] / viewport.height];
		check(press && Math.abs(press[0] - expect[0]) < 2 && Math.abs(press[1] - expect[1]) < 2, `${what}: a press arrives at ${press}, want ${expect.map(Math.round)}`);
	}
	check(t.errors.length === 0, `${what}: no page errors ${t.errors.slice(0, 3).join(' | ')}`);
	await t.close();
}

// Resizing the window, changing only the ratio, and a script resizing the canvas.
{
	const t = await open('auto', { width: 800, height: 600 }, 1);
	const step = async (what, act, want) => {
		const a = await counts(t.page);
		await act();
		await sleep(800);
		const b = await counts(t.page);
		const s = await sizes(t.page);
		console.log(`${what}: canvas ${s.canvas.join('x')}, window ${s.state.size.join('x')}, canvas width set ${b.sets - a.sets} time(s)`);
		check(same(s.canvas, want) && same(s.state.size, want), `${what}: canvas and window are ${want.join('x')}`);
		return b.sets - a.sets;
	};
	check(await step('resize', () => t.page.setViewportSize({ width: 1000, height: 700 }), [1000, 700]) === 1, 'resize: one reallocation');
	await checkPicture(t.page, 'resize');
	check(await step('second resize', () => t.page.setViewportSize({ width: 640, height: 480 }), [640, 480]) === 1, 'second resize: one reallocation');
	await checkPicture(t.page, 'second resize');
	// A window moved to another monitor changes its ratio with no resize, only the resolution query's change. Chrome's
	// emulation changes the ratio and sends neither, so the event is sent here, to the query the engine listens to.
	const cdp = await t.page.context().newCDPSession(t.page);
	await step('ratio 2', async () => {
		await cdp.send('Emulation.setDeviceMetricsOverride', { width: 640, height: 480, deviceScaleFactor: 2, mobile: false });
		await t.page.evaluate(() => window.__queries.filter((q) => q.media.includes('resolution')).at(-1).dispatchEvent(new Event('change')));
	}, [1280, 960]);
	check(await t.page.evaluate(() => window.__queries.filter((q) => q.media.includes('resolution')).at(-1).media.includes('2dppx')), 'ratio 2: the new ratio is watched');
	await checkPicture(t.page, 'ratio 2');
	// The screenshot puts the ratio back to 1, this time with Chrome's own change event.
	await sleep(800);
	const back = await sizes(t.page);
	check(same(back.canvas, [640, 480]) && same(back.state.size, [640, 480]), `ratio back to 1: canvas ${back.canvas.join('x')}`);
	await step('a script resizes the canvas', () => t.page.evaluate(() => {
		document.getElementById('canvas').width = 100;
	}), [640, 480]);
	await checkPicture(t.page, 'a script resizes the canvas');
	check(t.errors.length === 0, `resizes: no page errors ${t.errors.slice(0, 3).join(' | ')}`);
	await t.close();
}

// At the project's own window size there is no ceiling; in fullscreen the canvas follows the screen, so there is.
{
	const t = await open('project', { width: 1280, height: 720 }, 3);
	const before = await sizes(t.page);
	await t.page.evaluate(() => document.getElementById('canvas').requestFullscreen());
	await sleep(1500);
	const after = await sizes(t.page);
	const inner = await t.page.evaluate(() => [window.innerWidth, window.innerHeight]);
	console.log(`project at ratio 3: canvas ${before.canvas.join('x')}, in fullscreen ${after.canvas.join('x')} on ${inner.join('x')}`);
	check(same(before.canvas, [640, 360]), 'project at ratio 3: the project\'s window size');
	check(after.canvas[0] * after.canvas[1] <= 1920 * 1080 && after.canvas[0] > 1000 && same(after.state.size, after.canvas), 'fullscreen: under the ceiling, and the window follows');
	await t.page.evaluate(() => document.exitFullscreen());
	await sleep(1500);
	check(same((await sizes(t.page)).canvas, [640, 360]), 'leaving fullscreen: the project\'s window size again');
	await t.close();
}

await browser.close();
console.log(failures.length ? `web canvas size: ${failures.length} FAILED` : 'web canvas size: passed');
process.exit(failures.length ? 1 : 0);
