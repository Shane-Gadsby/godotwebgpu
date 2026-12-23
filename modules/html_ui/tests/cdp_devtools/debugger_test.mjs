// Sources debugging of a running game (board task 671): the game's GDScript files are the scripts of the Debugger domain, a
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

	// The places for a breakpoint are the statements the GDScript parser finds: a member's first value, not an else or the lines of a multi-line value.
	const d = lines.findIndex((l) => l.startsWith('func describe'));
	const every = await ws.rpc('Debugger.getPossibleBreakpoints', { start: { scriptId: hero.scriptId, lineNumber: 0, columnNumber: 0 }, end: { scriptId: hero.scriptId, lineNumber: lines.length, columnNumber: 0 }, restrictToFunction: false });
	const wanted = [4, 5, 6, 7, addGold + 1, addGold + 2, d + 1, d + 2, d + 3, d + 4, d + 5, d + 7, d + 8, d + 12, d + 13, d + 14, d + 15, d + 16, d + 17];
	check('the statements of the whole file are the places, by the GDScript parser', JSON.stringify(every.result?.locations.map((l) => l.lineNumber)) === JSON.stringify(wanted), JSON.stringify(every.result?.locations.map((l) => l.lineNumber)));
	const onElse = await ws.rpc('Debugger.setBreakpointByUrl', { lineNumber: d + 6, url: heroUrl, columnNumber: 0, condition: '' });
	check('a breakpoint on an else moves to the statement under it', onElse.result?.locations?.[0]?.lineNumber === d + 7, JSON.stringify(onElse));
	const onValue = await ws.rpc('Debugger.setBreakpointByUrl', { lineNumber: d + 10, url: heroUrl, columnNumber: 0, condition: '' });
	check('and one inside a multi-line value moves past it', onValue.result?.locations?.[0]?.lineNumber === d + 12, JSON.stringify(onValue));
	await ws.rpc('Debugger.removeBreakpoint', { breakpointId: onElse.result.breakpointId });
	await ws.rpc('Debugger.removeBreakpoint', { breakpointId: onValue.result.breakpointId });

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

	// Objects open in the scopes, as they do in the console (the game lists them: it holds the values).
	check('`this` of the top frame is the object of its script', frames[0].this?.type === 'object' && !!frames[0].this.objectId && /Hero/.test(frames[0].this.description ?? ''), JSON.stringify(frames[0].this));
	const thisRows = frames[0].this?.objectId ? await props(ws, frames[0].this.objectId) : [];
	check('and it opens: its variables with their values', value(thisRows, 'gold') === 120 && value(thisRows, 'label') === 'Hero', JSON.stringify(thisRows.map((x) => [x.name, x.value?.value ?? x.value?.description])));
	check('`this` of the caller is its own object', frames[1].this?.type === 'object' && frames[1].this.objectId !== frames[0].this.objectId, JSON.stringify(frames[1].this));
	const callerMembers = await props(ws, frames[1].scopeChain[1].object.objectId);
	const heroRow = callerMembers.find((x) => x.name === 'hero');
	check('an object in the member scope has an id to open it with', heroRow?.value?.type === 'object' && !!heroRow.value.objectId && /Hero/.test(heroRow.value.description), JSON.stringify(heroRow));
	const heroRows = heroRow ? await props(ws, heroRow.value.objectId) : [];
	const positionRow = heroRows.find((x) => x.name === 'position');
	check('it opens, and a Vector2 in it opens to its parts', value(heroRows, 'gold') === 120 && !!positionRow?.value?.objectId && value(await props(ws, positionRow.value.objectId), 'x') === 3, JSON.stringify(heroRows.map((x) => x.name)));
	const callerLocals = await props(ws, frames[1].scopeChain[0].object.objectId);
	const cmdRow = callerLocals.find((x) => x.name === 'cmd');
	check('a Dictionary in the local scope opens to its entries', cmdRow?.value?.objectId && value(await props(ws, cmdRow.value.objectId), 'cmd') === 'gold', JSON.stringify(cmdRow));
	const globals = await props(ws, frames[0].scopeChain[2].object.objectId);
	const statsRow = globals.find((x) => x.name === 'Stats');
	check('the global scope lists the autoloads, and one opens', !!statsRow?.value?.objectId && value(await props(ws, statsRow.value.objectId), 'level') === 7, JSON.stringify(globals.map((x) => x.name)));

	// The Console and a Watch read the frame that is selected, not only the top one.
	const inCaller = await ws.rpc('Debugger.evaluateOnCallFrame', { callFrameId: frames[1].callFrameId, expression: 'cmd.cmd', objectGroup: 'watch-group', silent: true });
	check('an expression is evaluated in a lower frame with that frame\'s names', inCaller.result?.result?.value === 'gold', JSON.stringify(inCaller));
	const inCallerMember = await ws.rpc('Debugger.evaluateOnCallFrame', { callFrameId: frames[1].callFrameId, expression: 'hero.gold', objectGroup: 'watch-group', silent: true });
	check('a member of the lower frame\'s object is read there', inCallerMember.result?.result?.value === 120, JSON.stringify(inCallerMember));
	const notThere = await ws.rpc('Debugger.evaluateOnCallFrame', { callFrameId: frames[1].callFrameId, expression: 'n', objectGroup: 'watch-group', silent: true });
	check('a name of the top frame is not in the lower one', !!notThere.result?.exceptionDetails, JSON.stringify(notThere));
	const top = await ws.rpc('Debugger.evaluateOnCallFrame', { callFrameId: frames[0].callFrameId, expression: 'n', objectGroup: 'watch-group', silent: true });
	check('and the top frame still has it', top.result?.result?.value === 5, JSON.stringify(top));

	// A member is written from the Scope pane; a local and a global are refused with a reason.
	const setMember = await ws.rpc('Debugger.setVariableValue', { scopeNumber: 1, variableName: 'gold', newValue: { value: 99 }, callFrameId: frames[0].callFrameId });
	const afterSet = await props(ws, frames[0].scopeChain[1].object.objectId);
	check('a member written in the Scope pane is written in the game', !setMember.error && value(afterSet, 'gold') === 99 && (await ws.rpc('Runtime.evaluate', { expression: 'model.gold', replMode: true })).result?.result?.value === 99, JSON.stringify(setMember));
	await ws.rpc('Debugger.setVariableValue', { scopeNumber: 1, variableName: 'gold', newValue: { value: 120 }, callFrameId: frames[0].callFrameId });
	const setLocal = await ws.rpc('Debugger.setVariableValue', { scopeNumber: 0, variableName: 'n', newValue: { value: 7 }, callFrameId: frames[0].callFrameId });
	check('a local is refused, and the answer says why', /copy|stack|local/i.test(setLocal.error?.message ?? ''), JSON.stringify(setLocal));
	const setGlobal = await ws.rpc('Debugger.setVariableValue', { scopeNumber: 2, variableName: 'Stats', newValue: { value: 7 }, callFrameId: frames[0].callFrameId });
	check('a global is refused', !!setGlobal.error, JSON.stringify(setGlobal));
	const stale = await ws.rpc('Debugger.evaluateOnCallFrame', { callFrameId: 'godot:0:0', expression: '1', objectGroup: 'watch-group' });
	check('a frame of another stop is refused', !!stale.error, JSON.stringify(stale));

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
	check('what the stop held in the game is released with it', !!(await ws.rpc('Runtime.getProperties', { objectId: frames[0].this.objectId, ownProperties: false })).error);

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

	// A breakpoint belongs to the DevTools that set it: Godot takes it back when that DevTools closes, unless Godot had it before.
	const godotLines = async () => ((await editor({ cmd: 'godot_breakpoints' })).trees ?? []).map((t) => t['res://hero.gd'] ?? []);
	const second = await wsConnect({ id: hud.id });
	const ws2 = second.ws;
	await ws2.rpc('Debugger.enable', {});
	const own = await ws2.rpc('Debugger.setBreakpointByUrl', { lineNumber: body, url: heroUrl, columnNumber: 0, condition: '' });
	await sleep(400);
	check('a breakpoint set from DevTools is in Godot\'s Breakpoints list', (await godotLines())[0]?.includes(body + 1), JSON.stringify(await godotLines()));
	const gutter = async () => (await editor({ cmd: 'godot_gutter', path: 'res://hero.gd' })).lines ?? [];
	check('and Godot\'s script editor shows it in the gutter of the script', (await gutter()).includes(body + 1), JSON.stringify(await gutter()));
	ws2.end();
	check('and is taken back when that DevTools closes', await until(async () => !(await godotLines())[0]?.includes(body + 1), 4000), JSON.stringify(await godotLines()));
	mark = ws.events.length;
	const unstopped = await gameAnswer(gameSend({ cmd: 'gold', n: 1 }));
	check('and the gutter no longer shows it', !(await gutter()).includes(body + 1), JSON.stringify(await gutter()));
	check('so the game does not stop there', unstopped?.gold === 129 && !ws.events.slice(mark).some((e) => e.method === 'Debugger.paused'), JSON.stringify(unstopped));
	await editor({ cmd: 'godot_breakpoint', path: 'res://hero.gd', line: body + 1, on: true });
	const third = await wsConnect({ id: hud.id });
	await third.ws.rpc('Debugger.enable', {});
	await third.ws.rpc('Debugger.setBreakpointByUrl', { lineNumber: body, url: heroUrl, columnNumber: 0, condition: '' });
	third.ws.end();
	await sleep(600);
	check('a breakpoint Godot already had stays when the DevTools that asked for it closes', (await godotLines())[0]?.includes(body + 1), JSON.stringify(await godotLines()));
	mark = ws.events.length;
	const held = gameSend({ cmd: 'gold', n: 1 });
	check('and still stops the game', !!(await ws.waitEvent('Debugger.paused', 8000, mark)));
	await editor({ cmd: 'godot_breakpoint', path: 'res://hero.gd', line: body + 1, on: false });
	await ws.rpc('Debugger.resume', {});
	check('(and the call finishes)', (await gameAnswer(held))?.gold === 130);

	// A conditional breakpoint stops the game only when its condition is true (an expression of the frame's names), a logpoint writes its message to
	// the console and never stops, and a condition that is a mistake stops, so the mistake is seen.
	const setAt = (condition) => ws.rpc('Debugger.setBreakpointByUrl', { lineNumber: body, url: heroUrl, columnNumber: 0, condition });
	const clearAt = async (...ids) => { for (const id of ids) await ws.rpc('Debugger.removeBreakpoint', { breakpointId: id }); await sleep(400); };
	const resumeAndWait = async () => { const at = ws.events.length; await ws.rpc('Debugger.resume', {}); await ws.waitEvent('Debugger.resumed', 4000, at); };
	const stoppedSince = (at) => ws.events.slice(at).some((e) => e.method === 'Debugger.paused');
	const cond = await setAt('n == 7\n//# sourceURL=debugger://breakpoint'); // the frontend adds the comment
	await sleep(500);
	mark = ws.events.length;
	const g5 = await gameAnswer(gameSend({ cmd: 'gold', n: 5 }));
	check('a conditional breakpoint does not stop the game while its condition is false', typeof g5?.gold === 'number' && !stoppedSince(mark), JSON.stringify(g5));
	const goldNow = g5?.gold ?? 0;
	const held7 = gameSend({ cmd: 'gold', n: 7 });
	const stop7 = await ws.waitEvent('Debugger.paused', 8000, mark);
	check('and stops it when it is true, as that breakpoint', !!stop7 && stop7.params.hitBreakpoints?.includes(cond.result.breakpointId), JSON.stringify(stop7?.params.hitBreakpoints));
	await resumeAndWait();
	check('(and the call finishes)', (await gameAnswer(held7))?.gold === goldNow + 7);
	await clearAt(cond.result.breakpointId);
	const bad = await setAt('no_such_name > 1');
	await sleep(500);
	mark = ws.events.length;
	const heldBad = gameSend({ cmd: 'gold', n: 1 });
	const stopBad = await ws.waitEvent('Debugger.paused', 8000, mark);
	check('a condition that cannot be evaluated stops the game', !!stopBad);
	await resumeAndWait();
	await gameAnswer(heldBad);
	await clearAt(bad.result.breakpointId);
	const logpoint = await setAt('/** DEVTOOLS_LOGPOINT */ console.log("gold is", gold, n)\n//# sourceURL=debugger://logpoint');
	await sleep(500);
	mark = ws.events.length;
	const heldLog = gameSend({ cmd: 'gold', n: 3 });
	const before3 = (await gameAnswer(heldLog))?.gold ?? 0;
	check('a logpoint does not stop the game', !stoppedSince(mark));
	const said = await ws.until(() => ws.events.slice(mark).some((e) => JSON.stringify(e).includes(`gold is ${before3 - 3} 3`)), 4000);
	check('and writes its message, with the values of the frame, to the console', said, JSON.stringify(ws.events.slice(mark).map((e) => e.method)));
	await sleep(800); // the console's other copy of the same message
	await ws.rpc('Debugger.setBreakpointsActive', { active: false });
	await sleep(500); // the editor's message reaches the game
	mark = ws.events.length;
	await gameAnswer(gameSend({ cmd: 'gold', n: 4 }));
	await sleep(800);
	check('with the breakpoints deactivated a logpoint says nothing', !ws.events.slice(mark).some((e) => JSON.stringify(e).includes('gold is')), JSON.stringify(ws.events.slice(mark)).slice(0, 400));
	await ws.rpc('Debugger.setBreakpointsActive', { active: true });
	const plain = await setAt('');
	await sleep(500);
	mark = ws.events.length;
	const heldPlain = gameSend({ cmd: 'gold', n: 1 });
	check('a plain breakpoint on the same line as a logpoint stops the game', !!(await ws.waitEvent('Debugger.paused', 8000, mark)));
	await resumeAndWait();
	await gameAnswer(heldPlain);
	await clearAt(plain.result.breakpointId, logpoint.result.breakpointId);
	mark = ws.events.length;
	await gameAnswer(gameSend({ cmd: 'gold', n: 1 }));
	check('and with all of them removed the line runs free', !stoppedSince(mark));

	// Pause on exceptions: Godot stops at a script error unless errors are ignored (the bell of the Debugger panel), and DevTools' button is that switch.
	// The setting a frontend sends when it attaches is no choice of the user: it changes nothing.
	await ws.rpc('Debugger.setPauseOnExceptions', { state: 'none' });
	mark = ws.events.length;
	const boom1 = gameSend({ cmd: 'boom' });
	const err1 = await ws.waitEvent('Debugger.paused', 8000, mark);
	check('an error stops the game as a pause on an exception, with its words', err1?.params.reason === 'exception' && /explode/.test(err1.params.data?.description ?? '') && err1.params.callFrames[0].functionName === '_boom', JSON.stringify(err1?.params).slice(0, 300));
	await ws.rpc('Debugger.resume', {});
	check('(the command itself was answered)', (await gameAnswer(boom1))?.boomed === true);
	// Another DevTools turns the pause on exceptions off: errors no longer stop the game, until that DevTools is closed.
	const muted = await wsConnect({ id: hud.id });
	await muted.ws.rpc('Debugger.enable', {});
	await muted.ws.rpc('Debugger.setPauseOnExceptions', { state: 'none' });
	await muted.ws.rpc('Debugger.setPauseOnExceptions', { state: 'none' });
	mark = ws.events.length;
	await gameAnswer(gameSend({ cmd: 'boom' }));
	await sleep(1200);
	check('with pause on exceptions off an error does not stop the game', !ws.events.slice(mark).some((e) => e.method === 'Debugger.paused'));
	muted.ws.end();
	await sleep(600);
	mark = ws.events.length;
	gameSend({ cmd: 'boom' });
	const err2 = await ws.waitEvent('Debugger.paused', 8000, mark);
	check('and stops it again when that DevTools has closed (Godot\'s own setting is back)', err2?.params.reason === 'exception');
	mark = ws.events.length;
	await ws.rpc('Debugger.resume', {});
	await ws.waitEvent('Debugger.resumed', 4000, mark);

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
