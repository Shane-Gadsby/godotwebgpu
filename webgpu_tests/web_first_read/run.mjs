// The first read of the root viewport's texture in a WebGL 2 export with the default settings (card 1092): Direct To
// Screen is on by default there, so the picture was never in a texture when the first read asks for it.
//
//   run.sh <webgl template zip> <work dir> [editor]      (exports ./project, then runs this under xvfb-run)
//   node run.mjs --dir <site>
import { serve, arg, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });
let failed = 0;
const check = (ok, what) => {
	console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`);
	failed += ok ? 0 : 1;
};
// ready: before the first frame; idle: after frames stopped being drawn; post: after await frame_post_draw;
// sync: get_image() after await frame_post_draw.
for (const mode of ['ready', 'idle', 'post', 'sync']) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 }, deviceScaleFactor: 1 });
	const errors = [];
	page.on('pageerror', (e) => errors.push(e.message));
	page.on('console', (m) => {
		if (m.type() === 'error' && !m.text().startsWith('Failed to load resource')) {
			errors.push(m.text());
		}
	});
	await page.goto(`${url}index.html?mode=${mode}`);
	const result = await page.waitForFunction(() => window.firstRead, null, { timeout: 60000 }).then((h) => h.jsonValue(), () => 'no answer');
	check(result === 'ok', `${mode}: ${result}`);
	await sleep(200);
	check(errors.length === 0, `${mode}: no console errors ${errors.slice(0, 3).join(' | ')}`);
	await page.close();
}
await browser.close();
server.close();
console.log(failed ? `web first read: ${failed} FAILED` : 'web first read: passed');
process.exit(failed ? 1 : 0);
