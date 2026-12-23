// Sources debugging with several games run at once (board task 671): Run Project with two instances. Each game's page has its own client and
// its own stop; a breakpoint is Godot's (set for every game), a stop, a step and a resume belong to one game, and the breakpoint goes when the
// last DevTools that set it closes. The games are told apart by `-- --slot=1` and `-- --slot=2` (project/game.gd): the commands are gcmd1.json and gcmd2.json and the heroes are "Hero1" and "Hero2".
import fs from 'node:fs';
import path from 'node:path';
import { check, ctx, stats, sleep, editor, get, wsConnect, DIR } from './cdp_client.mjs';

const PROJECT = process.env.CDP_TEST_PROJECT;
let seq = 0;
function gameSend(slot, cmd) {
	const n = ++seq;
	fs.writeFileSync(path.join(DIR, `gcmd${slot}.tmp`), JSON.stringify({ ...cmd, seq: n }));
	fs.renameSync(path.join(DIR, `gcmd${slot}.tmp`), path.join(DIR, `gcmd${slot}.json`));
	return n;
}
async function gameAnswer(slot, n, ms = 8000) {
	for (let i = 0; i < ms / 25; i++) {
		await sleep(25);
		try { const r = JSON.parse(fs.readFileSync(path.join(DIR, `gout${slot}.json`), 'utf8')); if (r.seq === n) return r; } catch (e) { /* not yet */ }
	}
	return null;
}
const list = async () => JSON.parse((await get('/json/list')).body);
async function until(f, ms = 15000) { const end = Date.now() + ms; for (;;) { const r = await f(); if (r) return r; if (Date.now() > end) return null; await sleep(100); } }
const props = async (ws, objectId) => (await ws.rpc('Runtime.getProperties', { objectId, ownProperties: false, accessorPropertiesOnly: false, nonIndexedPropertiesOnly: false, generatePreview: true })).result?.result ?? [];
const value = (rows, name) => rows.find((r) => r.name === name)?.value?.value;

async function attach(target) {
	const r = await wsConnect({ id: target.id });
	const ws = r.ws;
	for (const d of ['Runtime', 'Log', 'Page']) await ws.rpc(d + '.enable', {});
	await ws.rpc('Page.waitForDebugger', {});
	await ws.rpc('Debugger.enable', { maxScriptsCacheSize: 10000000 });
	await ws.rpc('Debugger.pause', {});
	await ws.rpc('Runtime.runIfWaitingForDebugger', {});
	return ws;
}
const labelOf = async (target) => {
	const ws = (await wsConnect({ id: target.id })).ws;
	await ws.rpc('Runtime.enable', {});
	const label = (await ws.rpc('Runtime.evaluate', { expression: 'model.label', replMode: true })).result?.result?.value;
	ws.end();
	return label;
};

async function main() {
	ctx.port = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8')).port;
	await editor({ cmd: 'play' });
	const huds = await until(async () => { const l = (await list()).filter((t) => t.title.startsWith('Game:') && t.title.includes('game.html')); return l.length >= 2 ? l : null; }, 40000);
	check('two games run, each with a page in the list', !!huds && huds.length === 2, JSON.stringify((await list()).map((t) => t.title)));
	if (!huds) throw new Error('only one game');
	const labels = await Promise.all(huds.map(labelOf));
	const one = huds[labels.indexOf('Hero1')];
	const two = huds[labels.indexOf('Hero2')];
	check('and they are told apart by their own model', !!one && !!two && one.id !== two.id, JSON.stringify(labels));
	const wsA = await attach(one);
	const wsB = await attach(two);
	const heroUrl = 'file://' + path.join(PROJECT, 'hero.gd');
	const lines = fs.readFileSync(path.join(PROJECT, 'hero.gd'), 'utf8').split('\n');
	const body = lines.findIndex((l) => l.startsWith('func add_gold')) + 1;
	const bp = await wsA.rpc('Debugger.setBreakpointByUrl', { lineNumber: body, url: heroUrl, columnNumber: 0, condition: '' });
	check('a breakpoint is set from the first game\'s DevTools', !!bp.result?.breakpointId);
	await sleep(500);

	// Only the game that runs the line stops.
	let markA = wsA.events.length, markB = wsB.events.length;
	const callB = gameSend('2', { cmd: 'gold', n: 5 });
	const pausedB = await wsB.waitEvent('Debugger.paused', 8000, markB);
	await sleep(500);
	check('the second game stops, and its own client is told', !!pausedB && pausedB.params.callFrames[0].functionName === 'add_gold', JSON.stringify(pausedB?.params.callFrames[0]));
	check('the first game\'s client is not', !wsA.events.slice(markA).some((e) => e.method === 'Debugger.paused'));
	const membersB = pausedB ? await props(wsB, pausedB.params.callFrames[0].scopeChain[1].object.objectId) : [];
	check('its scopes are the second game\'s', value(membersB, 'label') === 'Hero2' && value(await props(wsB, pausedB.params.callFrames[0].scopeChain[0].object.objectId), 'n') === 5, JSON.stringify(membersB.map((x) => [x.name, x.value?.value])));

	// The other game stops too, while the first is still stopped.
	const callA = gameSend('1', { cmd: 'gold', n: 7 });
	const pausedA = await wsA.waitEvent('Debugger.paused', 8000, markA);
	check('the first game stops as well, at the same time', !!pausedA && pausedA.params.callFrames[0].functionName === 'add_gold', JSON.stringify(pausedA?.params.callFrames[0]));
	const localsA = pausedA ? await props(wsA, pausedA.params.callFrames[0].scopeChain[0].object.objectId) : [];
	const membersA = pausedA ? await props(wsA, pausedA.params.callFrames[0].scopeChain[1].object.objectId) : [];
	check('each client reads its own game: n and label differ', value(localsA, 'n') === 7 && value(membersA, 'label') === 'Hero1', JSON.stringify([localsA.map((x) => [x.name, x.value?.value]), membersA.map((x) => [x.name, x.value?.value])]));
	const watchA = await wsA.rpc('Debugger.evaluateOnCallFrame', { callFrameId: pausedA.params.callFrames[0].callFrameId, expression: 'n', objectGroup: 'watch-group', silent: true });
	const watchB = await wsB.rpc('Debugger.evaluateOnCallFrame', { callFrameId: pausedB.params.callFrames[0].callFrameId, expression: 'n', objectGroup: 'watch-group', silent: true });
	check('and so does a Watch', watchA.result?.result?.value === 7 && watchB.result?.result?.value === 5, JSON.stringify([watchA, watchB]));

	// A step in one game moves that game only.
	markA = wsA.events.length; markB = wsB.events.length;
	await wsA.rpc('Debugger.stepOver', {});
	const stepA = await wsA.waitEvent('Debugger.paused', 8000, markA);
	check('a step in the first game stops it on the next line', !!stepA && stepA.params.callFrames[0].location.lineNumber === body + 1, JSON.stringify(stepA?.params.callFrames[0].location));
	check('and tells the second client nothing', !wsB.events.slice(markB).some((e) => e.method === 'Debugger.resumed' || e.method === 'Debugger.paused'));
	// A resume in one game runs that game only.
	markA = wsA.events.length; markB = wsB.events.length;
	await wsB.rpc('Debugger.resume', {});
	check('the second game runs on', !!(await wsB.waitEvent('Debugger.resumed', 4000, markB)) && (await gameAnswer('2', callB))?.gold === 125);
	check('while the first is still stopped', !wsA.events.slice(markA).some((e) => e.method === 'Debugger.resumed'));
	await wsA.rpc('Debugger.resume', {});
	check('and the first runs on afterwards', (await gameAnswer('1', callA))?.gold === 127);

	// The breakpoint is Godot's: another game's DevTools can remove it while the one that set it is gone.
	wsA.end();
	const godotHas = async () => ((await editor({ cmd: 'godot_breakpoints' })).trees ?? []).some((t) => (t['res://hero.gd'] ?? []).includes(body + 1));
	check('the breakpoint goes from Godot when the DevTools that set it closes', await until(async () => !(await godotHas()), 4000));
	markB = wsB.events.length;
	const free = await gameAnswer('2', gameSend('2', { cmd: 'gold', n: 1 }));
	check('and no game stops at it any more', free?.gold === 126 && !wsB.events.slice(markB).some((e) => e.method === 'Debugger.paused'), JSON.stringify(free));
	await editor({ cmd: 'stop' });
	await editor({ cmd: 'quit' });
	console.log(`[CDP-TEST] debugger_multi: ${stats.passes} passed, ${stats.failures} failed`);
	process.exit(stats.failures);
}

main().catch(async (e) => {
	console.log('[CDP-TEST] FAIL the test itself broke: ' + (e.stack || e));
	await editor({ cmd: 'stop' }).catch(() => {});
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(99);
});
