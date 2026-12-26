// How the WebGL 2 export presents its frame (task 831): the canvas is an ordinary one (no kept drawing buffer, no depth buffer), a frame
// costs no copy of the canvas, and a frame that draws nothing keeps the last picture.
//
//   run.sh <webgl template zip> <work dir> [editor]      (exports ./project, then runs this under xvfb-run)
//   node run.mjs --dir <site> [--browser chrome|firefox] [--counts-only] [--mutate]
//
// --counts-only prints the context attributes and the calls per frame and checks only the pictures (for a template without the change).
// --mutate clears the canvas from the page before each shot: every picture check must then fail (it proves they can).
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome, launchFirefox } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';
import { PROBES, RECT, checkProbes, compare } from './checks.mjs';

const which = arg('browser', 'chrome');
const { server, url } = await serve(arg('dir'));
const browser = which === 'firefox'
	? await launchFirefox({ headless: false, webgpu: false })
	: await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const COUNTED = ['blitFramebuffer', 'getParameter', 'bindFramebuffer'];
const init = (names) => {
	const c = window.__calls = {};
	for (const n of names) {
		c[n] = 0;
		const real = WebGL2RenderingContext.prototype[n];
		WebGL2RenderingContext.prototype[n] = function (...a) {
			c[n]++;
			return real.apply(this, a);
		};
	}
	const get = HTMLCanvasElement.prototype.getContext;
	HTMLCanvasElement.prototype.getContext = function (...a) {
		const gl = get.apply(this, a);
		if (a[0] === 'webgl2' && gl) {
			window.__gl = gl;
		}
		return gl;
	};
	window.__frames = 0;
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => {
		if (!window.__stopped) {
			window.__frames++;
			cb(t);
		}
	});
};

const failures = [];
const check = (ok, what) => {
	console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`);
	if (!ok) {
		failures.push(what);
	}
};

const RED = [255, 0, 0];
const GREEN = [0, 255, 0];
const BLUE = [0, 0, 255];
const PICTURES = {
	steady: [[160, 120, RED], [480, 120, GREEN], [15, 15, BLUE]],
	disable: [[160, 180, RED], [480, 180, GREEN], [15, 15, BLUE]],
	lowproc: [[160, 180, RED], [480, 180, GREEN], [15, 15, BLUE]],
	offscreen: [[160, 180, RED], [480, 180, GREEN], [15, 15, BLUE]],
	// Each direct mode is compared with the ordinary one before it, which draws the same scene.
	normal2d: PROBES.direct2d,
	direct2d: PROBES.direct2d,
	normal3d: PROBES.direct3d,
	direct3d: PROBES.direct3d,
	normalrect: PROBES.directrect,
	directrect: PROBES.directrect,
};

const shots = {};
for (const [mode, probes] of Object.entries(PICTURES)) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 }, deviceScaleFactor: 1 });
	const errors = [];
	page.on('pageerror', (e) => errors.push(e.message));
	page.on('console', (m) => {
		if (m.type() === 'error' && !m.text().startsWith('Failed to load resource')) {
			errors.push(m.text());
		}
	});
	await page.addInitScript(init, COUNTED);
	await page.goto(`${url}index.html?mode=${mode}`);
	await page.waitForFunction(() => window.presentState === 'ready', null, { timeout: 120000 });
	await sleep(1500);
	const a = await page.evaluate(() => ({ calls: { ...window.__calls }, frames: window.__frames, attrs: window.__gl.getContextAttributes() }));
	await sleep(2000);
	const b = await page.evaluate(() => ({ calls: { ...window.__calls }, frames: window.__frames }));
	const frames = Math.max(b.frames - a.frames, 1);
	const per = Object.fromEntries(COUNTED.map((n) => [n, +((b.calls[n] - a.calls[n]) / frames).toFixed(2)]));
	console.log(`${mode}: ${frames} frames, per frame ${JSON.stringify(per)}`);
	if (mode === 'steady') {
		console.log(`  context ${JSON.stringify(a.attrs)}`);
		if (!flag('counts-only')) {
			check(a.attrs.preserveDrawingBuffer === false, 'the drawing buffer is not preserved');
			check(a.attrs.depth === false, 'the canvas has no depth buffer');
			check(per.blitFramebuffer === 0, 'no blit of the canvas per frame');
			check(per.getParameter === 0, 'no getParameter per frame');
		}
	}
	if (flag('mutate')) {
		// The engine is stopped first, or a mode that draws every frame would paint over the clear.
		await page.evaluate(() => {
			window.__stopped = true;
		});
		await sleep(100);
		await page.evaluate(() => {
			const gl = window.__gl;
			gl.bindFramebuffer(gl.FRAMEBUFFER, null);
			gl.disable(gl.SCISSOR_TEST);
			gl.clearColor(1, 0, 1, 1);
			gl.clear(gl.COLOR_BUFFER_BIT);
		});
		await sleep(100);
	}
	const shot = decodePng(await page.screenshot());
	shots[mode] = shot;
	checkProbes(check, mode, shot, probes);
	if (mode.startsWith('direct')) {
		compare(check, `${mode} against ${mode.replace('direct', 'normal')}`, shot, shots[mode.replace('direct', 'normal')], mode === 'directrect' ? RECT : null);
	}
	check(errors.length === 0, `${mode}: no console errors ${errors.slice(0, 3).join(' | ')}`);
	await page.close();
}
await browser.close();
server.close();
console.log(failures.length ? `web present: ${failures.length} FAILED` : 'web present: passed');
process.exit(failures.length ? 1 : 0);
