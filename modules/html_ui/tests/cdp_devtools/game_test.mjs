// A running game in DevTools (board task 406, phase 2): the editor runs the project (Run Project), its listener lists the game's HtmlViews
// beside the page of the UI screen, and a client of one reads, edits and follows the page while the game's script changes it.
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, wsConnect } from './cdp_client.mjs';

const PROJECT = process.env.CDP_TEST_PROJECT;
const css = () => fs.readFileSync(path.join(PROJECT, 'game.css'), 'utf8');
const html = () => fs.readFileSync(path.join(PROJECT, 'game.html'), 'utf8');
let seq = 0;
// The game's own side (project/game.gd): what its script sees.
async function game(cmd) {
	const n = ++seq;
	fs.writeFileSync(path.join(DIR, 'gcmd.tmp'), JSON.stringify({ ...cmd, seq: n }));
	fs.renameSync(path.join(DIR, 'gcmd.tmp'), path.join(DIR, 'gcmd.json'));
	for (let i = 0; i < 200; i++) {
		await sleep(25);
		try { const r = JSON.parse(fs.readFileSync(path.join(DIR, 'gout.json'), 'utf8')); if (r.seq === n) return r; } catch (e) { /* not yet */ }
	}
	throw new Error('the game did not answer ' + JSON.stringify(cmd));
}
const list = async () => JSON.parse((await get('/json/list')).body);
async function until(f, ms = 15000) { const end = Date.now() + ms; for (;;) { const r = await f(); if (r) return r; if (Date.now() > end) return null; await sleep(100); } }
const target = (name) => until(async () => (await list()).find((t) => t.title.startsWith('Game:') && t.title.includes(name)));
async function attach(id) { const r = await wsConnect({ id }); for (const d of ['DOM', 'CSS', 'Overlay', 'Runtime', 'Log', 'Page']) await r.ws.rpc(d + '.enable', {}); return r.ws; }
const walk = (n, f) => { if (f(n)) return n; for (const c of n.children || []) { const r = walk(c, f); if (r) return r; } return null; };
const attr = (n, name) => { const i = (n.attributes || []).indexOf(name); return i >= 0 && i % 2 === 0 ? n.attributes[i + 1] : undefined; };
async function byId(ws, id) { const d = await ws.rpc('DOM.getDocument', { depth: -1 }); return walk(d.result.root, (n) => attr(n, 'id') === id); }
const computed = async (ws, nodeId, name) => (await ws.rpc('CSS.getComputedStyleForNode', { nodeId })).result?.computedStyle.find((c) => c.name === name)?.value;
const rule = async (ws, nodeId, selector) => (await ws.rpc('CSS.getMatchedStylesForNode', { nodeId })).result.matchedCSSRules.map((m) => m.rule).find((r) => r.selectorList.text === selector && r.origin === 'regular');
const setRule = (ws, r, text) => ws.rpc('CSS.setStyleTexts', { edits: [{ styleSheetId: r.style.styleSheetId, range: r.style.range, text }] });

async function main() {
	ctx.port = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8')).port;
	const before = await list();
	check('before the game runs only the editor\'s page is listed', before.length === 1 && !before[0].title.startsWith('Game:'), JSON.stringify(before.map((t) => t.title)));
	ctx.target = before[0].id;
	await editor({ cmd: 'play' });
	const hud = await target('game.html');
	const menu = await target('menu.html');
	check('the running game\'s two pages are listed', !!hud && !!menu, JSON.stringify((await list()).map((t) => t.title)));
	if (!hud || !menu) throw new Error('no game in the list');
	const all = await list();
	check('the game\'s pages come first and the editor\'s is still there', all.length === 3 && all[2].id === before[0].id, JSON.stringify(all.map((t) => t.title)));
	check('a target names its view and its file', hud.title.includes('/root/Game/Hud') && hud.url === 'file://' + path.join(PROJECT, 'game.html') && hud.webSocketDebuggerUrl.endsWith(hud.id), JSON.stringify(hud));
	check('ids differ and are not the node path', hud.id !== menu.id && /^[0-9a-f]{32}$/.test(hud.id), hud.id);
	check('a made-up id is 404', (await wsConnect({ id: 'f'.repeat(32) })).status === 404);
	check('a website cannot attach to the game', (await wsConnect({ id: hud.id, headers: { Origin: 'http://evil.example' } })).status === 403);

	let ws = await attach(hud.id);
	check('the document is the game\'s page', (await byId(ws, 'title'))?.nodeName === 'H1');
	const other = await attach(menu.id);
	check('the other view is its own page', !!(await byId(other, 'menu')) && !(await byId(other, 'title')));
	check('the console says what it is attached to', !!(await ws.until(() => ws.events.some((e) => JSON.stringify(e).includes('page of the running game')))));

	// The page the game changes.
	let score = await byId(ws, 'score');
	let from = ws.events.length;
	await game({ cmd: 'count', on: true });
	const ticks = () => ws.events.slice(from).filter((e) => e.method === 'DOM.characterDataModified' || (e.method === 'DOM.childNodeInserted' && e.params.parentNodeId === score.nodeId));
	check('a counter the game changes every frame keeps changing in DevTools', await ws.until(() => ticks().length >= 4, 6000), `${ticks().length}`);
	check('and not once a frame', ticks().length < 60, `${ticks().length}`);
	await game({ cmd: 'count', on: false });
	await sleep(400);
	const now = await game({ cmd: 'read', selector: '#score' });
	const shown = await ws.rpc('DOM.getOuterHTML', { nodeId: score.nodeId });
	check('the text shown is the game\'s', now.score > 0 && shown.result?.outerHTML.includes(`>${now.score}<`), JSON.stringify(shown));
	const bag = await byId(ws, 'bag');
	from = ws.events.length;
	await game({ cmd: 'add', id: 'fresh' });
	const inserted = await ws.waitEvent('DOM.childNodeInserted', 4000, from);
	check('an element the script adds is inserted in its place', inserted?.params.parentNodeId === bag.nodeId && attr(inserted.params.node, 'id') === 'fresh', JSON.stringify(inserted));
	from = ws.events.length;
	await game({ cmd: 'remove', selector: '#fresh' });
	const removed = await ws.waitEvent('DOM.childNodeRemoved', 4000, from);
	check('and removed when the script removes it', removed?.params.nodeId === inserted?.params.node.nodeId, JSON.stringify(removed));
	check('a node that is gone has no id', !!(await ws.rpc('DOM.getOuterHTML', { nodeId: inserted?.params.node.nodeId ?? 1 })).error);
	await game({ cmd: 'add', id: 'again' });
	const again = await byId(ws, 'again');
	check('a node in the place of the one that went has another id', !!again && again.nodeId !== inserted?.params.node.nodeId, JSON.stringify(again));
	await game({ cmd: 'first', selector: '#again' });
	await sleep(300);
	const reordered = await byId(ws, 'bag');
	check('a node that moved is shown where it is', attr(reordered.children[0], 'id') === 'again', JSON.stringify(reordered.children.map((c) => c.attributes)));
	check('the rest kept their ids', reordered.nodeId === bag.nodeId && reordered.children[1].nodeId === bag.children[0].nodeId);
	await game({ cmd: 'remove', selector: '#again' });

	// Styles: live in the game and in the file.
	let use = await byId(ws, 'use');
	let r = await rule(ws, use.nodeId, '.slot');
	check('the rule that matches is listed with its place', r?.style.cssText.includes('color: #ff0000') && !!r.style.range, JSON.stringify(r));
	let m = await setRule(ws, r, r.style.cssText.replace('#ff0000', '#00ff00'));
	check('a rule edit is answered with the new style', m.result?.styles[0].cssText.includes('#00ff00'), JSON.stringify(m));
	check('the game draws it', (await game({ cmd: 'read', selector: '#use' })).color === 'rgb(0, 255, 0)', JSON.stringify(await game({ cmd: 'read', selector: '#use' })));
	check('the file has it, and only it', !!(await until(() => css().includes('color: #00ff00'), 4000)) && css() === css().replace('#ff0000', '#00ff00') && css().includes('#bag { display: flex; gap: 10px; }'), css());
	m = await ws.rpc('DOM.undo', {});
	check('Ctrl+Z in DevTools takes it back in the game', !m.error && (await game({ cmd: 'read', selector: '#use' })).color === 'rgb(255, 0, 0)', JSON.stringify(m));
	check('and in the file', !!(await until(() => css().includes('color: #ff0000'), 4000)), css());
	await ws.rpc('DOM.redo', {});
	check('redo puts it back in both', (await game({ cmd: 'read', selector: '#use' })).color === 'rgb(0, 255, 0)' && !!(await until(() => css().includes('#00ff00'), 4000)), css());
	const title = await byId(ws, 'title');
	r = await rule(ws, title.nodeId, 'h1');
	from = other.events.length;
	await setRule(ws, r, r.style.cssText.replace('#112233', '#445566'));
	check('the other view with the same file follows', (await game({ cmd: 'read', view: 'Menu', selector: '#menu' })).color === 'rgb(68, 85, 102)');
	check('and its client is told', !!(await other.waitEvent('CSS.styleSheetChanged', 4000, from)));
	const footer = await byId(ws, 'footer');
	r = await rule(ws, footer.nodeId, '#footer');
	m = await setRule(ws, r, r.style.cssText.replace('#667788', '#010203'));
	check('a <style> element\'s rule is edited in the game', (await game({ cmd: 'read', selector: '#footer' })).color === 'rgb(1, 2, 3)', JSON.stringify(m));
	check('and in the page\'s file, at its place', !!(await until(() => html().includes('#footer { color: #010203; }'), 4000)) && html().startsWith('<!DOCTYPE html>'), html());
	r = await rule(ws, footer.nodeId, '#footer');
	await setRule(ws, r, r.style.cssText.replace('#010203', '#040506'));
	check('a second edit of it too', (await game({ cmd: 'read', selector: '#footer' })).color === 'rgb(4, 5, 6)' && !!(await until(() => html().includes('#040506'), 4000)), html());
	m = await ws.rpc('CSS.addRule', { styleSheetId: (await rule(ws, use.nodeId, '.slot')).style.styleSheetId, ruleText: '#use { opacity: 0.5 }', location: { startLine: 0, startColumn: 0, endLine: 0, endColumn: 0 } });
	check('a new rule', !m.error && (await computed(ws, use.nodeId, 'opacity')) === '0.5', JSON.stringify(m));
	// A file someone changed since the game loaded it is not overwritten.
	fs.writeFileSync(path.join(PROJECT, 'game.css'), '/* mine */\n' + css());
	const mine = css();
	r = await rule(ws, use.nodeId, '.slot');
	from = ws.events.length;
	await setRule(ws, r, r.style.cssText.replace('80px', '90px'));
	const warned = await ws.until(() => ws.events.slice(from).some((e) => e.method === 'Log.entryAdded' && e.params.entry.text.includes('was not written')));
	check('a file that changed meanwhile is left alone, and the console says so', warned && css() === mine, css());

	// A value as it is typed: half of one is no warning in the editor's Errors list.
	r = await rule(ws, use.nodeId, '.slot');
	await setRule(ws, r, r.style.cssText.replace('#00ff00', '#00f0'.slice(0, 3)));
	await sleep(1200);
	const log = () => fs.readFileSync(path.join(PROJECT, '..', 'editor.log'), 'utf8');
	check('a half-typed value is not reported as a warning', !log().includes("'#00' is not a value"));
	r = await rule(ws, use.nodeId, '.slot');
	await setRule(ws, r, r.style.cssText.replace('#00', '#00ff00'));

	// The page itself.
	m = await ws.rpc('DOM.setAttributeValue', { nodeId: use.nodeId, name: 'style', value: 'color: #0000ff' });
	check('an attribute edit is live', !m.error && (await game({ cmd: 'read', selector: '#use' })).color === 'rgb(0, 0, 255)', JSON.stringify(m));
	const inline = (await ws.rpc('CSS.getInlineStylesForNode', { nodeId: use.nodeId })).result.inlineStyle;
	m = await setRule(ws, { style: inline }, 'color: #0a0b0c');
	check('element.style is edited live', !m.error && (await game({ cmd: 'read', selector: '#use' })).color === 'rgb(10, 11, 12)', JSON.stringify(m));
	await ws.rpc('DOM.undo', {}); await ws.rpc('DOM.undo', {});
	check('undo takes both back', !(await game({ cmd: 'read', selector: '#use' })).html.includes('style='), (await game({ cmd: 'read', selector: '#use' })).html);
	const fileBefore = html();
	await ws.rpc('DOM.removeNode', { nodeId: footer.nodeId });
	check('delete removes the element from the game', !(await game({ cmd: 'read', selector: '#footer' })).found);
	m = await ws.rpc('DOM.undo', {});
	check('undo brings it back in its place', !m.error && (await game({ cmd: 'read', selector: '#footer' })).text === 'footer', JSON.stringify(m));
	m = await ws.rpc('DOM.setOuterHTML', { nodeId: title.nodeId, outerHTML: '<h1 id="title">Changed</h1><p id="extra">x</p>' });
	check('Edit as HTML', !m.error && (await game({ cmd: 'read', selector: '#title' })).text === 'Changed' && (await game({ cmd: 'read', selector: '#extra' })).found, JSON.stringify(m));
	await ws.rpc('DOM.undo', {});
	check('and its undo', (await game({ cmd: 'read', selector: '#title' })).text === 'HUD' && !(await game({ cmd: 'read', selector: '#extra' })).found);
	const head = await byId(ws, 'title');
	m = await ws.rpc('DOM.setNodeName', { nodeId: head.nodeId, name: 'h2' });
	check('a tag is renamed', (await game({ cmd: 'read', selector: 'h2#title' })).text === 'HUD', JSON.stringify(m));
	await ws.rpc('DOM.undo', {});
	const footerNow = await byId(ws, 'footer');
	const bagNow = await byId(ws, 'bag');
	m = await ws.rpc('DOM.moveTo', { nodeId: footerNow.nodeId, targetNodeId: bagNow.nodeId, insertBeforeNodeId: bagNow.children[0].nodeId });
	check('an element is dragged into another', !m.error && (await game({ cmd: 'read', selector: '#bag > #footer' })).found, JSON.stringify(m));
	m = await ws.rpc('DOM.undo', {});
	check('and back', !m.error && !(await game({ cmd: 'read', selector: '#bag > #footer' })).found && (await game({ cmd: 'read', selector: '#footer' })).found, JSON.stringify(m));
	check('page edits are not written to the file', html() === fileBefore);
	check('the button\'s handler still runs after all that', await (async () => { const b = await game({ cmd: 'read', selector: '#use' }); const c = await game({ cmd: 'click', x: b.x, y: b.y }); await sleep(200); return (await game({ cmd: 'read', selector: '#use' })).clicks === c.clicks + (c.clicks > b.clicks ? 0 : 1); })());

	// Picking on the game, and the overlays.
	const at = await game({ cmd: 'read', selector: '#use' });
	from = ws.events.length;
	await ws.rpc('Overlay.setInspectMode', { mode: 'searchForNode', highlightConfig: {} });
	await game({ cmd: 'click', x: at.x, y: at.y });
	const picked = await ws.waitEvent('Overlay.inspectNodeRequested', 4000, from);
	const pushed = picked && await ws.rpc('DOM.pushNodesByBackendIdsToFrontend', { backendNodeIds: [picked.params.backendNodeId] });
	const pickedHtml = pushed && await ws.rpc('DOM.getOuterHTML', { nodeId: pushed.result.nodeIds[0] });
	check('a click on the game picks the element', !!pickedHtml?.result?.outerHTML.includes('Sword'), JSON.stringify(pickedHtml));
	check('and the game does not get that click', (await game({ cmd: 'read', selector: '#use' })).clicks === at.clicks);
	const nodes = (await game({ cmd: 'read', selector: '#use' })).nodes;
	m = await ws.rpc('Overlay.setShowFlexOverlays', { flexNodeHighlightConfigs: [{ nodeId: (await byId(ws, 'bag')).nodeId, flexContainerHighlightConfig: {} }] });
	await sleep(200);
	if (process.env.SHOTS) { await ws.rpc('Overlay.highlightNode', { nodeId: use.nodeId, highlightConfig: {} }); await game({ cmd: 'shot', path: path.join(process.env.SHOTS, 'game_overlay.png') }); await ws.rpc('Overlay.hideHighlight', {}); }
	check('a flex overlay is drawn over the game', !m.error && (await game({ cmd: 'read', selector: '#use' })).nodes >= nodes, JSON.stringify(m));
	await ws.rpc('Overlay.setShowFlexOverlays', { flexNodeHighlightConfigs: [] });

	// A paused game answers, and a scene that is loaded again keeps its client.
	await game({ cmd: 'pause', on: true });
	check('a paused game answers', (await computed(ws, (await byId(ws, 'use')).nodeId, 'width')) === '80px' || (await computed(ws, (await byId(ws, 'use')).nodeId, 'width')) === '90px');
	await game({ cmd: 'pause', on: false });
	from = ws.events.length;
	await game({ cmd: 'scene' });
	check('the scene loaded again is a new document', !!(await ws.waitEvent('DOM.documentUpdated', 6000, from)));
	check('of the same connection, with the page in it', !ws.closed && !!(await until(async () => byId(ws, 'title'), 4000)));

	// A long answer comes whole.
	const big = 'x'.repeat(600000);
	const t2 = await byId(ws, 'footer');
	await ws.rpc('DOM.setOuterHTML', { nodeId: t2.nodeId, outerHTML: `<p id="footer">${big.slice(0, 500000)}</p>` });
	const b2 = await byId(ws, 'bag');
	for (let i = 0; i < 2; i++) await ws.rpc('DOM.copyTo', { nodeId: (await byId(ws, 'footer')).nodeId, targetNodeId: b2.nodeId }, 8000);
	const long = await ws.rpc('DOM.getOuterHTML', { nodeId: (await ws.rpc('DOM.getDocument', { depth: -1 }, 8000)).result.root.nodeId }, 8000);
	check('an answer of 1.5 million characters arrives in pieces and whole', long.result?.outerHTML.length > 1500000 && long.result.outerHTML.includes('</p>'), `${long.result?.outerHTML.length}`);
	check('a message that is not the protocol is an error, as it is for the editor\'s page', await (async () => { ws.send((await import('./cdp_client.mjs')).frame(1, 'nonsense')); return ws.until(() => ws.frames.some((f) => f.message?.error)); })());

	// The console reads the game (board task 669): expressions with the game's names, objects that open, and what the game prints.
	const ev = (expression, extra = {}) => ws.rpc('Runtime.evaluate', { expression, ...extra });
	const ok = async (expression, extra) => { const r = await ev(expression, extra); return r.result?.exceptionDetails ? null : r.result?.result; };
	const thrown = async (expression, extra) => (await ev(expression, extra)).result?.exceptionDetails ? (await ev(expression, extra)).result.result.description : '';
	check('the console reads a live value of the game: model.gold * 2', (await ok('model.gold * 2'))?.value === 240);
	check('an autoload by its name', (await ok('Stats.level'))?.value === 7);
	check('an element of the page through a call', (await ok("view.get_element_by_id('title').text_content"))?.value === 'HUD');
	check('and $(\'selector\') inside a longer expression', (await ok("$('#title').text_content + '!'"))?.value === 'HUD!');
	check('an engine singleton', (await ok('Engine.get_frames_drawn() > 0'))?.value === true);
	check('the scene tree and its root', (await ok('tree.root.name'))?.value === 'root' && (await ok('scene.name'))?.value === 'Game');
	check('a name that does not exist is a ReferenceError', /^ReferenceError: nosuchname is not defined/.test(await thrown('nosuchname')), await thrown('nosuchname'));
	check('what the frontend asks while typing (throwOnSideEffect) does not run a script method', /EvalError/.test(await thrown('model.add_gold(5)', { throwOnSideEffect: true, timeout: 500 })) && (await game({ cmd: 'hero' })).gold === 120);
	check('pressing Enter runs it', (await ok('model.add_gold(5)'))?.value === 125 && (await game({ cmd: 'hero' })).gold === 125);
	await ok('model.add_gold(-5)');
	const hero = await ok('model', { generatePreview: true, objectGroup: 'console' });
	check('the model is an object named by its script class, with a preview of its variables', hero?.className === 'Hero' && hero.preview?.properties.map((p) => p.name).join() === 'gold,items,position,label', JSON.stringify(hero));
	const own = (await ws.rpc('Runtime.getProperties', { objectId: hero.objectId, ownProperties: true, generatePreview: true })).result;
	check('it opens to its script variables, then its methods, with the script and class as internal rows', own.result[0].name === 'gold' && own.result[0].value.value === 120 && own.result.some((p) => p.name === 'add_gold' && p.value.type === 'function') && own.internalProperties.some((p) => p.name === '[[script]]' && p.value.value === 'res://hero.gd'), JSON.stringify(own).slice(0, 400));
	check('the accessor call gets no rows, so none is listed twice', (await ws.rpc('Runtime.getProperties', { objectId: hero.objectId, accessorPropertiesOnly: true })).result.result.length === 0);
	const pos = own.result.find((p) => p.name === 'position').value;
	check('a Vector2 is its own text, and opens to its components', pos.description === 'Vector2(3, 4)' && (await ws.rpc('Runtime.getProperties', { objectId: pos.objectId })).result.result.map((p) => p.name + '=' + p.value.value).join() === 'x=3,y=4');
	await ws.rpc('Runtime.releaseObjectGroup', { objectGroup: 'console' });
	check('a group let go is no object any more', !!(await ws.rpc('Runtime.getProperties', { objectId: hero.objectId })).error);
	check('the globals the frontend completes from', (await ws.rpc('Runtime.globalLexicalScopeNames', { executionContextId: 1 })).result.names.some((n) => n === 'Stats') && (await ws.rpc('Runtime.globalLexicalScopeNames', { executionContextId: 1 })).result.names.includes('Hero'));
	await game({ cmd: 'temp' });
	const temp = await ok("root.get_node('Game/Temp')", { objectGroup: 'console' });
	check('a node is an object with its name', /Temp/.test(temp?.description || ''), JSON.stringify(temp));
	await game({ cmd: 'temp_free' });
	const freed = (await ws.rpc('Runtime.getProperties', { objectId: temp.objectId })).result;
	check('a node that was freed says so, and nothing breaks', freed.result.length === 0 && freed.internalProperties[0].name === '[[state]]');
	check('and the console still answers', (await ok('model.gold'))?.value === 120);
	// What the game prints.
	const readyLine = fs.readFileSync(path.join(PROJECT, 'game.gd'), 'utf8').split('\n').findIndex((l) => l.includes('print("game ready')) ;
	const calls = () => ws.events.filter((e) => e.method === 'Runtime.consoleAPICalled');
	const textOf = (e) => e.params.args.map((a) => a.value).join('|');
	const ready = calls().find((e) => /game ready/.test(textOf(e)));
	check('a print() from before the client attached is listed, with its script and line', !!ready && ready.params.type === 'log' && ready.params.stackTrace?.callFrames[0].url.endsWith('/game.gd') && ready.params.stackTrace.callFrames[0].lineNumber === readyLine, JSON.stringify(ready));
	check('its text is a value after a fixed "%s", so a % in it is not a format', ready?.params.args[0].value === '%s');
	let n = calls().length;
	await game({ cmd: 'say', kind: 'print', text: 'a 100%d and %c here' });
	await game({ cmd: 'say', kind: 'warn', text: 'a warning' });
	await game({ cmd: 'say', kind: 'error', text: 'an error' });
	check('print, push_warning and push_error arrive as log, warning and error', await ws.until(() => calls().length >= n + 3, 6000), `${calls().length - n}`);
	const fresh = calls().slice(n);
	check('in order, with the text as written', fresh.map((e) => e.params.type).join() === 'log,warning,error' && textOf(fresh[0]).includes('a 100%d and %c here') && /a warning/.test(textOf(fresh[1])), JSON.stringify(fresh.map(textOf)));
	check('push_error of a script has the script and the line of the call', /game\.gd$/.test(fresh[2].params.stackTrace?.callFrames[0].url || '') && fresh[2].params.stackTrace.callFrames[0].lineNumber > 0, JSON.stringify(fresh[2].params.stackTrace));
	n = calls().length;
	await game({ cmd: 'flood', n: 600 });
	await sleep(2500);
	const flood = calls().slice(n);
	check('a flood of 600 prints reaches the client capped, with the count of what was dropped', flood.length > 20 && flood.length < 400 && flood.some((e) => /messages of the game were not shown/.test(textOf(e))), `${flood.length}`);
	check('and the game and the console go on', (await ok('model.gold'))?.value === 120);

	// Changing things (board task 670): statements, console variables, editing a value in an opened object, completion, an input that waits.
	check('an assignment is a statement: model.gold = 500 changes the game and answers the value', (await ok('model.gold = 500'))?.value === 500 && (await game({ cmd: 'hero' })).gold === 500);
	check('a variable made in the console is kept, in an expression and in a statement', (await ok('var n = 4'))?.type === 'undefined' && (await ok('n * 2'))?.value === 8 && (await ok('n += 1\nn'))?.value === 5);
	check('a loop over the game\'s own values, the last line as the answer', (await ok('var t = 0\nfor i in model.items:\n\tt += i.price\nt'))?.value === 40);
	const bad = await ev('var a = 1\nvar b = nosuch +');
	check('a statement that does not compile is a red SyntaxError with its line', /^SyntaxError:/.test(bad.result?.result?.description) && /line 2/.test(bad.result.result.description) && bad.result.exceptionDetails.lineNumber === 1, JSON.stringify(bad.result));
	check('a script error of a statement is the answer, and the game goes on', /^Error:/.test(await thrown('model.gold = 1\nmodel.no_such_method()')) && (await ok('model.gold'))?.value === 1);
	const incomplete = async (expression) => /^SyntaxError: Unexpected end of input/.test((await ws.rpc('Runtime.compileScript', { expression, sourceURL: '', persistScript: false, executionContextId: 1 })).result?.exceptionDetails?.exception?.description || '');
	check('the prompt is told that a line is cut short (Enter adds a line), and that a finished one is not', (await incomplete('for i in 3:')) && (await incomplete('model.gold +')) && !(await incomplete('model.gold * 2')) && !(await incomplete('model.gold = 5')));
	check('a preview never runs a statement', /^SyntaxError/.test(await thrown('model.gold = 77', { throwOnSideEffect: true, timeout: 500 })) && (await ok('model.gold'))?.value === 1);
	const hero2 = await ok('model', { objectGroup: 'console', generatePreview: true });
	const edit = (id, name, arg) => ws.rpc('Runtime.callFunctionOn', { objectId: id, functionDeclaration: 'function(a, b) { this[a] = b; }', arguments: [{ value: name }, arg], silent: true });
	check('an edit in an opened object (the recorded call) writes the value, as the type the property has', !(await edit(hero2.objectId, 'gold', { value: 250 })).result?.exceptionDetails && (await game({ cmd: 'hero' })).gold === 250);
	const wrong = await edit(hero2.objectId, 'gold', { value: 2.5 });
	check('a value the property cannot take is a red error and changes nothing', /whole number/.test(wrong.result?.result?.description) && (await game({ cmd: 'hero' })).gold === 250, JSON.stringify(wrong.result));
	const posId = (await ws.rpc('Runtime.getProperties', { objectId: hero2.objectId, ownProperties: true })).result.result.find((r) => r.name === 'position').value.objectId;
	check('a part of a Vector2 is written back to the object it belongs to', !(await edit(posId, 'x', { value: 9 })).result?.exceptionDetails && (await ok('model.position'))?.description === 'Vector2(9, 4)');
	const completion = (await ws.rpc('Runtime.getProperties', { objectId: hero2.objectId, ownProperties: false, accessorPropertiesOnly: false, nonIndexedPropertiesOnly: true, generatePreview: false })).result.result.map((r) => r.name);
	check('completion after a dot lists the variables, the script\'s methods and the engine\'s', ['gold', 'add_gold', 'get_class'].every((n) => completion.includes(n)) && !completion.includes('_init'), completion.slice(0, 12).join());
	const rowsOnly = (await ws.rpc('Runtime.getProperties', { objectId: hero2.objectId, ownProperties: true })).result.result.map((r) => r.name);
	check('and opening the object does not list the engine\'s methods', !rowsOnly.includes('get_class'));
	const waited = ev('var w = 5\nawait tree.create_timer(0.3).timeout\nw + 1');
	check('an input that awaits a signal does not hold the console: another answers meanwhile', (await ok('model.gold'))?.value === 250);
	check('and its answer arrives when the signal does', (await waited).result?.result?.value === 6);
	check('a variable the console made outlives a statement that failed', (await ok('n'))?.value === 5);
	await ok('model.gold = 120');
	await ok('model.position = Vector2(3, 4)');

	// Stopped at a breakpoint, the game draws no frame and its page still answers.
	await game({ cmd: 'count', on: true });
	await game({ cmd: 'break' });
	await sleep(1500);
	const still = async () => (await byId(ws, 'score')).nodeId && (await ws.rpc('DOM.getOuterHTML', { nodeId: (await byId(ws, 'score')).nodeId })).result.outerHTML;
	const one = await still();
	await sleep(500);
	check('a game stopped at a breakpoint answers, and stands still', !!one && one === await still(), `${one}`);
	check('and its console reads a value and answers an expression', (await ok('model.gold * 3'))?.value === 360);
	// The console sees the frame the game stopped in (game.gd, _process): its locals and its members, and a member can be changed.
	check('at a breakpoint the console reads the frame\'s local and member names', (await ok('cmd.cmd'))?.value === 'break' && (await ok('hero.gold'))?.value === 120);
	check('a member of the frame is changed by a statement, and a local is a copy', (await ok('clicks = 41\nclicks'))?.value === 41 && (await ok('clicks'))?.value === 41 && (await ok('cmd = 5\ncmd'))?.value === 5 && (await ok('cmd.cmd'))?.value === 'break');
	check('and the names of the frame are completed', (await ws.rpc('Runtime.globalLexicalScopeNames', { executionContextId: 1 })).result.names.includes('cmd'));

	// The game ends, and runs again.
	await editor({ cmd: 'stop' });
	await ws.waitClose(8000);
	check('the client is closed when the game stops', ws.closed || ws.closeCode === 1001, `${ws.closeCode}`);
	check('and its pages leave the list', !!(await until(async () => (await list()).length === 1, 8000)));
	check('the editor\'s own page still answers', (await wsConnect({ id: before[0].id })).status === 101);
	await editor({ cmd: 'play' });
	const second = await target('game.html');
	check('the next run has the same ids, so Reconnect finds it', second?.id === hud.id, second?.id);
	ws = await attach(second.id);
	check('and shows its page', !!(await until(async () => byId(ws, 'title'), 4000)));
	await editor({ cmd: 'stop' });
	await editor({ cmd: 'quit' });
	console.log(`[CDP-TEST] game: ${stats.passes} passed, ${stats.failures} failed`);
	process.exit(stats.failures);
}

main().catch(async (e) => {
	console.log('[CDP-TEST] FAIL the test itself broke: ' + (e.stack || e));
	await editor({ cmd: 'stop' }).catch(() => {});
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(99);
});
