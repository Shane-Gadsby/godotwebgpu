// Sources debugging of a running game (board task 671, the spike): the game's GDScript files are the scripts of the Debugger domain, a
// breakpoint set by url stops the game, the stop is a Debugger.paused with the stack and scopes, the steps and resume go to the editor's own
// script debugger, and the page's console still answers while the game is stopped.
import fs from 'node:fs';
import path from 'node:path';
import { check, ctx, stats, sleep, editor, get, wsConnect, DIR } from './cdp_client.mjs';

const PROJECT = process.env.CDP_TEST_PROJECT;
let seq = 0;
// A command of the game's script (project/game.gd), sent without waiting: a game stopped at a breakpoint does not answer until it runs on.
function gameSend(cmd) {
	const n = ++seq;
	fs.writeFileSync(path.join(DIR, 'gcmd.tmp'), JSON.stringify({ ...cmd, seq: n }));
	fs.renameSync(path.join(DIR, 'gcmd.tmp'), path.join(DIR, 'gcmd.json'));
	return n;
}
async function gameAnswer(n, ms = 8000) {
	for (let i = 0; i < ms / 25; i++) {
		await sleep(25);
		try { const r = JSON.parse(fs.readFileSync(path.join(DIR, 'gout.json'), 'utf8')); if (r.seq === n) return r; } catch (e) { /* not yet */ }
	}
	return null;
}
const list = async () => JSON.parse((await get('/json/list')).body);
async function until(f, ms = 15000) { const end = Date.now() + ms; for (;;) { const r = await f(); if (r) return r; if (Date.now() > end) return null; await sleep(100); } }
const props = async (ws, objectId) => (await ws.rpc('Runtime.getProperties', { objectId, ownProperties: false, accessorPropertiesOnly: false, nonIndexedPropertiesOnly: false, generatePreview: true })).result?.result ?? [];
const value = (rows, name) => rows.find((r) => r.name === name)?.value?.value;

async function main() {
	ctx.port = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8')).port;
	await editor({ cmd: 'play' });
	const hud = await until(async () => (await list()).find((t) => t.title.startsWith('Game:') && t.title.includes('game.html')));
	if (!hud) throw new Error('no game in the list');
	const r = await wsConnect({ id: hud.id });
	const ws = r.ws;
	for (const d of ['Runtime', 'Log', 'Page']) await ws.rpc(d + '.enable', {});
	const heroUrl = 'file://' + path.join(PROJECT, 'hero.gd');

	// What the frontend does when it opens: it waits for the debugger, pauses, and lets the page run (the pause is not a stop).
	await ws.rpc('Page.waitForDebugger', {});
	const enabled = await ws.rpc('Debugger.enable', { maxScriptsCacheSize: 10000000 });
	check('Debugger.enable is answered', !!enabled.result?.debuggerId, JSON.stringify(enabled));
	const scripts = await until(async () => ws.events.filter((e) => e.method === 'Debugger.scriptParsed').map((e) => e.params), 4000);
	await sleep(300);
	const parsed = ws.events.filter((e) => e.method === 'Debugger.scriptParsed').map((e) => e.params);
	const hero = parsed.find((s) => s.url === heroUrl);
	check('the project\'s GDScript files are the Sources panel\'s scripts', !!hero && parsed.some((s) => s.url.endsWith('/game.gd')) && parsed.some((s) => s.url.endsWith('/stats.gd')), parsed.map((s) => s.url).join());
	check('a script has an id, a place and a length', !!hero && hero.scriptId === 'gd:res://hero.gd' && hero.startLine === 0 && hero.length > 100, JSON.stringify(hero));
	const source = await ws.rpc('Debugger.getScriptSource', { scriptId: hero.scriptId });
	check('the source of a script is its file', source.result?.scriptSource === fs.readFileSync(path.join(PROJECT, 'hero.gd'), 'utf8'), JSON.stringify(source).slice(0, 200));
	const lines = fs.readFileSync(path.join(PROJECT, 'hero.gd'), 'utf8').split('\n');
	const addGold = lines.findIndex((l) => l.startsWith('func add_gold'));
	const body = addGold + 1; // gold += n, 0-based
	const possible = await ws.rpc('Debugger.getPossibleBreakpoints', { start: { scriptId: hero.scriptId, lineNumber: addGold, columnNumber: 0 }, end: { scriptId: hero.scriptId, lineNumber: body + 1, columnNumber: 0 }, restrictToFunction: false });
	check('only a statement of a function is a place for a breakpoint', JSON.stringify(possible.result?.locations.map((l) => l.lineNumber)) === JSON.stringify([body, body + 1]), JSON.stringify(possible));

	// The pause that comes before the page is let run is not a pause.
	await ws.rpc('Debugger.pause', {});
	await ws.rpc('Runtime.runIfWaitingForDebugger', {});
	await sleep(500);
	check('the pause sent while the page waits does not stop the game', !ws.events.some((e) => e.method === 'Debugger.paused'));
	const free = gameSend({ cmd: 'read', selector: '#title' });
	check('and the game goes on', !!(await gameAnswer(free)));

	// A breakpoint in a file, then the game calls the function.
	const bp = await ws.rpc('Debugger.setBreakpointByUrl', { lineNumber: body, url: heroUrl, columnNumber: 0, condition: '' });
	check('a breakpoint by url is set on that line', !!bp.result?.breakpointId && bp.result.locations?.[0]?.lineNumber === body && bp.result.locations[0].scriptId === hero.scriptId, JSON.stringify(bp));
	// A click on the line of the declaration lands on the first statement, and the frontend asks again for that line and removes the first
	// breakpoint: the line must stay set.
	const early = await ws.rpc('Debugger.setBreakpointByUrl', { lineNumber: addGold, url: heroUrl, columnNumber: 0, condition: '' });
	check('a breakpoint on a line with no statement moves to the next one, with an id of its own', early.result?.locations?.[0]?.lineNumber === body && early.result.breakpointId !== bp.result.breakpointId, JSON.stringify(early));
	await ws.rpc('Debugger.removeBreakpoint', { breakpointId: early.result.breakpointId });
	await sleep(400);
	const at = ws.events.length;
	const call = gameSend({ cmd: 'gold', n: 5 });
	const paused = await ws.waitEvent('Debugger.paused', 8000, at);
	check('the game stops at it, and the client is told', !!paused, 'no Debugger.paused');
	if (!paused) throw new Error('no stop');
	const frames = paused.params.callFrames;
	check('the top frame is the function and its line', frames[0].functionName === 'add_gold' && frames[0].location.lineNumber === body && frames[0].url === heroUrl && frames[0].location.scriptId === hero.scriptId, JSON.stringify(frames[0]));
	check('the stack goes on to the caller', frames.length >= 2 && frames[1].url.endsWith('/game.gd'), JSON.stringify(frames.map((f) => f.functionName + '@' + f.url)));
	check('the stop names its breakpoint', paused.params.hitBreakpoints.includes(bp.result.breakpointId) && paused.params.reason === 'other', JSON.stringify(paused.params.hitBreakpoints));
	check('a frame has the three scopes', frames[0].scopeChain.map((s) => s.type).join() === 'local,closure,global', JSON.stringify(frames[0].scopeChain.map((s) => s.type)));
	const locals = await props(ws, frames[0].scopeChain[0].object.objectId);
	const members = await props(ws, frames[0].scopeChain[1].object.objectId);
	check('the local scope has the arguments of the call', value(locals, 'n') === 5, JSON.stringify(locals.map((x) => x.name)));
	check('the member scope has the object\'s variables', value(members, 'gold') === 120 && value(members, 'label') === 'Hero', JSON.stringify(members.map((x) => [x.name, x.value])));
	const upper = await props(ws, frames[1].scopeChain[0].object.objectId);
	check('another frame\'s scopes are read from that frame', upper.some((x) => x.name === 'cmd'), JSON.stringify(upper.map((x) => x.name)));

	// The page still answers, and the console reads the stopped frame.
	const gold = await ws.rpc('Runtime.evaluate', { expression: 'model.gold', replMode: true });
	check('the console answers while the game is stopped', gold.result?.result?.value === 120, JSON.stringify(gold));
	const watch = await ws.rpc('Debugger.evaluateOnCallFrame', { callFrameId: frames[0].callFrameId, expression: 'n * 2', objectGroup: 'watch-group', silent: true });
	check('a watch expression is evaluated in the stopped frame', watch.result?.result?.value === 10, JSON.stringify(watch));

	// A step over: the game runs one line, and stops on the next.
	let mark = ws.events.length;
	await ws.rpc('Debugger.stepOver', { skipList: [] });
	check('a step says the game ran', !!(await ws.waitEvent('Debugger.resumed', 4000, mark)));
	const stepped = await ws.waitEvent('Debugger.paused', 8000, mark);
	check('and stops on the next line', !!stepped && stepped.params.callFrames[0].location.lineNumber === body + 1 && stepped.params.callFrames[0].functionName === 'add_gold', JSON.stringify(stepped?.params.callFrames[0].location));
	const after = stepped ? await props(ws, stepped.params.callFrames[0].scopeChain[1].object.objectId) : [];
	check('and the new stop has the new values', value(after, 'gold') === 125, JSON.stringify(after.map((x) => [x.name, x.value])));
	check('the old scopes are gone', ((await props(ws, frames[0].scopeChain[0].object.objectId)).length) === 0);

	// Step out: back in the caller.
	mark = ws.events.length;
	await ws.rpc('Debugger.stepOut', {});
	const out = await ws.waitEvent('Debugger.paused', 8000, mark);
	check('a step out stops in the caller', !!out && out.params.callFrames[0].url.endsWith('/game.gd'), JSON.stringify(out?.params.callFrames[0]));

	// Resume: the game finishes the call.
	mark = ws.events.length;
	await ws.rpc('Debugger.resume', { terminateOnResume: false });
	check('resume says the game runs', !!(await ws.waitEvent('Debugger.resumed', 4000, mark)));
	const done = await gameAnswer(call);
	check('and the call finishes', done?.gold === 125, JSON.stringify(done));

	// Breakpoints off, then on; removed.
	await ws.rpc('Debugger.setBreakpointsActive', { active: false });
	await sleep(400); // The editor tells the game on its next frame.
	mark = ws.events.length;
	const quiet = await gameAnswer(gameSend({ cmd: 'gold', n: 1 }));
	check('with breakpoints deactivated the game does not stop', quiet?.gold === 126 && !ws.events.slice(mark).some((e) => e.method === 'Debugger.paused'), JSON.stringify(quiet));
	await ws.rpc('Debugger.setBreakpointsActive', { active: true });
	await sleep(400);
	const again = gameSend({ cmd: 'gold', n: 1 });
	check('and stops again when they are on', !!(await ws.waitEvent('Debugger.paused', 8000, mark)));
	await ws.rpc('Debugger.removeBreakpoint', { breakpointId: bp.result.breakpointId });
	await ws.rpc('Debugger.resume', {});
	check('a removed breakpoint does not stop', (await gameAnswer(again))?.gold === 127);
	mark = ws.events.length;
	const last = await gameAnswer(gameSend({ cmd: 'gold', n: 1 }));
	check('the next call runs through', last?.gold === 128 && !ws.events.slice(mark).some((e) => e.method === 'Debugger.paused'));

	// A pause asked for: the game stops wherever it is (the test game runs _process every frame).
	mark = ws.events.length;
	await ws.rpc('Debugger.pause', {});
	check('a pause asked for stops the game', !!(await ws.waitEvent('Debugger.paused', 6000, mark)));
	await ws.rpc('Debugger.resume', {});
	await editor({ cmd: 'stop' });
	await editor({ cmd: 'quit' });
	console.log(`[CDP-TEST] debugger: ${stats.passes} passed, ${stats.failures} failed`);
	process.exit(stats.failures);
}

main().catch(async (e) => {
	console.log('[CDP-TEST] FAIL the test itself broke: ' + (e.stack || e));
	await editor({ cmd: 'stop' }).catch(() => {});
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(99);
});
