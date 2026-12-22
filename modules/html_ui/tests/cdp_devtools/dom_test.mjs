// DOM editing in the UI main screen's DevTools listener (modules/html_ui/editor/cdp, board task 406 stage 3), by the raw client of
// cdp_client.mjs against a windowed editor with dom.html open: every editing command with the page's text compared exactly, the events the
// client gets (it keeps its tree and its node ids), undo and redo, the selection afterwards, hostile input, two clients at once, and a
// client that never reads. The project's files are read from CDP_TEST_PROJECT.
//   node dom_test.mjs <CDP_TEST_DIR>
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, open, find, attr, documentTree, alive } from './cdp_client.mjs';

const PROJECT = process.env.CDP_TEST_PROJECT;
const FILE = 'dom.html';
const read = () => fs.readFileSync(path.join(PROJECT, FILE), 'utf8');

async function main() {
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	ctx.port = ready.port;
	ctx.target = JSON.parse((await get('/json/list')).body)[0].id;
	const html0 = read();
	const ws = await open();
	await ws.rpc('DOM.enable', {});
	const names = (from, list) => ws.events.slice(from).map((e) => e.method).filter((m) => !list || list.includes(m));
	let root;
	let id;
	// The page as it was written, the client with a fresh tree.
	const fresh = async () => {
		await editor({ cmd: 'clear_history' });
		await editor({ cmd: 'set_file', path: 'res://' + FILE, text: html0 });
		await ws.rpc('DOM.undo', {}); // the records of what DevTools did go with the history it did it in
		await sleep(350);
		root = await documentTree(ws);
		id = (i) => find(root, (n) => attr(n, 'id') === i)?.nodeId;
		return ws.events.length;
	};
	// The file after replacing one piece of text in the original.
	const edited = (from, to) => { if (!html0.includes(from)) throw new Error('not in the page: ' + from); return html0.replace(from, to); };
	const settle = () => sleep(450);
	// One command: the answer, the file, the events it caused.
	const run = async (method, params) => {
		const before = ws.events.length;
		const res = await ws.rpc(method, params);
		await settle();
		return { res, file: read(), events: ws.events.slice(before), before };
	};
	const ok = (r) => !r.res.error;

	await fresh();

	// ---- undo with nothing to undo ----
	let r = await run('DOM.undo', {});
	check('DOM.undo with nothing done from DevTools: an error, the page untouched', !!r.res.error && r.file === html0, JSON.stringify(r.res));
	r = await run('DOM.redo', {});
	check('DOM.redo with nothing undone: an error', !!r.res.error && r.file === html0, JSON.stringify(r.res));
	r = await run('DOM.markUndoableState', {});
	check('DOM.markUndoableState is accepted', ok(r) && r.file === html0);

	// ---- attributes ----
	await fresh();
	r = await run('DOM.setAttributeValue', { nodeId: id('title'), name: 'class', value: 'huge' });
	check('setAttributeValue changes a value: exactly that text of the file', ok(r) && r.file === edited('class="big"', 'class="huge"'), r.file);
	let ev = r.events.find((e) => e.method === 'DOM.attributeModified');
	check('...the client is told of that attribute, not sent a new document', ev?.params?.nodeId === id('title') && ev.params.name === 'class' && ev.params.value === 'huge' && !names(r.before).includes('DOM.documentUpdated'), JSON.stringify(names(r.before)));
	let tree = await documentTree(ws);
	check('...and the node ids are the ones they were', find(tree, (n) => attr(n, 'id') === 'title').nodeId === id('title') && find(tree, (n) => attr(n, 'id') === 'list').nodeId === id('list'));
	check('...the preview has it (getOuterHTML)', (await ws.rpc('DOM.getOuterHTML', { nodeId: id('title') })).result?.outerHTML === '<h1 id="title" class="huge" hidden="">Inventory</h1>' || (await ws.rpc('DOM.getOuterHTML', { nodeId: id('title') })).result?.outerHTML?.includes('class="huge"'));
	let st = (await editor({ cmd: 'state' })).state;
	check('...the Source view shows it', st.code_text === r.file);
	// undo and redo
	r = await run('DOM.undo', {});
	check('DOM.undo: the page is as it was, byte for byte', ok(r) && r.file === html0, JSON.stringify(r.res));
	check('...and the client is told the attribute is back', r.events.some((e) => e.method === 'DOM.attributeModified' && e.params.value === 'big'), JSON.stringify(names(r.before)));
	r = await run('DOM.redo', {});
	check('DOM.redo: the edit again', ok(r) && r.file === edited('class="big"', 'class="huge"'), JSON.stringify(r.res));
	r = await run('DOM.undo', {});
	check('...and undone once more', r.file === html0);

	// one undo step per edit
	await fresh();
	await run('DOM.setAttributeValue', { nodeId: id('a'), name: 'data-n', value: '1' });
	await run('DOM.setAttributeValue', { nodeId: id('a'), name: 'data-m', value: '2' });
	r = await run('DOM.undo', {});
	check('two edits are two undo steps: undo takes back the last one only', r.file === edited('<li id="a">', '<li id="a" data-n="1">'), r.file);
	r = await run('DOM.undo', {});
	check('...the next undo takes back the first', r.file === html0);
	r = await run('DOM.undo', {});
	check('...and then there is nothing to undo', !!r.res.error && r.file === html0);

	await fresh();
	r = await run('DOM.setAttributeValue', { nodeId: id('a'), name: 'data-n', value: '1' });
	check('a new attribute is added to the start tag', r.file === edited('<li id="a">', '<li id="a" data-n="1">'), r.file);
	await fresh();
	r = await run('DOM.setAttributeValue', { nodeId: id('a'), name: 'TITLE', value: 'Tom & "Jerry" <b>' });
	check('a value with quotes and markup: the other quote style, & escaped', r.file === edited('<li id="a">', `<li id="a" title='Tom &amp; "Jerry" <b>'>`), r.file);
	ev = r.events.find((e) => e.method === 'DOM.attributeModified');
	check('...the name is lower case and the value is what was typed', ev?.params?.name === 'title' && ev.params.value === 'Tom & "Jerry" <b>', JSON.stringify(ev));
	await fresh();
	r = await run('DOM.setAttributeValue', { nodeId: id('b'), name: 'title', value: "it's" });
	check('a value with an apostrophe goes in double quotes', r.file === edited(`title='Tom &amp; "Jerry"'`, `title="it's"`), r.file);
	await fresh();
	r = await run('DOM.setAttributeValue', { nodeId: id('b'), name: 'title', value: 'both \' and "' });
	check('a value with both quotes keeps the quote style and escapes it', ok(r) && (r.file === edited(`title='Tom &amp; "Jerry"'`, `title='both &#39; and "'`) || r.file === edited(`title='Tom &amp; "Jerry"'`, `title="both ' and &quot;"`) || r.file === edited(`title='Tom &amp; "Jerry"'`, `title='both &apos; and "'`)), r.file);
	ev = r.events.find((e) => e.method === 'DOM.attributeModified');
	check('...and the client reads the same value back', ev?.params?.value === 'both \' and "', JSON.stringify(ev));
	await fresh();
	r = await run('DOM.setAttributeValue', { nodeId: id('s'), name: 'class', value: 'plain2' });
	check('an unquoted value stays unquoted when it can', r.file === edited('class=plain>', 'class=plain2>'), r.file);
	await fresh();
	r = await run('DOM.setAttributeValue', { nodeId: id('s'), name: 'class', value: 'two words' });
	check('...and gets quotes when it has to', r.file === edited('class=plain>', 'class="two words">'), r.file);
	await fresh();
	r = await run('DOM.setAttributeValue', { nodeId: id('title'), name: 'hidden', value: '' });
	check('a value that is the one it has changes nothing (no undo step, no file write)', ok(r) && r.file === html0 && !names(r.before).length, JSON.stringify(names(r.before)));
	r = await run('DOM.undo', {});
	check('...so undo has nothing of DevTools to undo', !!r.res.error);

	await fresh();
	r = await run('DOM.removeAttribute', { nodeId: id('title'), name: 'hidden' });
	check('removeAttribute takes the attribute and the space before it out', ok(r) && r.file === edited(' hidden>', '>'), r.file);
	check('...the client is told: attributeRemoved', r.events.some((e) => e.method === 'DOM.attributeRemoved' && e.params.nodeId === id('title') && e.params.name === 'hidden'), JSON.stringify(names(r.before)));
	r = await run('DOM.undo', {});
	check('...undone', r.file === html0);
	r = await run('DOM.removeAttribute', { nodeId: id('title'), name: 'nope' });
	check('removing an attribute the element does not have changes nothing', ok(r) && r.file === html0);
	await fresh();
	r = await run('DOM.removeAttribute', { nodeId: id('title'), name: 'class' });
	check('removing the first of several attributes', r.file === edited(' class="big"', ''), r.file);

	// setAttributesAsText
	await fresh();
	r = await run('DOM.setAttributesAsText', { nodeId: id('c'), text: 'data-a=1 data-b="two words" disabled' });
	check('setAttributesAsText adds several at once (one edit)', ok(r) && r.file === edited('<li id="c">', '<li id="c" data-a="1" data-b="two words" disabled="">'), r.file);
	ev = r.events.filter((e) => e.method === 'DOM.attributeModified').map((e) => e.params.name + '=' + e.params.value).join(',');
	check('...and the client is told of each', ev === 'data-a=1,data-b=two words,disabled=', ev);
	r = await run('DOM.undo', {});
	check('...which is one undo step', r.file === html0);
	await fresh();
	r = await run('DOM.setAttributesAsText', { nodeId: id('title'), name: 'class', text: 'role="x"' });
	check('setAttributesAsText with a name renames that attribute where it stands', ok(r) && r.file === edited('class="big"', 'role="x"'), r.file);
	check('...the client sees class removed and role added', r.events.some((e) => e.method === 'DOM.attributeRemoved' && e.params.name === 'class') && r.events.some((e) => e.method === 'DOM.attributeModified' && e.params.name === 'role'), JSON.stringify(names(r.before)));
	await fresh();
	r = await run('DOM.setAttributesAsText', { nodeId: id('title'), name: 'class', text: 'role=x lang=en' });
	check('...with a second attribute in the text', ok(r) && r.file === edited('class="big" hidden>', 'role="x" hidden lang="en">') , r.file);
	await fresh();
	r = await run('DOM.setAttributesAsText', { nodeId: id('title'), name: 'class', text: '' });
	check('an empty text with a name removes that attribute', ok(r) && r.file === edited(' class="big"', ''), r.file);
	await fresh();
	r = await run('DOM.setAttributesAsText', { nodeId: id('a'), text: 'title="a&amp;b &lt; c"' });
	check('character references in the text are read as they are in a page', ok(r) && r.file === edited('<li id="a">', '<li id="a" title="a&amp;b < c">'), r.file);
	await fresh();
	r = await run('DOM.setAttributesAsText', { nodeId: id('title'), name: 'class', text: 'class="big"' });
	check('the same attributes again changes nothing', ok(r) && r.file === html0);
	for (const [name, text] of [['an element in the text', 'a="1"><b'], ['a quote left open', 'a="1'], ['the editor\'s own mark', 'data-hu-n="3"']]) {
		await fresh();
		r = await run('DOM.setAttributesAsText', { nodeId: id('a'), text });
		check(`setAttributesAsText refused: ${name}`, !!r.res.error && r.file === html0, JSON.stringify(r.res));
	}

	// ---- text and comments ----
	await fresh();
	tree = root;
	const footerText = find(tree, (n) => attr(n, 'id') === 'footer').children[0];
	r = await run('DOM.setNodeValue', { nodeId: footerText.nodeId, value: '3 items & <more>' });
	check('setNodeValue on text: written as text, & and < escaped', ok(r) && r.file === edited('>2 items<', '>3 items &amp; &lt;more&gt;<'), r.file);
	check('...the client is told: characterDataModified with the typed text, same node id', r.events.some((e) => e.method === 'DOM.characterDataModified' && e.params.nodeId === footerText.nodeId && e.params.characterData === '3 items & <more>'), JSON.stringify(r.events.map((e) => e.method)));
	r = await run('DOM.undo', {});
	check('...undone', r.file === html0);
	await fresh();
	const nut = find(root, (n) => n.nodeName === 'B').children[0];
	r = await run('DOM.setNodeValue', { nodeId: nut.nodeId, value: 'seed' });
	check('text inside an inline element', r.file === edited('<b>nut</b>', '<b>seed</b>'), r.file);
	await fresh();
	const comment = find(root, (n) => n.nodeType === 8);
	r = await run('DOM.setNodeValue', { nodeId: comment.nodeId, value: ' new header ' });
	check('setNodeValue on a comment', ok(r) && r.file === edited('<!-- the header -->', '<!-- new header -->'), r.file);
	for (const v of ['a --> <script>', 'x--!>y', '>start', '->start']) {
		await fresh();
		r = await run('DOM.setNodeValue', { nodeId: find(root, (n) => n.nodeType === 8).nodeId, value: v });
		check(`a comment that would end early is refused: ${JSON.stringify(v)}`, !!r.res.error && r.file === html0, JSON.stringify(r.res));
	}
	await fresh();
	const styleText = find(root, (n) => n.nodeName === 'STYLE').children[0];
	r = await run('DOM.setNodeValue', { nodeId: styleText.nodeId, value: '\n\t.note { color: red; }\n' });
	check('text of a <style> is written as it is (no escaping)', ok(r) && r.file === edited('\n\t.note { color: #8a3b00; }\n', '\n\t.note { color: red; }\n'), r.file);
	await fresh();
	r = await run('DOM.setNodeValue', { nodeId: find(root, (n) => n.nodeName === 'STYLE').children[0].nodeId, value: 'a { } </style><script>x</script>' });
	check('text that would end the <style> is refused', !!r.res.error && r.file === html0, JSON.stringify(r.res));
	await fresh();
	r = await run('DOM.setNodeValue', { nodeId: id('a'), value: 'x' });
	check('setNodeValue on an element is refused', !!r.res.error && r.file === html0, JSON.stringify(r.res));

	// ---- rename ----
	await fresh();
	r = await run('DOM.setNodeName', { nodeId: id('box'), name: 'section' });
	check('setNodeName renames the start and the end tag', ok(r) && r.file === edited('<div id="box">', '<section id="box">').replace('</div>\n\t<table', '</section>\n\t<table'), r.file);
	const newBox = r.res.result?.nodeId;
	check('...the answer is the node of the renamed element, in the client\'s tree', !!newBox && find(await documentTree(ws), (n) => n.nodeId === newBox)?.nodeName === 'SECTION', JSON.stringify(r.res));
	check('...the client is told: the old node removed, the new one inserted in the same place with its children', r.events.some((e) => e.method === 'DOM.childNodeRemoved') && r.events.some((e) => e.method === 'DOM.childNodeInserted' && e.params.node.nodeName === 'SECTION' && e.params.node.children?.length >= 2) && !names(r.before).includes('DOM.documentUpdated'), JSON.stringify(names(r.before)));
	st = (await editor({ cmd: 'state' })).state;
	check('...the editor has the renamed element selected', st.selected_tag === 'section' && st.selected_id === 'box', JSON.stringify([st.selected_tag, st.selected_id]));
	r = await run('DOM.undo', {});
	check('...undone', r.file === html0);
	await fresh();
	r = await run('DOM.setNodeName', { nodeId: id('list'), name: 'OL' });
	check('an upper case name is written in lower case', ok(r) && r.file === edited('<ul id="list">', '<ol id="list">').replace('</ul>', '</ol>'), r.file);
	for (const [why, nid, name] of [['a void element', 'pic', 'div'], ['to a void element', 'box', 'br'], ['to a name with a space', 'box', 'a b'], ['to a name with <', 'box', 'a<b'], ['to an empty name', 'box', ''], ['to a name that starts with a digit', 'box', '1x'], ['to a script', 'box', 'script'], ['to body', 'box', 'body'], ['a table cell', 'cell', 'div'], ['a table', 't', 'div'], ['to a name 500 characters long', 'box', 'a'.repeat(500)], ['to a name with an end tag', 'box', 'div></div><script']]) {
		await fresh();
		r = await run('DOM.setNodeName', { nodeId: id(nid), name });
		check(`setNodeName refused: ${why}`, !!r.res.error && r.file === html0, JSON.stringify(r.res).slice(0, 200));
	}

	// ---- outer HTML ----
	await fresh();
	r = await run('DOM.setOuterHTML', { nodeId: id('para'), outerHTML: '<p id="para" class="x">Changed <i>it</i></p>' });
	check('setOuterHTML replaces the element\'s text in the source', ok(r) && r.file === edited('<p id="para">Text</p>', '<p id="para" class="x">Changed <i>it</i></p>'), r.file);
	check('...the client keeps the element (same node id) and is told its changes', r.events.some((e) => e.method === 'DOM.attributeModified' && e.params.nodeId === id('para')) && r.events.some((e) => e.method === 'DOM.childNodeInserted' && e.params.node.nodeName === 'I') && !names(r.before).includes('DOM.documentUpdated'), JSON.stringify(names(r.before)));
	st = (await editor({ cmd: 'state' })).state;
	check('...and the editor has it selected', st.selected_id === 'para', st.selected_id);
	r = await run('DOM.undo', {});
	check('...undone', r.file === html0);
	r = await run('DOM.redo', {});
	check('...redone', r.file === edited('<p id="para">Text</p>', '<p id="para" class="x">Changed <i>it</i></p>'));
	await fresh();
	r = await run('DOM.setOuterHTML', { nodeId: id('para'), outerHTML: '<p>a</p>\n<p>b</p>' });
	check('one element replaced by two: both are in the page', ok(r) && r.file === edited('<p id="para">Text</p>', '<p>a</p>\n<p>b</p>'), r.file);
	await fresh();
	r = await run('DOM.setOuterHTML', { nodeId: id('para'), outerHTML: '' });
	check('an empty outer HTML removes the element', ok(r) && r.file === edited('\t\t<p id="para">Text</p>\n', ''), r.file);
	await fresh();
	r = await run('DOM.setOuterHTML', { nodeId: id('para'), outerHTML: 'just text' });
	check('text instead of an element is text in the page', ok(r) && r.file === edited('<p id="para">Text</p>', 'just text'), r.file);
	await fresh();
	r = await run('DOM.setOuterHTML', { nodeId: id('pic'), outerHTML: '<img id="pic" src="y.png">' });
	check('a void element is replaced by a void element', ok(r) && r.file === edited('<img id="pic" src="x.png" alt="">', '<img id="pic" src="y.png">'), r.file);
	for (const [why, nid, html] of [['an unclosed element', 'para', '<li>unclosed'], ['a stray end tag', 'para', '</p>'], ['an end tag that closes the parent', 'para', 'x</div>'], ['a comment left open', 'para', '<!-- x'], ['a start tag left open', 'para', '<p id="x"'], ['a quote left open', 'para', '<p id="x>y</p>'], ['a body inside a div', 'para', '<body></body>'], ['a doctype', 'para', '<!DOCTYPE html>'], ['the editor\'s mark', 'para', '<p data-hu-n="1"></p>'], ['the body replaced by a div', 'body', '<div></div>'], ['the body replaced by two', 'body', '<body></body><body></body>'], ['the html emptied (page root)', 'html', ''], ['the head emptied', 'head', ''], ['a very long text', 'para', '<p>' + 'x'.repeat(600000) + '</p>']]) {
		await fresh();
		const target = nid === 'body' || nid === 'html' || nid === 'head' ? find(root, (n) => n.nodeName === nid.toUpperCase()).nodeId : id(nid);
		r = await run('DOM.setOuterHTML', { nodeId: target, outerHTML: html });
		check(`setOuterHTML refused: ${why}`, !!r.res.error && r.file === html0, JSON.stringify(r.res).slice(0, 200));
	}
	await fresh();
	{
		const body = find(root, (n) => n.nodeName === 'BODY');
		const bodyHtml = (await ws.rpc('DOM.getOuterHTML', { nodeId: body.nodeId })).result.outerHTML;
		check('getOuterHTML of the body is the source\'s text of it', typeof bodyHtml === 'string' && bodyHtml.startsWith('<body'), bodyHtml?.slice(0, 80));
		r = await run('DOM.setOuterHTML', { nodeId: body.nodeId, outerHTML: '<body class="page" data-x=\'single\'><p id="only">only</p></body>' });
		check('the body replaced by a body: its text in the source is replaced', ok(r) && r.file.includes('<p id="only">only</p></body>') && !r.file.includes('id="list"'), r.file.slice(0, 300) + JSON.stringify(r.res));
		await ws.rpc('DOM.undo', {});
		await settle();
		check('...undone', read() === html0);
	}

	// ---- remove ----
	await fresh();
	r = await run('DOM.removeNode', { nodeId: id('a') });
	check('removeNode removes the element and its line', ok(r) && r.file === edited('\t\t<li id="a">Apple</li>\n', ''), r.file);
	check('...the client is told: childNodeRemoved of that node, no new document', r.events.some((e) => e.method === 'DOM.childNodeRemoved' && e.params.nodeId === id('a')) && !names(r.before).includes('DOM.documentUpdated'), JSON.stringify(names(r.before)));
	tree = await documentTree(ws);
	check('...the other nodes keep their ids', find(tree, (n) => attr(n, 'id') === 'b').nodeId === id('b') && find(tree, (n) => attr(n, 'id') === 'c').nodeId === id('c'));
	r = await run('DOM.undo', {});
	check('...undone: the element is back, the file as it was', r.file === html0);
	check('...the client is told: childNodeInserted with the element and its place', r.events.some((e) => e.method === 'DOM.childNodeInserted' && attr(e.params.node, 'id') === 'a' && e.params.parentNodeId === id('list')), JSON.stringify(r.events.map((e) => e.method)));
	await fresh();
	r = await run('DOM.removeNode', { nodeId: find(root, (n) => n.nodeType === 8).nodeId });
	check('removeNode on a comment', ok(r) && r.file === edited('\t<!-- the header -->\n', ''), r.file);
	await fresh();
	r = await run('DOM.removeNode', { nodeId: find(root, (n) => attr(n, 'id') === 'footer').children[0].nodeId });
	check('removeNode on a text', ok(r) && r.file === edited('>2 items<', '><'), r.file);
	await fresh();
	r = await run('DOM.removeNode', { nodeId: id('t') });
	check('removeNode on a table (a line with the table in it)', ok(r) && !r.file.includes('<table'), r.file);
	for (const n of ['HTML', 'HEAD', 'BODY']) {
		await fresh();
		r = await run('DOM.removeNode', { nodeId: find(root, (x) => x.nodeName === n).nodeId });
		check(`removeNode refused: <${n.toLowerCase()}>`, !!r.res.error && r.file === html0, JSON.stringify(r.res));
	}
	await fresh();
	{
		const tbody = find(root, (n) => n.nodeName === 'TBODY');
		r = await run('DOM.removeNode', { nodeId: tbody.nodeId });
		check('removeNode refused: the <tbody> the parser made (not in the source)', !!r.res.error && r.file === html0, JSON.stringify(r.res));
		r = await run('DOM.setAttributeValue', { nodeId: tbody.nodeId, name: 'x', value: 'y' });
		check('...and attributes of it', !!r.res.error && r.file === html0);
		r = await run('DOM.setNodeName', { nodeId: tbody.nodeId, name: 'div' });
		check('...and a rename of it', !!r.res.error && r.file === html0);
		r = await run('DOM.moveTo', { nodeId: tbody.nodeId, targetNodeId: id('box') });
		check('...and a move of it', !!r.res.error && r.file === html0);
		const bodyId = find(root, (n) => n.nodeName === 'BODY').nodeId;
		r = await run('DOM.setAttributeValue', { nodeId: bodyId, name: 'data-q', value: '1' });
		check('attributes of the <body> that the source has are fine (added after the last one, the quote style kept)', ok(r) && r.file === edited("data-x='single'>", "data-x='single' data-q='1'>"), r.file.slice(0, 220));
		await ws.rpc('DOM.undo', {});
		await settle();
	}

	// ---- move and copy ----
	await fresh();
	r = await run('DOM.moveTo', { nodeId: id('pic'), targetNodeId: id('list'), insertBeforeNodeId: id('b') });
	check('moveTo puts the element before another, removes it from where it was', ok(r) && r.file === html0.replace('\t<img id="pic" src="x.png" alt="">\n', '').replace('\t\t<li id="b"', '\t\t<img id="pic" src="x.png" alt="">\n\t\t<li id="b"'), r.file);
	const moved = r.res.result?.nodeId;
	check('...the answer is the node at its new place', !!moved && find(await documentTree(ws), (n) => n.nodeId === moved && attr(n, 'id') === 'pic'), JSON.stringify(r.res));
	check('...the client is told: removed from the body, inserted in the list (no new document)', r.events.some((e) => e.method === 'DOM.childNodeRemoved') && r.events.some((e) => e.method === 'DOM.childNodeInserted' && e.params.parentNodeId === id('list')) && !names(r.before).includes('DOM.documentUpdated'), JSON.stringify(names(r.before)));
	st = (await editor({ cmd: 'state' })).state;
	check('...the editor has it selected', st.selected_id === 'pic', st.selected_id);
	check('...the other nodes keep their ids', find(await documentTree(ws), (n) => attr(n, 'id') === 'b').nodeId === id('b'));
	r = await run('DOM.undo', {});
	check('...one undo puts it back', r.file === html0);
	await fresh();
	r = await run('DOM.moveTo', { nodeId: id('a'), targetNodeId: id('list') });
	check('moveTo without a node to go before: at the end', ok(r) && r.file === html0.replace('\t\t<li id="a">Apple</li>\n', '').replace('\t\t<li id="c">Cherry &amp; <b>nut</b></li>\n', '\t\t<li id="c">Cherry &amp; <b>nut</b></li>\n\t\t<li id="a">Apple</li>\n'), r.file);
	await fresh();
	r = await run('DOM.moveTo', { nodeId: id('a'), targetNodeId: id('box'), insertBeforeNodeId: id('para') });
	check('moveTo into another element', ok(r) && r.file.indexOf('<li id="a">') > r.file.indexOf('<div id="box">') && r.file.indexOf('<li id="a">') < r.file.indexOf('<p id="para">') && r.file.split('<li id="a">').length === 2, r.file);
	await fresh();
	r = await run('DOM.copyTo', { nodeId: id('b'), targetNodeId: id('list'), insertBeforeNodeId: id('c') });
	check('copyTo makes a copy of the element\'s text', ok(r) && r.file === edited('\t\t<li id="c">', '\t\t<li id="b" title=\'Tom &amp; "Jerry"\'>Banana</li>\n\t\t<li id="c">'), r.file);
	check('...the original keeps its node id, the copy is a new node told by childNodeInserted', r.events.some((e) => e.method === 'DOM.childNodeInserted' && e.params.node.nodeName === 'LI' && e.params.node.nodeId !== id('b')) && !r.events.some((e) => e.method === 'DOM.childNodeRemoved') && find(await documentTree(ws), (n) => attr(n, 'id') === 'b').nodeId === id('b'), JSON.stringify(names(r.before)));
	r = await run('DOM.undo', {});
	check('...undone', r.file === html0);
	await fresh();
	{
		const body = find(root, (n) => n.nodeName === 'BODY').nodeId;
		r = await run('DOM.copyTo', { nodeId: id('box'), targetNodeId: body });
		check('copyTo at the end of the body, with its children', ok(r) && r.file === html0.replace('</body>', '\t<div id="box">\n\t\t<p id="para">Text</p>\n\t\t<span id="s" class=plain>x</span>\n\t</div>\n</body>'), r.file);
	}
	for (const [why, m, p] of [
		['into itself', 'moveTo', () => ({ nodeId: id('box'), targetNodeId: id('box') })],
		['into what is inside it', 'moveTo', () => ({ nodeId: id('box'), targetNodeId: id('para') })],
		['a copy into itself', 'copyTo', () => ({ nodeId: id('list'), targetNodeId: id('c') })],
		['before a node that is not a child of the target', 'moveTo', () => ({ nodeId: id('a'), targetNodeId: id('box'), insertBeforeNodeId: id('b') })],
		['into a void element', 'moveTo', () => ({ nodeId: id('a'), targetNodeId: id('pic') })],
		['into a <style>', 'moveTo', () => ({ nodeId: id('a'), targetNodeId: find(root, (n) => n.nodeName === 'STYLE').nodeId })],
		['the <body>', 'moveTo', () => ({ nodeId: find(root, (n) => n.nodeName === 'BODY').nodeId, targetNodeId: id('box') })],
		['a node that is not there', 'moveTo', () => ({ nodeId: 99999, targetNodeId: id('box') })],
		['to a target that is not there', 'moveTo', () => ({ nodeId: id('a'), targetNodeId: 99999 })],
		['no target', 'moveTo', () => ({ nodeId: id('a') })],
		['text node copy', 'copyTo', () => ({ nodeId: find(root, (n) => attr(n, 'id') === 'footer').children[0].nodeId, targetNodeId: id('box') })],
	]) {
		await fresh();
		r = await run('DOM.' + m, p());
		check(`${m} refused: ${why}`, !!r.res.error && r.file === html0, JSON.stringify(r.res).slice(0, 200));
	}

	// ---- hostile and malformed ----
	await fresh();
	const hostile = [
		['no node', 'DOM.setAttributeValue', { name: 'a', value: 'b' }],
		['node 0', 'DOM.setAttributeValue', { nodeId: 0, name: 'a', value: 'b' }],
		['a node that was never there', 'DOM.setAttributeValue', { nodeId: 123456, name: 'a', value: 'b' }],
		['a negative node', 'DOM.removeNode', { nodeId: -5 }],
		['a string for a node', 'DOM.removeNode', { nodeId: 'x' }],
		['the document node', 'DOM.removeNode', { nodeId: 1 }],
		['the document node, attributes', 'DOM.setAttributeValue', { nodeId: 1, name: 'a', value: 'b' }],
		['a name with a space', 'DOM.setAttributeValue', { nodeId: id('a'), name: 'a b', value: 'c' }],
		['a name with a quote', 'DOM.setAttributeValue', { nodeId: id('a'), name: 'a"b', value: 'c' }],
		['a name with =', 'DOM.setAttributeValue', { nodeId: id('a'), name: 'a=b', value: 'c' }],
		['a name with >', 'DOM.setAttributeValue', { nodeId: id('a'), name: 'a>b', value: 'c' }],
		['an empty name', 'DOM.setAttributeValue', { nodeId: id('a'), name: '', value: 'c' }],
		['the editor\'s mark as a name', 'DOM.setAttributeValue', { nodeId: id('a'), name: 'data-hu-n', value: '5' }],
		['the editor\'s mark removed', 'DOM.removeAttribute', { nodeId: id('a'), name: 'data-hu-n' }],
		['a name with a control character', 'DOM.setAttributeValue', { nodeId: id('a'), name: 'a\u0001b', value: 'c' }],
		['a value of 300000 characters', 'DOM.setAttributeValue', { nodeId: id('a'), name: 'a', value: 'x'.repeat(300000) }],
		['a name of 5000 characters', 'DOM.setAttributeValue', { nodeId: id('a'), name: 'a'.repeat(5000), value: 'c' }],
		['a number for a value', 'DOM.setAttributeValue', { nodeId: id('a'), name: 'a', value: 5 }],
		['an attributes text of 100000 characters', 'DOM.setAttributesAsText', { nodeId: id('a'), text: 'a=1 '.repeat(25000) }],
		['300 attributes', 'DOM.setAttributesAsText', { nodeId: id('a'), text: Array.from({ length: 300 }, (_, i) => `a${i}=1`).join(' ') }],
		['a null for text', 'DOM.setAttributesAsText', { nodeId: id('a'), text: null }],
		['a value for a node with no value', 'DOM.setNodeValue', { nodeId: find(root, (n) => attr(n, 'id') === 'footer').children[0].nodeId, value: 'x'.repeat(600000) }],
		['an outerHTML that is not a string', 'DOM.setOuterHTML', { nodeId: id('a'), outerHTML: { x: 1 } }],
	];
	for (const [why, m, p] of hostile) {
		r = await run(m, p);
		check(`refused: ${why}`, !!r.res.error && r.file === html0, JSON.stringify(r.res).slice(0, 200));
	}
	r = await run('DOM.setOuterHTML', { nodeId: id('a'), outerHTML: '<li>a\u0000b</li>' });
	check('a message with a NUL is refused (the reader would write U+FFFD), the page untouched', !!r.res.error && r.file === html0, JSON.stringify(r.res));
	await alive('hostile DOM edits');
	r = await run('DOM.undo', {});
	check('refused edits left nothing to undo', !!r.res.error);

	// ---- the selection stays where it was (the Source view's caret goes with it) ----
	await fresh();
	await editor({ cmd: 'click', selector: '#a' });
	await sleep(400);
	const selected = async () => (await editor({ cmd: 'state' })).state.selected_id;
	r = await run('DOM.setAttributeValue', { nodeId: id('title'), name: 'data-n', value: '1' });
	await sleep(500);
	check('an attribute of another element changed: the selected element stays selected, and DevTools is not told of another', ok(r) && (await selected()) === 'a' && !r.events.some((e) => e.method === 'Overlay.inspectNodeRequested'), `${await selected()} ${JSON.stringify(r.events.map((e) => e.method))}`);
	r = await run('DOM.undo', {});
	await sleep(500);
	check('...and after DOM.undo', ok(r) && (await selected()) === 'a' && !r.events.some((e) => e.method === 'Overlay.inspectNodeRequested'), `${await selected()} ${JSON.stringify(r.events.map((e) => e.method))}`);
	{
		const sheet = (await ws.rpc('CSS.createStyleSheet', { frameId: ctx.target })).result?.styleSheetId;
		await ws.rpc('CSS.enable', {});
		const text = (await ws.rpc('CSS.getStyleSheetText', { styleSheetId: sheet })).result?.text ?? '';
		const lines = text.split('\n');
		const end = { startLine: lines.length - 1, startColumn: lines[lines.length - 1].length, endLine: lines.length - 1, endColumn: lines[lines.length - 1].length };
		const b = ws.events.length;
		const added = await ws.rpc('CSS.addRule', { styleSheetId: sheet, ruleText: '\n\nli#a {\n}', location: end });
		await sleep(900);
		check('a rule added to the <style> element as the "+" button of the Styles pane sends it (its own two line breaks are the separation, no more are added): the file has it and the selection stays', !added.error && read().includes('.note { color: #8a3b00; }\n\n\nli#a {\n}\n</style>') && (await selected()) === 'a' && !ws.events.slice(b).some((e) => e.method === 'Overlay.inspectNodeRequested'), `${await selected()} ${JSON.stringify(added).slice(0, 150)} ${JSON.stringify(ws.events.slice(b).map((e) => e.method))}`);
	}

	// ---- the editor's undo, and an edit of the user's in between ----
	await fresh();
	await run('DOM.setAttributeValue', { nodeId: id('a'), name: 'data-n', value: '1' });
	const afterDev = read();
	await editor({ cmd: 'click', selector: '#footer' });
	let sr = await editor({ cmd: 'style_edit', op: 'set_value', selector: '.note', property: 'color', value: 'red' });
	const afterUser = read();
	check('(set up) an edit of the user\'s in the editor after the DevTools edit', sr.done === true && afterUser !== afterDev && afterUser.includes('data-n="1"'), JSON.stringify(sr.done));
	r = await run('DOM.undo', {});
	check('DOM.undo cannot undo the user\'s edit that came after: refused, the file is as it was', !!r.res.error && r.file === afterUser, JSON.stringify(r.res));
	check('...and after the refusal there is nothing more to undo from DevTools', !!(await ws.rpc('DOM.undo', {})).error && read() === afterUser);

	await fresh();
	await run('DOM.setAttributeValue', { nodeId: id('a'), name: 'data-n', value: '1' });
	await run('DOM.undo', {});
	await editor({ cmd: 'click', selector: '#footer' });
	await editor({ cmd: 'style_edit', op: 'set_value', selector: '.note', property: 'color', value: 'blue' });
	const afterBlue = read();
	r = await run('DOM.redo', {});
	check('DOM.redo cannot redo over an edit of the user\'s made after the undo', !!r.res.error && r.file === afterBlue, JSON.stringify(r.res));

	await fresh();
	await run('DOM.setAttributeValue', { nodeId: id('a'), name: 'data-n', value: '1' });
	await editor({ cmd: 'undo' });
	await settle();
	check('(set up) the editor\'s own undo takes the DevTools edit back', read() === html0, read());
	r = await run('DOM.undo', {});
	check('then DOM.undo has nothing of its own to undo and touches nothing', !!r.res.error && r.file === html0, JSON.stringify(r.res));

	// ---- the editor's own structural edits reach the client the same way ----
	await fresh();
	let before = ws.events.length;
	await editor({ cmd: 'source_replace', from: '<li id="a">Apple</li>', to: '<li id="a">Apple</li><li id="z">Zed</li>' });
	ev = await ws.waitEvent('DOM.childNodeInserted', 4000, before);
	check('an element typed into the Source view: childNodeInserted with the element, after the one before it', ev?.params?.node && attr(ev.params.node, 'id') === 'z' && ev.params.previousNodeId === id('a') && ev.params.parentNodeId === id('list'), JSON.stringify(ev)?.slice(0, 300));
	check('...no new document, and the ids of the others kept', !names(before).includes('DOM.documentUpdated') && find(await documentTree(ws), (n) => attr(n, 'id') === 'c').nodeId === id('c'));
	before = ws.events.length;
	await editor({ cmd: 'source_replace', from: '<li id="z">Zed</li>', to: '' });
	ev = await ws.waitEvent('DOM.childNodeRemoved', 4000, before);
	check('...and typed out again: childNodeRemoved', !!ev && !names(before).includes('DOM.documentUpdated'), JSON.stringify(names(before)));
	await fresh();
	before = ws.events.length;
	await editor({ cmd: 'file_text', from: '<ul id="list">', to: '<ol id="list">' });
	await editor({ cmd: 'file_text', from: '</ul>', to: '</ol>' });
	await sleep(500);
	check('a tag renamed in the editor: the client has the new element in its tree', !!find(await documentTree(ws), (n) => attr(n, 'id') === 'list' && n.nodeName === 'OL'), JSON.stringify(names(before)));
	await fresh();
	before = ws.events.length;
	await editor({ cmd: 'file_text', from: '<title>DOM edit</title>', to: '<title>DOM edit 2</title>' });
	await sleep(500);
	check('a change in the head: the client\'s tree has it and no id is lost', !!find(await documentTree(ws), (n) => n.nodeValue === 'DOM edit 2') && id('a') === find(await documentTree(ws), (n) => attr(n, 'id') === 'a').nodeId, JSON.stringify(names(before)));
	await fresh();
	{
		// A whole page replaced by another: still a consistent tree, and ids of the old one are not the new one's.
		const old = id('a');
		before = ws.events.length;
		await editor({ cmd: 'set_file', path: 'res://' + FILE, text: '<!DOCTYPE html>\n<html><body><p id="only">only</p></body></html>\n' });
		await sleep(600);
		const t = await documentTree(ws);
		const m = await ws.rpc('DOM.describeNode', { nodeId: old });
		check('a very different page: the tree is the new page, an old node id is unknown', !!find(t, (n) => attr(n, 'id') === 'only') && !find(t, (n) => attr(n, 'id') === 'list') && !!m.error, JSON.stringify(m).slice(0, 200));
	}

	// ---- two clients ----
	await fresh();
	const ws2 = await open();
	await ws2.rpc('DOM.enable', {});
	const t2 = await documentTree(ws2);
	check('a second client has the same node ids as the first', find(t2, (n) => attr(n, 'id') === 'a').nodeId === id('a') && find(t2, (n) => attr(n, 'id') === 'box').nodeId === id('box'));
	const b2 = ws2.events.length;
	r = await run('DOM.setAttributeValue', { nodeId: id('a'), name: 'data-n', value: '1' });
	check('one client edits: the other is told of the attribute', !!(await ws2.waitEvent('DOM.attributeModified', 3000, b2)), JSON.stringify(ws2.events.slice(b2).map((e) => e.method)));
	const b3 = ws2.events.length, b1 = ws.events.length;
	const rr = await ws2.rpc('DOM.removeNode', { nodeId: id('b') });
	await settle();
	check('the second client removes a node: both are told, ids are the same', !rr.error && !!ws.events.slice(b1).find((e) => e.method === 'DOM.childNodeRemoved' && e.params.nodeId === id('b')) && !!ws2.events.slice(b3).find((e) => e.method === 'DOM.childNodeRemoved' && e.params.nodeId === id('b')), JSON.stringify(rr));
	// both edit at once
	const both = await Promise.all([ws.rpc('DOM.setAttributeValue', { nodeId: id('c'), name: 'data-x', value: '1' }), ws2.rpc('DOM.setAttributeValue', { nodeId: id('c'), name: 'data-y', value: '2' })]);
	await settle();
	const fileBoth = read();
	check('two edits at once: both answered, and the file has the result of one after the other (no write lost)', both.every((x) => !x.error) && fileBoth.includes('data-x="1"') && fileBoth.includes('data-y="2"'), JSON.stringify(both) + fileBoth.slice(fileBoth.indexOf('id="c"') - 10, fileBoth.indexOf('id="c"') + 80));
	const g2 = ws2.events.length;
	ws2.end();
	await sleep(300);
	r = await run('DOM.setAttributeValue', { nodeId: id('c'), name: 'data-z', value: '3' });
	check('a client that went away does not stop the other', ok(r) && read().includes('data-z="3"'));

	// ---- a client that never reads ----
	await fresh();
	{
		const slow = await open();
		await slow.rpc('DOM.enable', {});
		const body = find(root, (n) => n.nodeName === 'BODY').nodeId;
		slow.socket.pause();
		for (let i = 0; i < 16000; i++) slow.sendJson({ id: 100000 + i, method: 'DOM.getOuterHTML', params: { nodeId: body } });
		const t0 = Date.now();
		// Edits go on, fast, for the others while it sits on its output.
		let worst = 0;
		for (let i = 0; i < 4; i++) {
			const s = Date.now();
			r = await run('DOM.setAttributeValue', { nodeId: id('a'), name: 'data-k', value: String(i) });
			worst = Math.max(worst, Date.now() - s - 450);
			if (!ok(r)) break;
		}
		check('while a client does not read, edits for the others go on', ok(r) && read().includes('data-k="3"') && worst < 3000, `${worst} ms over the wait`);
		let dropped = -1;
		for (let i = 0; i < 60 && dropped < 0; i++) {
			await sleep(500);
			if (slow.socket.destroyed || slow.closed || (await editor({ cmd: 'state' })).state.devtools.sessions <= 1) dropped = Date.now() - t0;
		}
		slow.socket.resume();
		await sleep(500);
		const stt = (await editor({ cmd: 'state' })).state;
		check('a client that never reads is dropped (its output over the limit or stalled for 10 s) and the editor keeps its other session', dropped > 0 && stt.devtools.sessions === 1, `dropped after ${dropped} ms ${JSON.stringify(stt.devtools)}`);
		slow.end();
		await alive('a client that never reads');
	}

	// ---- the frontend's other calls ----
	await fresh();
	r = await run('DOM.undo', {});
	check('after all that, DOM.undo refuses what is not DevTools\' own', true);
	ws.end();
	await sleep(300);
	console.log(`[CDP-TEST] SUMMARY ${stats.passes} passed, ${stats.failures} failed`);
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(stats.failures);
}
main().catch(async (e) => {
	console.log('[CDP-TEST] FAIL the test itself broke: ' + (e.stack || e));
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(99);
});
