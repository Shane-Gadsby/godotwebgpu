// The accessibility tree and the files of a page in the UI main screen's DevTools listener (modules/html_ui/editor/cdp, board task 434), by the
// raw client of cdp_client.mjs against a windowed editor with a11y.html open: the Accessibility domain (the tree the view builds for a screen
// reader: roles, names, states and relations, ignored nodes and why, the five ways to ask, a client told when the document is loaded again),
// Page.getResourceTree and getResourceContent (the style sheets, pictures and fonts the page names, their sizes, a file that is missing, and
// that nothing outside the list can be read) and CSS.getPlatformFontsForNode (the font each text is drawn with, and which is the page's own).
//   node a11y_test.mjs <CDP_TEST_DIR>
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, open, find, attr, documentTree, alive } from './cdp_client.mjs';

const PROJECT = process.env.CDP_TEST_PROJECT;
const prop = (n, name) => (n.properties || []).find((p) => p.name === name)?.value;
const byName = (nodes, role, name) => nodes.find((n) => n.role?.value === role && n.name?.value === name);

async function main() {
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	ctx.port = ready.port;
	ctx.target = JSON.parse((await get('/json/list')).body)[0].id;

	const ws = await open();
	await ws.rpc('DOM.enable', {});
	let r = await ws.rpc('Accessibility.enable', {});
	check('Accessibility.enable is accepted', !r.error, JSON.stringify(r));
	const root = await documentTree(ws);
	const dom = (id) => find(root, (n) => attr(n, 'id') === id);
	const ids = {};
	for (const i of ['title', 'buy', 'off', 'qty', 'logo', 'missing', 'agree', 'note', 'plain', 'hidden', 'list', 'gone', 'badge']) ids[i] = dom(i)?.nodeId;
	check('the fixture has its elements', Object.values(ids).every((v) => v > 0), JSON.stringify(ids));

	// ---- The whole tree ----
	r = await ws.rpc('Accessibility.getFullAXTree', {});
	const nodes = r.result?.nodes || [];
	check('getFullAXTree answers a list of nodes', Array.isArray(nodes) && nodes.length > 8, JSON.stringify(r).slice(0, 200));
	const rootAx = nodes[0];
	check('the first node is the document: RootWebArea named by the page title, not ignored, no parent', rootAx?.role?.value === 'RootWebArea' && rootAx.name?.value === 'Accessibility' && rootAx.ignored === false && rootAx.parentId === undefined, JSON.stringify(rootAx).slice(0, 300));
	const byId = new Map(nodes.map((n) => [n.nodeId, n]));
	check('every node has a unique id, a role of type "role" and a name', byId.size === nodes.length && nodes.every((n) => n.role?.type === 'role' && n.name?.type === 'computedString'), `${byId.size} ${nodes.length}`);
	check('every childId names a node of the tree, and its parentId points back', nodes.every((n) => (n.childIds || []).every((c) => byId.get(c)?.parentId === n.nodeId)), 'parent/child links');
	const heading = byName(nodes, 'heading', 'Shop');
	check('<h1> is a heading named Shop, level 1, linked to its DOM node', !!heading && prop(heading, 'level')?.value === 1 && heading.backendDOMNodeId === ids.title, JSON.stringify(heading));
	const buy = byName(nodes, 'button', 'Buy now');
	check('a button with aria-label is named by it, focusable, its name source is the attribute', !!buy && prop(buy, 'focusable')?.value === true && buy.backendDOMNodeId === ids.buy && buy.name.sources?.[0]?.attribute === 'aria-label' && buy.name.sources[0].type === 'attribute', JSON.stringify(buy));
	const off = byName(nodes, 'button', 'Unavailable');
	check('a disabled button says so, and its name comes from its content', !!off && prop(off, 'disabled')?.value === true && off.name.sources?.[0]?.type === 'contents', JSON.stringify(off));
	const qty = nodes.find((n) => n.backendDOMNodeId === ids.qty);
	check('a number field is a spinbutton named by its <label>, with min, max and the value', !!qty && qty.role.value === 'spinbutton' && qty.name.value === 'Quantity' && prop(qty, 'valuemin')?.value === 1 && prop(qty, 'valuemax')?.value === 9 && qty.value?.value === 2, JSON.stringify(qty));
	check('...its name source is the native label, with the <label> as the related node', qty?.name.sources?.[0]?.nativeSource === 'label' && qty.name.sources[0].nativeSourceValue?.relatedNodes?.[0]?.backendDOMNodeId > 0 && qty.name.sources[0].nativeSourceValue.relatedNodes[0].text === 'Quantity', JSON.stringify(qty?.name));
	const logo = byName(nodes, 'img', 'Logo');
	check('an <img alt> is an img named by the alt text (its source says alt)', !!logo && logo.backendDOMNodeId === ids.logo && logo.name.sources?.[0]?.attribute === 'alt', JSON.stringify(logo));
	const agree = nodes.find((n) => n.backendDOMNodeId === ids.agree);
	check('a checked checkbox is checked "true" (a tristate)', !!agree && agree.role.value === 'checkbox' && prop(agree, 'checked')?.type === 'tristate' && prop(agree, 'checked').value === 'true', JSON.stringify(agree));
	const desc = agree && prop(agree, 'describedby');
	check('...with a describedby relation to the paragraph it names', !!desc && desc.relatedNodes?.[0]?.backendDOMNodeId === ids.note && /Terms apply/.test(desc.relatedNodes[0].text || ''), JSON.stringify(desc));
	check('static text nodes carry the text and the role StaticText', nodes.some((n) => n.role.value === 'StaticText' && n.name.value === 'Terms apply'), JSON.stringify(nodes.filter((n) => n.role.value === 'StaticText').map((n) => n.name.value)));
	check('a list and its items are in the tree', nodes.some((n) => n.role.value === 'list') && nodes.filter((n) => n.role.value === 'listitem').length === 2, JSON.stringify(nodes.map((n) => n.role.value)));
	check('aria-hidden and display:none content is not in the tree', !nodes.some((n) => n.name?.value === 'secret' || n.name?.value === 'not shown'), 'secret/not shown');
	check('the tree has no node without an id or with a bad backend id', nodes.every((n) => typeof n.nodeId === 'string' && (n.backendDOMNodeId === undefined || n.backendDOMNodeId > 0)), 'ids');

	// ---- The other ways to ask ----
	r = await ws.rpc('Accessibility.getRootAXNode', {});
	check('getRootAXNode is the document node', r.result?.node?.nodeId === rootAx.nodeId && r.result.node.role.value === 'RootWebArea', JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('Accessibility.getChildAXNodes', { id: rootAx.nodeId });
	check('getChildAXNodes lists the children of a node, in order', JSON.stringify((r.result?.nodes || []).map((n) => n.nodeId)) === JSON.stringify(rootAx.childIds) && rootAx.childIds.length > 5, JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('Accessibility.getChildAXNodes', { id: 'nope' });
	check('getChildAXNodes of an unknown id is an error', !!r.error, JSON.stringify(r));
	r = await ws.rpc('Accessibility.getChildAXNodes', {});
	check('getChildAXNodes without an id is a parameter error', r.error?.code === -32602, JSON.stringify(r));
	r = await ws.rpc('Accessibility.getFullAXTree', { depth: 1 });
	check('getFullAXTree depth 1 is the root and its children only', r.result?.nodes?.length === 1 + rootAx.childIds.length, `${r.result?.nodes?.length} vs ${1 + rootAx.childIds.length}`);
	r = await ws.rpc('Accessibility.getAXNodeAndAncestors', { backendNodeId: ids.buy });
	check('getAXNodeAndAncestors is the node, then each ancestor up to the root', r.result?.nodes?.[0]?.backendDOMNodeId === ids.buy && r.result.nodes.at(-1).role.value === 'RootWebArea', JSON.stringify(r).slice(0, 300));
	r = await ws.rpc('Accessibility.getPartialAXTree', { nodeId: ids.buy, fetchRelatives: true });
	check('getPartialAXTree of a button: the node first, with its ancestors and its siblings', r.result?.nodes?.[0]?.backendDOMNodeId === ids.buy && r.result.nodes.some((n) => n.role.value === 'RootWebArea') && r.result.nodes.some((n) => n.name.value === 'Unavailable'), JSON.stringify(r).slice(0, 300));
	r = await ws.rpc('Accessibility.getPartialAXTree', { nodeId: ids.buy, fetchRelatives: false });
	check('...fetchRelatives false is the node alone', r.result?.nodes?.length === 1, JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('Accessibility.getPartialAXTree', { nodeId: ids.list, fetchRelatives: true });
	check('getPartialAXTree of a list has its items as children', (r.result?.nodes || []).filter((n) => n.role.value === 'listitem').length === 2, JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('Accessibility.queryAXTree', { accessibleName: 'Buy now' });
	check('queryAXTree by name finds the button', r.result?.nodes?.length === 1 && r.result.nodes[0].role.value === 'button', JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('Accessibility.queryAXTree', { role: 'button' });
	check('queryAXTree by role finds both buttons', r.result?.nodes?.length === 2, JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('Accessibility.queryAXTree', { nodeId: ids.list, role: 'listitem' });
	check('queryAXTree under a node only looks in it', r.result?.nodes?.length === 2, JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('Accessibility.queryAXTree', { role: 'button', accessibleName: 'Nothing' });
	check('queryAXTree with no match is an empty list', Array.isArray(r.result?.nodes) && r.result.nodes.length === 0, JSON.stringify(r));

	// ---- Elements the tree leaves out ----
	for (const [id, reason] of [['gone', 'notRendered'], ['hidden', 'ariaHiddenElement'], ['plain', 'uninteresting']]) {
		r = await ws.rpc('Accessibility.getPartialAXTree', { nodeId: ids[id], fetchRelatives: true });
		const n = r.result?.nodes?.[0];
		check(`#${id} is not in the tree: an ignored node, reason ${reason}, with the DOM node and a parent`, !!n && n.ignored === true && n.ignoredReasons?.[0]?.name === reason && n.backendDOMNodeId === ids[id] && !!n.parentId, JSON.stringify(r).slice(0, 300));
	}

	// ---- Hostile input ----
	for (const [method, bad] of [
		['getPartialAXTree', { nodeId: 999999 }], ['getPartialAXTree', { nodeId: -1 }], ['getPartialAXTree', { nodeId: 'x' }], ['getPartialAXTree', { objectId: 'node:abc' }],
		['getAXNodeAndAncestors', { backendNodeId: 0 }], ['getAXNodeAndAncestors', { nodeId: 1e300 }], ['queryAXTree', { nodeId: 999999 }],
		['getChildAXNodes', { id: '1:' }], ['getChildAXNodes', { id: ':before' }], ['getChildAXNodes', { id: '99999999999999999999' }], ['getChildAXNodes', { id: 5 }],
		['getFullAXTree', { depth: 'x' }], ['getFullAXTree', { depth: -5 }], ['getFullAXTree', { depth: 1e300 }], ['queryAXTree', { role: 5, accessibleName: {} }],
	]) {
		r = await ws.rpc(`Accessibility.${method}`, bad);
		check(`Accessibility.${method} ${JSON.stringify(bad)} answers, never crashes`, !!r.result || !!r.error, JSON.stringify(r).slice(0, 200));
	}
	await alive('hostile input to the accessibility domain');

	// ---- A change of the page ----
	const before = ws.events.length;
	await editor({ cmd: 'file_text', from: 'aria-label="Buy now"', to: 'aria-label="Purchase"' });
	const loaded = await ws.waitEvent('Accessibility.loadComplete', 4000, before);
	check('an edit of the source tells the client with Accessibility.loadComplete and the new root', !!loaded && loaded.params.root.role.value === 'RootWebArea', JSON.stringify(loaded).slice(0, 200));
	r = await ws.rpc('Accessibility.getFullAXTree', {});
	check('...and the tree has the new name', !!byName(r.result.nodes, 'button', 'Purchase') && !byName(r.result.nodes, 'button', 'Buy now'), 'rename');
	r = await ws.rpc('Accessibility.disable', {});
	const quiet = ws.events.length;
	await editor({ cmd: 'file_text', from: 'aria-label="Purchase"', to: 'aria-label="Buy now"' });
	await sleep(1200);
	check('after Accessibility.disable no loadComplete is sent', !ws.events.slice(quiet).some((e) => e.method === 'Accessibility.loadComplete'), '');

	// ---- The files of the page ----
	r = await ws.rpc('Page.getResourceTree', {});
	const tree = r.result?.frameTree;
	const res = tree?.resources || [];
	const find1 = (suffix) => res.filter((x) => x.url.endsWith(suffix));
	check('getResourceTree has the frame and a list of resources', !!tree?.frame?.url?.endsWith('a11y.html') && res.length >= 3, JSON.stringify(r).slice(0, 300));
	const css = find1('/a11y.css')[0];
	check('the linked style sheet is a Stylesheet of text/css with its size', css?.type === 'Stylesheet' && css.mimeType === 'text/css' && css.contentSize === fs.statSync(path.join(PROJECT, 'a11y.css')).size, JSON.stringify(css));
	const png = find1('/img/dot.png');
	check('a picture used by an <img>, a style attribute and two sheets is listed once, as an Image with its size', png.length === 1 && png[0].type === 'Image' && png[0].mimeType === 'image/png' && png[0].contentSize === 75, JSON.stringify(png));
	const font = find1('/fonts/Inter_Regular.woff2')[0];
	check('the @font-face file is a Font with its size', font?.type === 'Font' && font.contentSize === fs.statSync(path.join(PROJECT, 'fonts/Inter_Regular.woff2')).size, JSON.stringify(font));
	const gone = find1('/img/gone.png')[0];
	check('a file the page names that is not there is listed as failed', gone?.failed === true && gone.type === 'Image', JSON.stringify(gone));
	check('no resource is listed twice, and no data: or inline sheet is a resource', new Set(res.map((x) => x.url)).size === res.length && !res.some((x) => x.url.startsWith('data:')), JSON.stringify(res.map((x) => x.url)));
	r = await ws.rpc('Page.getResourceContent', { frameId: tree.frame.id, url: css.url });
	check('getResourceContent of the sheet is its text', r.result?.base64Encoded === false && r.result.content === fs.readFileSync(path.join(PROJECT, 'a11y.css'), 'utf8'), JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('Page.getResourceContent', { frameId: tree.frame.id, url: png[0].url });
	check('...of the picture is its bytes, base64', r.result?.base64Encoded === true && Buffer.from(r.result.content, 'base64').equals(fs.readFileSync(path.join(PROJECT, 'img/dot.png'))), JSON.stringify(r).slice(0, 200));
	r = await ws.rpc('Page.getResourceContent', { frameId: tree.frame.id, url: font.url });
	check('...of the font is its bytes', r.result?.base64Encoded === true && Buffer.from(r.result.content, 'base64').equals(fs.readFileSync(path.join(PROJECT, 'fonts/Inter_Regular.woff2'))), JSON.stringify(r).slice(0, 100));
	r = await ws.rpc('Page.getResourceContent', { frameId: tree.frame.id, url: tree.frame.url });
	check('...of the document is the page\'s text', r.result?.content === fs.readFileSync(path.join(PROJECT, 'a11y.html'), 'utf8'), JSON.stringify(r).slice(0, 100));
	for (const url of ['file:///etc/passwd', 'file://' + PROJECT + '/project.godot', gone.url, 'http://example.com/x.css', '', 'file://' + PROJECT + '/img/../project.godot']) {
		r = await ws.rpc('Page.getResourceContent', { frameId: tree.frame.id, url });
		check(`getResourceContent of ${url || '(empty)'} is an error (only listed files can be read)`, !!r.error, JSON.stringify(r).slice(0, 150));
	}
	r = await ws.rpc('Page.getResourceContent', {});
	check('getResourceContent without a url is a parameter error', r.error?.code === -32602, JSON.stringify(r));

	// ---- Fonts ----
	r = await ws.rpc('CSS.getPlatformFontsForNode', { nodeId: ids.title });
	const f = r.result?.fonts || [];
	check('the heading in the page\'s own font: one font, custom, one glyph per letter', f.length >= 1 && f[0].isCustomFont === true && f[0].glyphCount === 4 && /Inter/i.test(f[0].familyName), JSON.stringify(r));
	r = await ws.rpc('CSS.getPlatformFontsForNode', { nodeId: ids.buy });
	check('a button\'s text is drawn with a font that is not the page\'s own', (r.result?.fonts || []).length >= 1 && r.result.fonts.every((x) => x.isCustomFont === false) && r.result.fonts[0].glyphCount === 3, JSON.stringify(r));
	r = await ws.rpc('CSS.getPlatformFontsForNode', { nodeId: ids.plain });
	check('an element with no text of its own has no fonts', Array.isArray(r.result?.fonts) && r.result.fonts.length === 0, JSON.stringify(r));
	r = await ws.rpc('CSS.getPlatformFontsForNode', { nodeId: 999999 });
	check('CSS.getPlatformFontsForNode of an unknown node is an error', !!r.error, JSON.stringify(r));

	await alive('the end of the accessibility test');
	ws.end();
}

main().then(() => { console.log(`[CDP-TEST] SUMMARY ${stats.passes} passed, ${stats.failures} failed`); process.exit(stats.failures ? 1 : 0); }).catch((e) => { console.log('[CDP-TEST] FAIL crashed ' + e.stack); process.exit(1); });
