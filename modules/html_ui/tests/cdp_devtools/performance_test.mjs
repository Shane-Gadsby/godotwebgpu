// Performance in the UI main screen's DevTools listener (modules/html_ui/editor/cdp, board task 433), by the raw client of cdp_client.mjs
// against a windowed editor with animations.html open (its animations keep the page updating): the Performance domain's counters, a
// recording through Tracing (the events the Performance panel reads: processes, the frame, and per update RunTask with UpdateLayoutTree,
// Layout, PrePaint and Paint inside), the Profiler's empty profile, and Overlay.setShowPaintRects switching the view's paint flashing.
//   node performance_test.mjs <CDP_TEST_DIR>
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, open, alive } from './cdp_client.mjs';

const DRAW_NONE = 0, DRAW_PAINT_FLASH = 2;

async function main() {
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	ctx.port = ready.port;
	ctx.target = JSON.parse((await get('/json/list')).body)[0].id;
	const ws = await open();
	const metrics = async () => Object.fromEntries(((await ws.rpc('Performance.getMetrics', {})).result?.metrics || []).map((m) => [m.name, m.value]));

	// 1. Counters.
	let r = await ws.rpc('Performance.getMetrics', {});
	check('getMetrics before enable is an error', !!r.error, JSON.stringify(r));
	r = await ws.rpc('Performance.enable', {});
	check('Performance.enable answers', !r.error, JSON.stringify(r));
	const m0 = await metrics();
	check('the browser\'s metric names are there', ['Timestamp', 'Documents', 'Frames', 'JSEventListeners', 'Nodes', 'LayoutCount', 'RecalcStyleCount', 'LayoutDuration', 'RecalcStyleDuration', 'ScriptDuration', 'TaskDuration'].every((n) => n in m0), Object.keys(m0).join());
	check('one document and one frame', m0.Documents === 1 && m0.Frames === 1);
	check('the nodes of the page are counted', m0.Nodes > 10, String(m0.Nodes));
	check('the preview\'s own extra rows are there', ['DisplayListDuration', 'PaintDuration', 'PaintCount', 'UpdateCount', 'Elements', 'LayoutBoxes', 'DisplayOps'].every((n) => n in m0));
	await sleep(1500);
	const m1 = await metrics();
	check('the animations keep the updates coming: the update, layout, style and paint counters grow', m1.UpdateCount > m0.UpdateCount && m1.LayoutCount > m0.LayoutCount && m1.RecalcStyleCount > m0.RecalcStyleCount && m1.PaintCount > m0.PaintCount, JSON.stringify([m0.UpdateCount, m1.UpdateCount, m0.LayoutCount, m1.LayoutCount]));
	check('...and the durations with them', m1.TaskDuration > m0.TaskDuration && m1.PaintDuration > m0.PaintDuration && m1.LayoutDuration >= m0.LayoutDuration);
	check('the task is the sum of its stages', Math.abs(m1.TaskDuration - (m1.RecalcStyleDuration + m1.LayoutDuration + m1.DisplayListDuration + m1.PaintDuration)) < 1e-6, JSON.stringify(m1));
	check('the timestamp moves on', m1.Timestamp > m0.Timestamp);
	check('no script runs in the preview', m1.ScriptDuration === 0);
	// A second client's counters are its own.
	const ws2 = await open();
	await ws2.rpc('Performance.enable', {});
	const other = Object.fromEntries(((await ws2.rpc('Performance.getMetrics', {})).result?.metrics || []).map((m) => [m.name, m.value]));
	check('a second client counts from when it enabled the domain', other.UpdateCount < m1.UpdateCount, JSON.stringify([other.UpdateCount, m1.UpdateCount]));
	ws2.end();

	// 2. A recording.
	const chunks = () => ws.events.filter((m) => m.method === 'Tracing.dataCollected');
	check('Tracing.getCategories answers', !!(await ws.rpc('Tracing.getCategories', {})).result?.categories);
	r = await ws.rpc('Tracing.start', { transferMode: 'ReportEvents', traceConfig: { includedCategories: ['devtools.timeline'] } });
	check('Tracing.start answers', !r.error, JSON.stringify(r));
	r = await ws.rpc('Tracing.start', {});
	check('starting a second recording is an error', !!r.error);
	await sleep(1500);
	// The Performance monitor opened while a recording runs: its counters start again, the recording keeps its start.
	await sleep(200);
	await ws.rpc('Performance.enable', {});
	await sleep(200);
	r = await ws.rpc('Tracing.end', {});
	check('Tracing.end answers', !r.error, JSON.stringify(r));
	await ws.until(() => ws.events.some((m) => m.method === 'Tracing.tracingComplete'), 5000);
	const complete = ws.events.find((m) => m.method === 'Tracing.tracingComplete');
	check('tracingComplete follows the data, with no loss', complete?.params?.dataLossOccurred === false, JSON.stringify(complete));
	const events = chunks().flatMap((m) => m.params.value);
	const named = (n) => events.filter((e) => e.name === n);
	check('the recording has events', events.length > 50, String(events.length));
	check('the renderer and its main thread are named', named('process_name').some((e) => e.args.name === 'Renderer') && named('thread_name').some((e) => e.args.name === 'CrRendererMain'));
	const started = named('TracingStartedInBrowser')[0];
	check('Performance.enable in a recording keeps its start time', started?.ts > 0, JSON.stringify(started?.ts));
	check('TracingStartedInBrowser names the frame and its url', started?.args?.data?.frames?.[0]?.url?.endsWith('animations.html') && started.args.data.frames[0].frame, JSON.stringify(started));
	const tasks = named('RunTask'), layouts = named('Layout'), paints = named('Paint'), styles = named('UpdateLayoutTree');
	check('a RunTask, a style recalculation and a PrePaint for each update', tasks.length > 10 && styles.length === tasks.length && named('PrePaint').length === tasks.length, JSON.stringify([tasks.length, styles.length]));
	check('layouts and paints are in the recording', layouts.length > 5 && paints.length > 5, JSON.stringify([layouts.length, paints.length]));
	check('a layout says how much of the page it laid out', layouts.every((e) => e.args.beginData.totalObjects > 3 && typeof e.args.beginData.partialLayout === 'boolean' && e.args.endData.root.length === 8));
	check('an animation\'s layouts are partial ones', layouts.some((e) => e.args.beginData.partialLayout === true));
	check('a paint has its clip and frame', paints.every((e) => e.args.data.clip.length === 8 && e.args.data.frame === started.args.data.frames[0].frame));
	const stage = events.filter((e) => e.ph === 'X');
	check('every duration event has pid, tid, ts and dur', stage.every((e) => e.pid === 200 && e.tid === 201 && Number.isInteger(e.ts) && Number.isInteger(e.dur) && e.dur >= 0));
	let ok = true, prevent = 0;
	for (const t of tasks) { if (t.ts < prevent) ok = false; prevent = t.ts + t.dur; }
	check('the tasks do not overlap', ok);
	let nested = true;
	for (const e of events.filter((e) => ['UpdateLayoutTree', 'Layout', 'PrePaint', 'Paint'].includes(e.name))) {
		const task = tasks.find((t) => e.ts >= t.ts && e.ts + e.dur <= t.ts + t.dur + 1);
		if (!task) nested = false;
	}
	check('each stage lies inside the task of its update', nested);
	r = await ws.rpc('Tracing.end', {});
	check('ending a recording that is not running is an error', !!r.error);
	check('Tracing.requestMemoryDump is refused with a reason', !!(await ws.rpc('Tracing.requestMemoryDump', {})).error);
	await ws.rpc('Profiler.setSamplingInterval', { interval: 100 });
	await ws.rpc('Profiler.start', {});
	r = await ws.rpc('Profiler.stop', {});
	check('the Profiler gives a profile with a root and no samples', r.result?.profile?.nodes?.length === 1 && r.result.profile.samples.length === 0, JSON.stringify(r).slice(0, 200));

	// 3. Paint flashing.
	let dd = await editor({ cmd: 'debug_draw' });
	check('paint flashing is off to begin with', dd.draw === DRAW_NONE, JSON.stringify(dd));
	r = await ws.rpc('Overlay.setShowPaintRects', {});
	check('setShowPaintRects wants a result', !!r.error);
	r = await ws.rpc('Overlay.setShowPaintRects', { result: true });
	check('setShowPaintRects true answers', !r.error, JSON.stringify(r));
	dd = await editor({ cmd: 'debug_draw' });
	check('...and the preview flashes what it paints', dd.draw === DRAW_PAINT_FLASH, JSON.stringify(dd));
	if (process.env.SHOTS) { await sleep(300); await editor({ cmd: 'screenshot', path: path.join(process.env.SHOTS, 'paint_rects.png') }); }
	r = await ws.rpc('Overlay.setShowPaintRects', { result: false });
	dd = await editor({ cmd: 'debug_draw' });
	check('setShowPaintRects false puts it back', !r.error && dd.draw === DRAW_NONE, JSON.stringify(dd));
	await ws.rpc('Overlay.setShowPaintRects', { result: true });
	ws.end();
	await sleep(800);
	dd = await editor({ cmd: 'debug_draw' });
	check('the last client leaving turns the flashing off', dd.draw === DRAW_NONE, JSON.stringify(dd));
	await alive('the end of the performance test');
}

main().then(() => { console.log(`[CDP-TEST] SUMMARY ${stats.passes} passed, ${stats.failures} failed`); process.exit(stats.failures ? 1 : 0); }).catch((e) => { console.log('[CDP-TEST] FAIL crashed ' + (e && e.stack || e)); process.exit(1); });
