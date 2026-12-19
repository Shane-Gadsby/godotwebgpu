// The picture pane in an editor that draws nothing (--headless: no window, the dummy renderer): every command that needs a picture says why
// it has none and answers, and the rest of the page goes on working. Run by run.sh with the editor started headless.
//   node screencast_headless_test.mjs <CDP_TEST_DIR>
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, wsConnect } from './cdp_client.mjs';

async function main() {
	ctx.port = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8')).port;
	ctx.target = JSON.parse((await get('/json/list')).body)[0].id;
	const r = await wsConnect();
	if (!r.ws) throw new Error('no upgrade');
	const ws = r.ws;
	for (const d of ['DOM', 'Page', 'Performance']) await ws.rpc(d + '.enable', {});
	const t0 = Date.now();
	const start = await ws.rpc('Page.startScreencast', { format: 'jpeg' });
	check('a screencast of a process that draws nothing is refused, and says why', start.error?.message.includes('headless') && Date.now() - t0 < 3000, JSON.stringify(start));
	const shot = await ws.rpc('Page.captureScreenshot', {});
	check('so is a screenshot', shot.error?.message.includes('headless'), JSON.stringify(shot));
	await sleep(1000);
	check('nothing was sent or read back', !ws.events.some((e) => e.method === 'Page.screencastFrame') && (await ws.rpc('Performance.getMetrics', {})).result.metrics.find((m) => m.name === 'ScreencastSamples').value === 0);
	check('the pointer and keys still go to the page', !(await ws.rpc('Input.emulateTouchFromMouseEvent', { type: 'mouseMoved', x: 50, y: 50, button: 'none' })).error && !(await ws.rpc('Input.dispatchKeyEvent', { type: 'keyDown', windowsVirtualKeyCode: 65, key: 'a', text: 'a' })).error);
	check('and the rest answers', !(await ws.rpc('DOM.getDocument', { depth: 1 })).error && !(await ws.rpc('Page.getLayoutMetrics', {})).error);
	await editor({ cmd: 'quit' });
	console.log(`[CDP-TEST] screencast headless: ${stats.passes} passed, ${stats.failures} failed`);
	process.exit(stats.failures);
}

main().catch(async (e) => {
	console.log('[CDP-TEST] FAIL the test itself broke: ' + (e.stack || e));
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(99);
});
