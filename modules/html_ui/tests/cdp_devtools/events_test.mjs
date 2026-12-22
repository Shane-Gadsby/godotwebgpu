// Events and data in the UI main screen's DevTools listener (modules/html_ui/editor/cdp, board task 432), by the raw client of
// cdp_client.mjs against a windowed editor with events.html open: DOMDebugger.getEventListeners (the on:* attributes with the line of the
// page that writes them, the listeners a script added with the script and line of the method, capture, the subtree depth), the scripts
// the Debugger domain is told of and can give the text of, the function objects, and what the console lists under an element
// (`listeners`, `bindings`, `click`): the bindings with what each reads now, and why a click lands, bubbles or is blocked.
//   node events_test.mjs <CDP_TEST_DIR>
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, open, find, attr, documentTree, alive } from './cdp_client.mjs';

async function main() {
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	ctx.port = ready.port;
	ctx.target = JSON.parse((await get('/json/list')).body)[0].id;

	const ws = await open();
	await ws.rpc('DOM.enable', {});
	const scripts = () => ws.events.filter((m) => m.method === 'Debugger.scriptParsed').map((m) => m.params);
	let r = await ws.rpc('Debugger.enable', {});
	check('Debugger.enable answers a debugger id', typeof r.result?.debuggerId === 'string', JSON.stringify(r));
	const root = await documentTree(ws);
	const dom = (id) => find(root, (n) => attr(n, 'id') === id);
	const ids = {};
	for (const i of ['card', 'buy', 'under', 'cover', 'ghost', 'pass', 'far', 'scroller', 'sealed', 'off', 'hidden', 'row', 'tpl']) ids[i] = dom(i)?.nodeId;
	check('the fixture has its elements', Object.values(ids).every((v) => v > 0), JSON.stringify(ids));
	const obj = async (id) => (await ws.rpc('DOM.resolveNode', { nodeId: ids[id] })).result.object.objectId;
	const props = async (objectId) => {
		const x = await ws.rpc('Runtime.getProperties', { objectId, ownProperties: true });
		return x.result?.result || [];
	};
	const named = (list, name) => list.find((p) => p.name === name)?.value;

	// ---- DOMDebugger.getEventListeners ----
	r = await ws.rpc('DOMDebugger.getEventListeners', { objectId: await obj('buy') });
	let ls = r.result?.listeners || [];
	check('getEventListeners lists the on:* attributes of the element, in the order written', ls.length === 2 && ls[0].type === 'click' && ls[1].type === 'keydown', JSON.stringify(r).slice(0, 400));
	check('...each with its node, capture off, and the handler as a function object', ls.every((l) => l.backendNodeId === ids.buy && l.useCapture === false && l.handler?.type === 'function' && /^fn:/.test(l.handler.objectId)), JSON.stringify(ls[0]));
	check('...the handler says what runs, and does not claim a method is missing when the preview cannot look', /on:click/.test(ls[0].handler.description) && /buy\(item\)/.test(ls[0].handler.description) && /nosuch/.test(ls[1].handler.description) && !/no such method/.test(ls[1].handler.description), `${ls[0].handler.description} | ${ls[1].handler.description}`);
	check('...and that the preview does not run handlers', /do not run in this preview/.test(ls[0].handler.description), ls[0].handler.description);
	check('...the place is the line of the attribute in the page (zero based), in the page script the Debugger was told of', ls[0].lineNumber === 16 && ls[0].scriptId !== '0' && scripts().some((s) => s.scriptId === ls[0].scriptId && /events\.html$/.test(s.url)), `${ls[0].lineNumber} ${ls[0].scriptId} ${JSON.stringify(scripts().map((s) => s.url))}`);
	r = await ws.rpc('Runtime.getProperties', { objectId: ls[0].handler.objectId });
	const loc = r.result?.internalProperties?.find((p) => p.name === '[[FunctionLocation]]')?.value?.value;
	check('a function object has its [[FunctionLocation]]', loc?.scriptId === ls[0].scriptId && loc.lineNumber === ls[0].lineNumber, JSON.stringify(r).slice(0, 300));
	r = await ws.rpc('Debugger.getScriptSource', { scriptId: ls[0].scriptId });
	check('Debugger.getScriptSource gives the page as the screen has it', /on:click="buy\(item\)"/.test(r.result?.scriptSource || ''), JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('Debugger.getScriptSource', { scriptId: '99999' });
	check('...an id it never gave is an error', !!r.error, JSON.stringify(r));
	r = await ws.rpc('DOMDebugger.getEventListeners', { objectId: await obj('under') });
	check('an element with no handlers has none', Array.isArray(r.result?.listeners) && r.result.listeners.length === 0, JSON.stringify(r));
	r = await ws.rpc('DOMDebugger.getEventListeners', { objectId: await obj('card'), depth: -1 });
	check('depth -1 takes the subtree: the card\'s handler and the button\'s two', r.result?.listeners?.length === 3, JSON.stringify(r).slice(0, 300));
	r = await ws.rpc('DOMDebugger.getEventListeners', { objectId: await obj('card'), depth: 1 });
	check('depth 1 is the element only', r.result?.listeners?.length === 1, JSON.stringify(r).slice(0, 300));

	// A listener a script added: the plugin's own, so its method and script are real.
	await editor({ cmd: 'add_listener', selector: '#under', type: 'click', capture: true });
	r = await ws.rpc('DOMDebugger.getEventListeners', { objectId: await obj('under') });
	ls = r.result?.listeners || [];
	check('a listener a script added is listed, with capture', ls.length === 1 && ls[0].type === 'click' && ls[0].useCapture === true, JSON.stringify(r).slice(0, 300));
	check('...with the script and line of its method', /quiet_listener\.gd:5/.test(ls[0]?.handler?.description || '') && scripts().some((s) => s.scriptId === ls[0].scriptId && /quiet_listener\.gd$/.test(s.url)), `${ls[0]?.handler?.description} ${JSON.stringify(scripts().map((s) => s.url))}`);
	r = await ws.rpc('Debugger.getScriptSource', { scriptId: ls[0].scriptId });
	check('...and the script\'s text can be read', /func quiet/.test(r.result?.scriptSource || ''), JSON.stringify(r).slice(0, 120));

	// Hostile input.
	r = await ws.rpc('DOMDebugger.getEventListeners', {});
	check('getEventListeners without an object is an error', !!r.error, JSON.stringify(r));
	r = await ws.rpc('DOMDebugger.getEventListeners', { objectId: 'node:99999999' });
	check('...a node that is not there is an error', !!r.error, JSON.stringify(r));
	r = await ws.rpc('DOMDebugger.getEventListeners', { objectId: 'window' });
	check('...an object that is no node is an error', !!r.error, JSON.stringify(r));
	r = await ws.rpc('DOMDebugger.getEventListeners', { objectId: await obj('card'), depth: 'x' });
	check('...a depth that is no number is the element only', !r.error && r.result.listeners.length === 1, JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('DOMDebugger.setEventListenerBreakpoint', { eventName: 'click' });
	check('a breakpoint on an event is refused, with the reason', /no JavaScript/.test(r.error?.message || ''), JSON.stringify(r));
	r = await ws.rpc('Debugger.setBreakpointByUrl', { lineNumber: 1, url: 'file:///x.gd' });
	check('...so is one in a script', !!r.error, JSON.stringify(r));
	r = await ws.rpc('Runtime.getProperties', { objectId: 'fn:99999' });
	check('the properties of a function it never gave are an error', !!r.error, JSON.stringify(r));
	r = await ws.rpc('Runtime.getProperties', { objectId: 'val:99999' });
	check('...so are those of a value it never gave', !!r.error, JSON.stringify(r));

	// ---- What the console lists under an element ----
	let list = await props(await obj('buy'));
	const names = list.map((p) => p.name);
	check('an element with handlers and bindings lists listeners, bindings and pointer', ['listeners', 'bindings', 'pointer'].every((n) => names.includes(n)), JSON.stringify(names));
	let inner = await props(named(list, 'bindings').objectId);
	check('the bindings are one entry per bind:* attribute', inner.length === 2, JSON.stringify(inner.map((p) => p.name)));
	let first = await props(inner[0].value.objectId);
	check('...each with the attribute, and what it reads now from the page\'s sample model', named(first, 'binding')?.value === 'bind:text="player.name"' && named(first, 'value')?.value === 'Ada', JSON.stringify(first).slice(0, 300));
	let second = await props(inner[1].value.objectId);
	check('...a class binding reads a boolean', named(second, 'value')?.value === true, JSON.stringify(second).slice(0, 300));
	list = await props(await obj('tpl'));
	check('a bind:for lists its binding with the list it reads', !!named(list, 'bindings'), JSON.stringify(list.map((p) => p.name)));
	inner = await props(named(list, 'bindings').objectId);
	first = await props(inner[0].value.objectId);
	const forValue = named(first, 'value');
	check('...as an array with its items', forValue?.subtype === 'array' && /Array\(2\)/.test(forValue.description), JSON.stringify(forValue));
	check('...whose items can be opened', (await props(forValue.objectId)).map((p) => p.value?.value).join() === 'a,b', JSON.stringify(await props(forValue.objectId)));
	list = await props(await obj('row'));
	inner = await props(named(list, 'bindings').objectId);
	first = await props(inner[0].value.objectId);
	check('a row\'s binding reads its own row', named(first, 'value')?.value === 'a', JSON.stringify(first).slice(0, 300));
	list = await props(await obj('cover'));
	check('an element with neither has only pointer', list.length === 1 && list[0].name === 'pointer', JSON.stringify(list.map((p) => p.name)));

	const click = async (id) => {
		const l = await props(await obj(id));
		const c = await props(named(l, 'pointer').objectId);
		return Object.fromEntries(await Promise.all(c.map(async (p) => [p.name, p.value])));
	};
	const why = async (c) => (await props(c.why.objectId)).map((p) => p.value.value).join(' | ');
	let c = await click('buy');
	check('click: a button on the page lands on itself, and the handlers on the way up are listed', c.verdict?.value === 'lands' && c.clickHandlersFromHit?.description === 'Array(2)', JSON.stringify(c).slice(0, 300));
	c = await click('under');
	check('click: an element covered by another is blocked, and the cover is a link to the element', c.verdict?.value === 'blocked' && c.coveredBy?.subtype === 'node' && /cover/.test(c.coveredBy.description), JSON.stringify(c).slice(0, 300));
	check('...the reason names the z-index', /z-index 5/.test(await why(c)), await why(c));
	c = await click('pass');
	check('click: pointer-events: none is blocked, with the element it goes to', c.verdict?.value === 'blocked' && /pointer-events: none/.test(await why(c)) && /ghost/.test(c.hit?.description || ''), JSON.stringify(c).slice(0, 300));
	c = await click('ghost');
	check('click: the element under a pointer-events: none cover is reached', c.verdict?.value === 'lands', JSON.stringify(c).slice(0, 300));
	c = await click('far');
	check('click: an element scrolled out of an overflow box is blocked by it', c.verdict?.value === 'blocked' && /scroller/.test(c.clippedBy?.description || ''), JSON.stringify(c).slice(0, 300));
	c = await click('sealed');
	check('click: an inert subtree is blocked', c.verdict?.value === 'blocked' && /inert/.test(await why(c)), await why(c));
	c = await click('off');
	check('click: a disabled button lands, and the reason says what does not run', c.verdict?.value === 'lands' && /disabled/.test(await why(c)), await why(c));
	c = await click('hidden');
	check('click: an element with no box says so', c.verdict?.value === 'blocked' && /no box/.test(await why(c)), await why(c));
	const link = await ws.rpc('DOM.requestNode', { objectId: (await click('under')).coveredBy.objectId });
	check('a node in the click report is a node the Elements panel can open', link.result?.nodeId > 0, JSON.stringify(link));

	// $('selector').listeners, .bindings and .pointer: the same, typed in the console.
	const evalq = (expression) => ws.rpc('Runtime.evaluate', { expression });
	r = await evalq("$('#buy').listeners");
	check('the console: $(\'#buy\').listeners is an array of its handlers', r.result?.result?.subtype === 'array' && r.result.result.description === 'Array(2)', JSON.stringify(r).slice(0, 300));
	let rows = await props(r.result.result.objectId);
	let row = await props(rows[0].value.objectId);
	check('...each says its event, where it is written, and whether it runs', named(row, 'type')?.value === 'click' && named(row, 'attribute')?.value === 'on:click="buy(item)"' && named(row, 'page_line')?.value === 17 && named(row, 'runs_here')?.value === false, JSON.stringify(row).slice(0, 400));
	r = await evalq("document.querySelector('#buy').bindings");
	check('...document.querySelector(...).bindings is the bindings', r.result?.result?.description === 'Array(2)', JSON.stringify(r).slice(0, 300));
	r = await evalq("$('#under').pointer");
	check('...$(...).pointer is the click report', r.result?.result?.type === 'object' && !!r.result.result.objectId, JSON.stringify(r).slice(0, 300));
	rows = await props(r.result.result.objectId);
	check('...with its verdict', named(rows, 'verdict')?.value === 'blocked', JSON.stringify(rows.map((p) => p.name)));
	r = await evalq("$('#nope').listeners");
	check('...a member of nothing is a TypeError, as in a browser', r.result?.exceptionDetails && /Cannot read properties of null/.test(r.result.result.description), JSON.stringify(r).slice(0, 300));
	r = await evalq("$('#buy').frobnicate");
	check('...a member that is not there is a TypeError that names the three', /TypeError/.test(r.result?.result?.description || '') && /listeners, bindings and pointer/.test(r.result.result.description), JSON.stringify(r).slice(0, 300));
	r = await evalq("$$('button').listeners");
	check('...a list has no members: a syntax error', !!r.result?.exceptionDetails, JSON.stringify(r).slice(0, 300));
	r = await evalq("$('#buy').listeners.length");
	check('...and nothing is evaluated past them', !!r.result?.exceptionDetails, JSON.stringify(r).slice(0, 300));

	await alive('the end of the events test');
	ws.end();
}

main().then(() => { console.log(`[CDP-TEST] SUMMARY ${stats.passes} passed, ${stats.failures} failed`); process.exit(stats.failures ? 1 : 0); }).catch((e) => { console.log('[CDP-TEST] FAIL crashed ' + (e && e.stack || e)); process.exit(1); });
