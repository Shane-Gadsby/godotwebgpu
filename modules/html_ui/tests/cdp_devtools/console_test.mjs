// The console of the UI main screen's DevTools listener (modules/html_ui/editor/cdp/cdp_console.cpp and view/html_console.*, board task 435),
// by the raw client of cdp_client.mjs against a windowed editor with console.html open: Runtime.enable and Log.enable replaying what the
// page's console held before the client came, a handler's failure arriving as Runtime.consoleAPICalled with the event, the handler and the
// element as a RemoteObject that DOM.requestNode turns into a node of the Elements panel, a script location with a file URL, the page's own
// warnings as Log.entryAdded with their line, repeats counted, clearing and discarding per client, the queries of Runtime.evaluate (and
// that anything else, and hostile input, gets a clear answer and never a crash), and what a client attaching is told about the preview.
// A failing handler is added by the editor plugin ("console_fire": a listener whose method raises a script error, or one whose object was
// freed) and the element is clicked: the failure is the one a game would have.
//   node console_test.mjs <CDP_TEST_DIR>
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, open, find, attr, documentTree, alive } from './cdp_client.mjs';

const calls = (ws, from = 0) => ws.events.slice(from).filter((e) => e.method === 'Runtime.consoleAPICalled');
const words = (e) => (e.params.args || []).map((a) => (a.type === 'string' ? a.value : a.description || a.type)).join(' ');
const nodeArg = (e) => (e.params.args || []).find((a) => a.subtype === 'node');

async function main() {
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	ctx.port = ready.port;
	ctx.target = JSON.parse((await get('/json/list')).body)[0].id;

	// ---- A client that attaches to a page with problems of its own ----
	const a = await open();
	await a.rpc('DOM.enable', {});
	let r = await a.rpc('Runtime.enable', {});
	check('Runtime.enable is accepted', !r.error, JSON.stringify(r));
	check('Runtime.enable sends the execution context first', !!(await a.waitEvent('Runtime.executionContextCreated', 2000)), JSON.stringify(a.events.slice(0, 3)));
	await sleep(400);
	const notice = calls(a).find((e) => /does not run/.test(words(e)));
	check('a client is told that the preview does not run the page\'s scripts, once, as an info message', !!notice && notice.params.type === 'info' && calls(a).filter((e) => /does not run/.test(words(e))).length === 1, JSON.stringify(calls(a)).slice(0, 600));
	check('...and what the preview does run (the queries it answers)', !!notice && /querySelector/.test(words(notice)), words(notice || { params: {} }));
	r = await a.rpc('Log.enable', {});
	check('Log.enable is accepted', !r.error, JSON.stringify(r));
	await sleep(700);
	const logs = a.events.filter((e) => e.method === 'Log.entryAdded');
	const colour = logs.find((e) => /colour/.test(e.params.entry.text));
	const frob = logs.find((e) => /frobnicate/.test(e.params.entry.text));
	check('Log.enable sends the page\'s style warnings (an unknown property) as warnings with a link to the line', !!colour && !!frob && colour.params.entry.level === 'warning' && /console\.html$/.test(colour.params.entry.url || '') && colour.params.entry.lineNumber === 5 && frob.params.entry.lineNumber === 6, JSON.stringify(logs).slice(0, 900));
	check('the url of a location is a file URL of the project', /^file:\/\/\/.*\/console\.html$/.test(colour?.params.entry.url || ''), colour?.params.entry.url);
	const logCount = logs.length;
	await sleep(700);
	check('the style warnings are not sent again while the page stays as it is', a.events.filter((e) => e.method === 'Log.entryAdded').length === logCount);

	// ---- A handler that fails ----
	const before = a.events.length;
	let o = await editor({ cmd: 'console_fire', selector: '#buy', kind: 'script_error', type: 'click' });
	check('the editor made a failing listener and clicked', o.ok === true, JSON.stringify(o));
	let ev = await a.waitEvent('Runtime.consoleAPICalled', 3000, before);
	check('the failure arrives as Runtime.consoleAPICalled of type error', !!ev && ev.params.type === 'error', JSON.stringify(ev));
	check('...with the event (click), the reason and the handler in its arguments', !!ev && /click/.test(words(ev)) && /explode/.test(words(ev)) && /listener/.test(words(ev)), words(ev || { params: {} }));
	check('...the first argument is a fixed text (page text is never a format string)', !!ev && ev.params.args[0].type === 'string' && /^Event handler error/.test(ev.params.args[0].value), JSON.stringify(ev?.params.args[0]));
	const na = ev && nodeArg(ev);
	check('...and the element as a node RemoteObject (a link in the console)', !!na && na.className === 'HTMLButtonElement' || (!!na && /button/.test(na.description || '')), JSON.stringify(na));
	check('...with a stack whose frames name the script file and line (a link)', !!ev && (ev.params.stackTrace?.callFrames || []).some((f) => /\.gd$/.test(f.url) && /^file:\/\//.test(f.url) && f.lineNumber >= 0 && /boom/.test(f.functionName)), JSON.stringify(ev?.params.stackTrace));
	check('...in the context the client was told of', !!ev && ev.params.executionContextId === 1, JSON.stringify(ev?.params));
	// The node the console links is the node of the Elements panel.
	const root = await documentTree(a);
	const buyNode = find(root, (n) => attr(n, 'id') === 'buy');
	r = na ? await a.rpc('DOM.requestNode', { objectId: na.objectId }) : {};
	check('DOM.requestNode turns the console\'s element into the node of #buy', !!buyNode && r.result?.nodeId === buyNode.nodeId, JSON.stringify(r));
	r = await a.rpc('DOM.requestNode', { objectId: 'node:99999' });
	check('DOM.requestNode of a node that is not there is an error', r.error?.code === -32000, JSON.stringify(r));
	for (const bad of [{}, { objectId: 5 }, { objectId: 'list:1' }, { objectId: 'node:abc' }, { objectId: '' }, { objectId: 'node:-1' }]) {
		r = await a.rpc('DOM.requestNode', bad);
		check(`DOM.requestNode ${JSON.stringify(bad)} is an error, not a crash`, !!r.error, JSON.stringify(r));
	}

	// Clicking again is a second failure of the same handler: it is counted and told again.
	const mid = a.events.length;
	await editor({ cmd: 'console_fire', selector: '#buy', kind: 'none', type: 'click' });
	ev = await a.waitEvent('Runtime.consoleAPICalled', 3000, mid);
	check('the same failure again is told again, with how many times it has been seen', !!ev && /seen 2 times/.test(words(ev)), words(ev || { params: {} }));

	// ---- A listener whose object was freed ----
	const b4 = a.events.length;
	await editor({ cmd: 'console_fire', selector: '#sell', kind: 'freed', type: 'click' });
	ev = await a.waitEvent('Runtime.consoleAPICalled', 3000, b4);
	check('a listener whose object was freed is a message naming the element and that it was freed', !!ev && ev.params.type === 'error' && /freed/.test(words(ev)) && /sell/.test(JSON.stringify(nodeArg(ev) || {})), words(ev || { params: {} }));

	// ---- A second client sees what was there before it came, one that clears does not hide it from the other ----
	const b = await open();
	await b.rpc('DOM.enable', {});
	await b.rpc('Runtime.enable', {});
	await sleep(600);
	const replay = calls(b).filter((e) => /Event handler error/.test(words(e)));
	check('a client that attaches later gets the entries from before it came (both failures)', replay.length === 2 && replay.some((e) => /explode/.test(words(e))) && replay.some((e) => /freed/.test(words(e))), JSON.stringify(replay.map(words)));
	check('...the seen-2-times entry arrives once with its count', replay.some((e) => /seen 2 times/.test(words(e))), JSON.stringify(replay.map(words)));
	r = await b.rpc('Runtime.discardConsoleEntries', {});
	check('Runtime.discardConsoleEntries is accepted', !r.error, JSON.stringify(r));
	const b2 = b.events.length;
	await editor({ cmd: 'console_fire', selector: '#buy', kind: 'none', type: 'click' });
	ev = await b.waitEvent('Runtime.consoleAPICalled', 3000, b2);
	check('after discarding, the old entries are not sent again, and a failure that happens again is shown again with its count', !!ev && calls(b, b2).length === 1 && /seen 3 times, 1 since/.test(words(ev)), JSON.stringify(calls(b, b2).map(words)));
	const c = await open();
	await c.rpc('Runtime.enable', {});
	await sleep(500);
	check('...and a third client still gets the page\'s whole list: clearing is per client', calls(c).filter((e) => /Event handler error/.test(words(e))).length === 2, JSON.stringify(calls(c).map(words)));
	await c.rpc('Log.clear', {});
	await c.rpc('Runtime.disable', {});
	const c2 = c.events.length;
	await editor({ cmd: 'console_fire', selector: '#buy', kind: 'none', type: 'click' });
	await sleep(600);
	check('a client that disabled Runtime gets no console messages', calls(c, c2).length === 0, JSON.stringify(calls(c, c2).map(words)));
	c.end();
	b.end();

	// ---- Runtime.evaluate: the queries, and nothing else ----
	const ev1 = async (expression, extra = {}) => a.rpc('Runtime.evaluate', { expression, ...extra });
	r = await ev1("$('#buy')");
	check("$('#buy') is a node (the one of #buy)", r.result?.result?.subtype === 'node' && r.result.result.objectId === `node:${buyNode.nodeId}`, JSON.stringify(r));
	r = await ev1('document.querySelector("li.last")');
	check('document.querySelector("li.last") is a node', r.result?.result?.subtype === 'node' && /li/.test(r.result.result.description), JSON.stringify(r));
	r = await ev1("document.querySelector('#nothing');");
	check('a query that matches nothing is null', r.result?.result?.subtype === 'null', JSON.stringify(r));
	r = await ev1("$$('li.row')");
	const list = r.result?.result;
	check("$$('li.row') is an array of three", list?.subtype === 'array' && list.description === 'NodeList(3)', JSON.stringify(r));
	r = await a.rpc('Runtime.getProperties', { objectId: list.objectId, ownProperties: true });
	const items = (r.result?.result || []).filter((p) => /^\d+$/.test(p.name));
	check('Runtime.getProperties of that list gives its three nodes, in order, and the length', items.length === 3 && items.every((p) => p.value.subtype === 'node') && (r.result.result.find((p) => p.name === 'length')?.value.value === 3), JSON.stringify(r).slice(0, 600));
	r = await ev1('document.querySelectorAll("li")');
	check('document.querySelectorAll("li") is a NodeList(3) too', r.result?.result?.description === 'NodeList(3)', JSON.stringify(r));
	await editor({ cmd: 'click', selector: '#sell' });
	await sleep(300);
	r = await ev1('$0');
	check('$0 is the element selected in the preview', r.result?.result?.subtype === 'node' && /sell/.test(JSON.stringify(await a.rpc('DOM.describeNode', { objectId: r.result.result.objectId }))), JSON.stringify(r));
	r = await ev1('1 + 1');
	check('anything else gets a clear answer that the preview runs no expressions, and what it does take', !!r.result?.exceptionDetails && /runs no expressions/i.test(r.result.result.description) && /model\.gold/.test(r.result.result.description) && !r.error, JSON.stringify(r));
	r = await ev1("$('[')");
	check('a selector that is not valid is a SyntaxError that says so', /not a valid selector/.test(r.result?.result?.description || ''), JSON.stringify(r));
	for (const [name, expression] of [['an unterminated string', "$('abc"], ['a missing bracket', "$('a'"], ['trailing text', "$('a') + 1"], ['a call of something else', "document.body.remove()"], ['an escape that does not exist', "$('\\q')"], ['a new line in a string', "$('a\nb')"], ['the empty expression', ''], ['only spaces', '   '], ['a name that starts like a query', '$0x'], ['$ alone', '$'], ['a template string', '$(`a`)'], ['two statements', "$('a'); $('b')"]]) {
		r = await ev1(expression);
		check(`${name} is answered with an error (an exception, or no JavaScript), not a result and not a crash`, !r.error ? !!r.result?.exceptionDetails : r.error.code === -32602, `${JSON.stringify(expression)} ${JSON.stringify(r).slice(0, 200)}`);
	}
	r = await ev1("$('" + 'a'.repeat(5000) + "')");
	check('a selector of 5000 characters is refused', /too long/.test(r.result?.result?.description || '') || !!r.error, JSON.stringify(r).slice(0, 200));
	r = await ev1('x'.repeat(200000));
	check('an expression of 200000 characters is refused', !!r.error || !!r.result?.exceptionDetails, JSON.stringify(r).slice(0, 200));
	r = await ev1("$('a\u0000b')");
	check('a NUL in a selector is refused', !!r.result?.exceptionDetails || !!r.error, JSON.stringify(r).slice(0, 200));
	for (const bad of [{}, { expression: 5 }, { expression: null }, { expression: ['$0'] }, { expression: '$0', contextId: 'x' }]) {
		r = await a.rpc('Runtime.evaluate', bad);
		check(`Runtime.evaluate ${JSON.stringify(bad)} is an error or a plain answer, not a crash`, !!r.error || !!r.result, JSON.stringify(r).slice(0, 200));
	}
	r = await a.rpc('Runtime.callFunctionOn', { functionDeclaration: 'function(){}', objectId: `node:${buyNode.nodeId}` });
	check('Runtime.callFunctionOn answers with the console\'s red error, not a result, in the preview', !r.error && !!r.result?.exceptionDetails && /runs no expressions/.test(r.result.result.description), JSON.stringify(r));
	r = await a.rpc('Runtime.getProperties', { objectId: 'list:999' });
	check('Runtime.getProperties of a list that is not there is an error', !!r.error, JSON.stringify(r));
	for (let i = 0; i < 40; i++) await ev1("$$('li')");
	r = await ev1("$$('li')");
	check('a client that makes many lists keeps a bounded number of them (the oldest are forgotten)', r.result?.result?.description === 'NodeList(3)', JSON.stringify(r).slice(0, 200));
	r = await a.rpc('Runtime.getProperties', { objectId: list.objectId });
	check('...and the first one is gone', !!r.error, JSON.stringify(r).slice(0, 200));
	r = await a.rpc('Runtime.releaseObject', { objectId: 'list:1' });
	check('Runtime.releaseObject is accepted, for a list that is not there too', !r.error, JSON.stringify(r));

	// ---- Log.startViolationsReport ----
	r = await a.rpc('Log.startViolationsReport', { config: [{ name: 'longTask', threshold: 200 }, { name: 'handler', threshold: 150 }] });
	check('Log.startViolationsReport is accepted', !r.error, JSON.stringify(r));
	for (const bad of [{}, { config: 'x' }, { config: [5] }, { config: [{ threshold: 1 }] }, { config: [{ name: 5 }] }]) {
		r = await a.rpc('Log.startViolationsReport', bad);
		check(`Log.startViolationsReport ${JSON.stringify(bad)} is an error`, r.error?.code === -32602, JSON.stringify(r));
	}
	r = await a.rpc('Log.stopViolationsReport', {});
	check('Log.stopViolationsReport is accepted', !r.error, JSON.stringify(r));

	// ---- A page's problems arrive again after a reload (the page's own warnings) and a client that leaves leaves nothing behind ----
	a.end();
	b.end();
	await sleep(400);
	const d = await open();
	await d.rpc('Runtime.enable', {});
	await d.rpc('Log.enable', {});
	await sleep(1000);
	check('a new client gets the notice and the style warnings, as the first did (per-client state went with the first)', calls(d).some((e) => /does not run/.test(words(e))) && d.events.filter((e) => e.method === 'Log.entryAdded').length >= 2, JSON.stringify(d.events.map((e) => e.method)));
	d.end();
	await alive('the console tests');
}

main().then(async () => {
	console.log(`[CDP-TEST] SUMMARY ${stats.passes} passed, ${stats.failures} failed`);
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(stats.failures);
}).catch(async (e) => {
	console.log('[CDP-TEST] FAIL the test itself broke: ' + (e.stack || e));
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(99);
});
