// Does the display in the environment present on the card, uncapped? A headed Chrome clears a full-window WebGL 2 canvas
// every animation frame and the mean interval is taken. It needs no export and no file of the job's, so it says the same
// about the display whatever the job measures.
//   node probe.mjs [--playwright <playwright/index.mjs>] [--limit 8] [--size 1920x1080] [--measure 2000]
// Prints one JSON line. Exit 0: on the card and faster than the limit. 1: capped, copying or on a software renderer.
// 76: the probe itself could not run (no Playwright, no Chrome, no WebGL 2).
import { pathToFileURL } from 'node:url';
import { launchChrome } from '../launch.mjs';

const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i < 0 ? d : process.argv[i + 1]; };
const [width, height] = arg('size', '1920x1080').split('x').map(Number);
let browser;
let code = 76;
try {
	const pw = arg('playwright', '') ? await import(pathToFileURL(arg('playwright', '')).href) : undefined;
	browser = await launchChrome({ mode: 'real', headless: false, uncapped: true, webglOnGpu: true, pw: pw?.default || pw });
	const page = await browser.newPage({ viewport: { width, height } });
	await page.setContent(`<body style="margin:0"><canvas width="${width}" height="${height}"></canvas></body>`);
	const r = await page.evaluate(async (ms) => {
		const gl = document.querySelector('canvas').getContext('webgl2');
		const info = gl.getExtension('WEBGL_debug_renderer_info');
		let frames = 0;
		const draw = () => { gl.clearColor((frames % 60) / 60, 0, 0, 1); gl.clear(gl.COLOR_BUFFER_BIT); frames++; requestAnimationFrame(draw); };
		requestAnimationFrame(draw);
		await new Promise((done) => setTimeout(done, 1000));
		const first = frames, start = performance.now();
		await new Promise((done) => setTimeout(done, ms));
		return { frame_ms: (performance.now() - start) / Math.max(frames - first, 1), renderer: info ? gl.getParameter(info.UNMASKED_RENDERER_WEBGL) : '', visibility: document.visibilityState };
	}, +arg('measure', 2000));
	const card = !/llvmpipe|swiftshader|software/i.test(r.renderer);
	code = card && r.frame_ms < +arg('limit', 8) ? 0 : 1;
	console.log(JSON.stringify({ ...r, frame_ms: +r.frame_ms.toFixed(3), ok: code === 0 }));
} catch (e) {
	console.error('probe.mjs: ' + e.message);
}
await browser?.close().catch(() => {});
process.exit(code);
