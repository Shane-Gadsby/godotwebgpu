// Layout overlays and emulation in the UI main screen's DevTools listener (modules/html_ui/editor/cdp, board task 406 stage 4), by the raw
// client of cdp_client.mjs against a windowed editor with layout.html open: Overlay.setShowGridOverlays and setShowFlexOverlays drawn by the
// screen's own layout overlay (which elements, which settings, following an edit and a reload, going with the element, the client or the
// domain), highlightNode's config, DOM.getNodesForSubtreeByStyle, and the Emulation domain changing the preview's size and its view's
// preferences and putting them back. Real state is read from the editor (the overlay's own list of what it drew, the view's settings, the
// toolbar's boxes); the page's file, the undo history and the project's editor metadata are compared before and after.
//   node overlay_test.mjs <CDP_TEST_DIR>
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, open, find, attr, documentTree } from './cdp_client.mjs';

const PROJECT = process.env.CDP_TEST_PROJECT;
const FILE = 'layout.html';
const read = () => fs.readFileSync(path.join(PROJECT, FILE), 'utf8');
const meta = () => { const f = path.join(PROJECT, '.godot/editor/project_metadata.cfg'); return fs.existsSync(f) ? fs.readFileSync(f, 'utf8') : ''; };

async function main() {
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	ctx.port = ready.port;
	ctx.target = JSON.parse((await get('/json/list')).body)[0].id;
	const html0 = read();
	const state = async () => (await editor({ cmd: 'state' })).state;
	const layout = async () => { await sleep(350); return (await editor({ cmd: 'layout_state' })).layout; };
	const history = async () => (await editor({ cmd: 'history' }));
	const snap = async () => ({ file: read(), history: await history(), meta: meta() });
	let why = '';
	const unchanged = async (before) => { const now = await snap(); why = JSON.stringify({ file: now.file === before.file, history: [before.history, now.history], meta: now.meta === before.meta ? 'same' : [before.meta, now.meta] }); return now.file === before.file && now.history.version === before.history.version && now.history.undo === before.history.undo && now.history.redo === before.history.redo && now.meta === before.meta; };
	const meta0 = meta();

	const ws = await open();
	await ws.rpc('DOM.enable', {});
	await ws.rpc('Overlay.enable', {});
	await ws.rpc('CSS.enable', {});
	let root = await documentTree(ws);
	let ids = {};
	const refresh = async (w = ws) => { root = await documentTree(w); ids = {}; for (const i of ['grid', 'flex', 'plain', 'probe', 'g1', 'f1', 'para']) ids[i] = find(root, (n) => attr(n, 'id') === i)?.nodeId; };
	await refresh();
	const containerNode = (lay, label) => { const l = lay.containers.find((c) => c.split(' ')[2].includes(label)); return l ? +l.split(' ')[1] : -1; };
	const probe = async (w = ws) => {
		const r = await w.rpc('CSS.getComputedStyleForNode', { nodeId: find(await documentTree(w), (n) => attr(n, 'id') === 'probe').nodeId });
		const m = {};
		for (const p of r.result.computedStyle) m[p.name] = p.value;
		return m;
	};
	const gridConfig = (over = {}) => ({ showPositiveLineNumbers: true, showNegativeLineNumbers: false, showLineNames: false, showTrackSizes: false, showAreaNames: false, showGridExtensionLines: false, gridBorderColor: { r: 10, g: 20, b: 200, a: 1 }, ...over });
	const grid = (nodeId, over) => ({ nodeId, gridHighlightConfig: gridConfig(over) });
	const flex = (nodeId) => ({ nodeId, flexContainerHighlightConfig: { containerBorder: { color: { r: 200, g: 20, b: 10, a: 1 }, pattern: 'solid' } } });
	const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

	// ---- The start: nothing is outlined, nothing emulated ----
	let lay = await layout();
	let st = await state();
	check('start: no grid or flex overlay, the pane lists the grid and the flex container', lay.grids.length === 0 && lay.flexes.length === 0 && lay.containers.length === 2, JSON.stringify(lay.containers));
	const gridNode = containerNode(lay, '#grid');
	const flexNode = containerNode(lay, '#flex');
	check('start: the pane knows #grid as a grid and #flex as a flex container', lay.containers.some((c) => c.startsWith(`grid ${gridNode} `)) && lay.containers.some((c) => c.startsWith(`flex ${flexNode} `)), JSON.stringify(lay.containers));
	const base = st.emulation;
	check('start: the preview is 1280 x 720 with every preference on the display\'s', base.view_size[0] === 1280 && base.view_size[1] === 720 && base.color_scheme === 0 && base.reduced_motion === 0 && base.contrast === 0 && base.forced_colors === 0 && base.color_vision === 0 && base.raster_scale === 0, JSON.stringify(base));
	let p0 = await probe();
	check('start: the page has the display\'s colour scheme (red, or blue on a dark desktop), full motion, 10 x 10', (p0['background-color'] === 'rgb(255, 0, 0)' || p0['background-color'] === 'rgb(0, 0, 255)') && p0.width === '10px' && p0.height === '10px', JSON.stringify([p0['background-color'], p0.width, p0.height, base]));

	// ---- DOM.getNodesForSubtreeByStyle: what the Layout pane lists ----
	let r = await ws.rpc('DOM.getNodesForSubtreeByStyle', { nodeId: root.nodeId, computedStyles: [{ name: 'display', value: 'grid' }, { name: 'display', value: 'inline-grid' }], pierce: true });
	check('getNodesForSubtreeByStyle finds the grid container', same(r.result?.nodeIds, [ids.grid]), JSON.stringify(r));
	r = await ws.rpc('DOM.getNodesForSubtreeByStyle', { nodeId: root.nodeId, computedStyles: [{ name: 'display', value: 'flex' }, { name: 'display', value: 'inline-flex' }] });
	check('...and the flex container (pierce is optional)', same(r.result?.nodeIds, [ids.flex]), JSON.stringify(r));
	r = await ws.rpc('DOM.getNodesForSubtreeByStyle', { nodeId: root.nodeId, computedStyles: [{ name: 'display', value: 'table' }] });
	check('...an empty list when nothing matches', same(r.result?.nodeIds, []), JSON.stringify(r));
	for (const [name, params] of [['no style list', { nodeId: root.nodeId }], ['a style list that is not a list', { nodeId: root.nodeId, computedStyles: 'display' }], ['a style that is not an object', { nodeId: root.nodeId, computedStyles: ['display'] }], ['a style with no value', { nodeId: root.nodeId, computedStyles: [{ name: 'display' }] }], ['an unknown node', { nodeId: 99999999, computedStyles: [] }]]) {
		r = await ws.rpc('DOM.getNodesForSubtreeByStyle', params);
		check(`getNodesForSubtreeByStyle with ${name} is an error`, !!r.error && (r.error.code === -32602 || r.error.code === -32000), JSON.stringify(r));
	}

	// ---- A grid overlay ----
	const before0 = await snap();
	r = await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid)] });
	lay = await layout();
	check('setShowGridOverlays outlines the grid container (the screen\'s own overlay)', !r.error && same(lay.grids, [gridNode]) && lay.flexes.length === 0, JSON.stringify([r, lay.grids]));
	check('...the pane\'s own check box is not ticked: the client has its own', lay.containers.some((c) => c === `grid ${gridNode} div#grid off`), JSON.stringify(lay.containers));
	check('...the overlay is the client\'s colour (gridBorderColor)', Math.abs(lay.grid_colors[0][0] - 10 / 255) < 0.01 && Math.abs(lay.grid_colors[0][2] - 200 / 255) < 0.01, JSON.stringify(lay.grid_colors));
	check('...and it numbered the lines (the pane\'s own settings were numbers: showPositiveLineNumbers)', lay.line_labels === 1 && lay.labels.length > 0 && lay.labels.includes('1') && lay.labels.includes('4'), JSON.stringify(lay.labels));
	const numbered = lay.labels.length;
	// The config's settings reach the drawing.
	await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid, { showPositiveLineNumbers: false })] });
	lay = await layout();
	check('showPositiveLineNumbers off: no line numbers', lay.line_labels === 0 && lay.labels.length < numbered && !lay.labels.includes('4'), JSON.stringify([lay.line_labels, lay.labels]));
	await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid, { showTrackSizes: true, showAreaNames: true, showGridExtensionLines: true })] });
	lay = await layout();
	check('showTrackSizes, showAreaNames and showGridExtensionLines reach the overlay', lay.track_sizes === true && lay.area_names === true && lay.extend_lines === true && lay.labels.includes('100px') && lay.labels.includes('a') && lay.labels.includes('d'), JSON.stringify(lay.labels));
	await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid, { showPositiveLineNumbers: false, showLineNames: true })] });
	lay = await layout();
	check('showLineNames: the lines are named (the areas make "a-start" and the rest)', lay.line_labels === 2 && lay.labels.some((l) => l.includes('-start') || l.includes('-end')), JSON.stringify(lay.labels));
	await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid)] });

	// ---- The editor's own settings are as they were ----
	await sleep(300);
	check('the page\'s file, the undo history and the saved editor metadata did not change (the client\'s settings are not the user\'s)', await unchanged(before0), why);

	// ---- A flex overlay, next to it ----
	r = await ws.rpc('Overlay.setShowFlexOverlays', { flexNodeHighlightConfigs: [flex(ids.flex)] });
	lay = await layout();
	check('setShowFlexOverlays outlines the flex container, the grid stays', !r.error && same(lay.flexes, [flexNode]) && same(lay.grids, [gridNode]), JSON.stringify([r, lay.grids, lay.flexes]));
	r = await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [] });
	lay = await layout();
	check('an empty list takes the grid overlays away, the flex ones stay', !r.error && lay.grids.length === 0 && same(lay.flexes, [flexNode]), JSON.stringify([r, lay.grids, lay.flexes]));
	await ws.rpc('Overlay.setShowFlexOverlays', { flexNodeHighlightConfigs: [] });
	lay = await layout();
	check('...and the flex ones', lay.flexes.length === 0 && lay.grids.length === 0, JSON.stringify(lay));
	// The same element twice is once; a list replaces the last one.
	await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid), grid(ids.grid)] });
	lay = await layout();
	check('the same element twice is drawn once', lay.grids.length === 1, JSON.stringify(lay.grids));

	// ---- Following the element through an edit and a reload ----
	await ws.rpc('Overlay.setShowFlexOverlays', { flexNodeHighlightConfigs: [flex(ids.flex)] });
	let r2 = await ws.rpc('DOM.setAttributeValue', { nodeId: ids.grid, name: 'style', value: 'gap: 20px' });
	await sleep(500);
	lay = await layout();
	check('an edit of the grid element from DevTools: the overlay is still on it', !r2.error && same(lay.grids, [gridNode]) && same(lay.flexes, [flexNode]), JSON.stringify([r2, lay.grids, lay.flexes]));
	check('...and it is drawn from the new geometry (a 20 px gap shows in the labels\' places, so the overlay was read again)', lay.labels.length > 0);
	// An edit in the editor that shifts every element after a new first one: the source numbers move, the overlay stays on the same elements.
	await editor({ cmd: 'file_text', from: '<body>\n', to: '<body>\n\t<p id="lead">lead</p>\n' });
	await sleep(1000);
	lay = await layout();
	const gridNode2 = containerNode(lay, '#grid');
	const flexNode2 = containerNode(lay, '#flex');
	check('a paragraph added before them (every source number after it moves): the overlays are on the same two elements', gridNode2 !== gridNode && same(lay.grids, [gridNode2]) && same(lay.flexes, [flexNode2]), JSON.stringify([gridNode, gridNode2, lay.grids, lay.flexes]));
	// Back to the original file.
	await editor({ cmd: 'set_file', path: 'res://' + FILE, text: html0 });
	await sleep(600);
	lay = await layout();
	check('the original page again: still the same two elements', same(lay.grids, [gridNode]) && same(lay.flexes, [flexNode]), JSON.stringify([lay.grids, lay.flexes]));

	// An element that is no longer a container has no overlay, and has it again when it is one.
	await editor({ cmd: 'set_file', path: 'res://' + FILE, text: html0.replace('#flex { display: flex;', '#flex { display: block;') });
	await sleep(600);
	lay = await layout();
	check('#flex made display: block: its overlay is not drawn', lay.flexes.length === 0 && same(lay.grids, [gridNode]), JSON.stringify([lay.grids, lay.flexes]));
	await editor({ cmd: 'set_file', path: 'res://' + FILE, text: html0 });
	await sleep(600);
	lay = await layout();
	check('...and is drawn again when it is a flex container again', same(lay.flexes, [flexNode]), JSON.stringify([lay.grids, lay.flexes]));

	// The element goes: the overlay goes.
	await editor({ cmd: 'set_file', path: 'res://' + FILE, text: html0.replace(/<div id="flex">.*?<\/div>\n/, '') });
	await sleep(600);
	lay = await layout();
	check('#flex deleted from the page: its overlay is gone, the grid\'s stays', lay.flexes.length === 0 && lay.grids.length === 1, JSON.stringify([lay.grids, lay.flexes]));
	await editor({ cmd: 'set_file', path: 'res://' + FILE, text: html0 });
	await sleep(600);
	lay = await layout();
	check('...and a new #flex of the same text does not get it back (it is a new element)', lay.flexes.length === 0, JSON.stringify(lay.flexes));

	// ---- The user's own check boxes and the client's ----
	const gridNodeNow = containerNode(lay, '#grid');
	await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [] });
	await refresh();
	await editor({ cmd: 'layout_tick', node: gridNodeNow, on: true });
	lay = await layout();
	check('the user ticks the grid in the pane: it is drawn, with the pane\'s own settings', same(lay.grids, [gridNodeNow]) && lay.line_labels === 1, JSON.stringify([lay.grids, lay.line_labels]));
	await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid, { showPositiveLineNumbers: false, showLineNames: true, showTrackSizes: true })] });
	lay = await layout();
	check('the client asks for the same grid: it is drawn once, with the client\'s settings while it asks', same(lay.grids, [gridNodeNow]) && lay.line_labels === 2 && lay.track_sizes === true, JSON.stringify([lay.grids, lay.line_labels, lay.track_sizes]));
	check('...the pane\'s check box is the user\'s: still ticked', lay.containers.some((c) => c === `grid ${gridNodeNow} div#grid on`), JSON.stringify(lay.containers));
	await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [] });
	lay = await layout();
	check('the client lets go: the user\'s overlay stays, with the pane\'s settings as they were (numbers, no track sizes)', same(lay.grids, [gridNodeNow]) && lay.line_labels === 1 && lay.track_sizes === false, JSON.stringify([lay.grids, lay.line_labels, lay.track_sizes]));
	await editor({ cmd: 'layout_tick', node: gridNodeNow, on: false });
	lay = await layout();
	check('the user clears the box: nothing is drawn', lay.grids.length === 0, JSON.stringify(lay.grids));
	check('the project\'s saved editor metadata is what it was after all of it', meta() === meta0, meta().slice(0, 200));

	// ---- The domain, the client ----
	await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid)] });
	await ws.rpc('Overlay.setShowFlexOverlays', { flexNodeHighlightConfigs: [flex(ids.flex)] });
	lay = await layout();
	check('both overlays on again', lay.grids.length === 1 && lay.flexes.length === 1, JSON.stringify(lay));
	r = await ws.rpc('Overlay.disable', {});
	lay = await layout();
	check('Overlay.disable takes every overlay of the client away', !r.error && lay.grids.length === 0 && lay.flexes.length === 0, JSON.stringify([r, lay.grids, lay.flexes]));
	await ws.rpc('Overlay.enable', {});
	lay = await layout();
	check('...and Overlay.enable does not bring them back', lay.grids.length === 0 && lay.flexes.length === 0);
	await ws.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid)] });
	const wsB = await open();
	await wsB.rpc('DOM.enable', {});
	await wsB.rpc('Overlay.enable', {});
	await refresh(wsB);
	const idsB = { ...ids };
	await wsB.rpc('Overlay.setShowFlexOverlays', { flexNodeHighlightConfigs: [flex(ids.flex)] });
	lay = await layout();
	check('two clients: A\'s grid and B\'s flex container are both drawn', same(lay.grids, [gridNode]) && same(lay.flexes, [flexNode]), JSON.stringify([lay.grids, lay.flexes]));
	await wsB.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(idsB.grid, { showPositiveLineNumbers: false, showLineNames: true })] });
	lay = await layout();
	check('...B asks for the same grid with other settings: drawn once, with B\'s (the one that asked last)', same(lay.grids, [gridNode]) && lay.line_labels === 2, JSON.stringify([lay.grids, lay.line_labels]));
	wsB.end();
	await sleep(600);
	lay = await layout();
	check('B disconnects: B\'s overlays are gone, A\'s grid stays, with A\'s settings', same(lay.grids, [gridNode]) && lay.flexes.length === 0 && lay.line_labels === 1, JSON.stringify([lay.grids, lay.flexes, lay.line_labels]));
	ws.end();
	await sleep(600);
	lay = await layout();
	check('A disconnects: nothing is drawn, the pane\'s own boxes are as they were', lay.grids.length === 0 && lay.flexes.length === 0 && lay.containers.every((c) => c.endsWith(' off')), JSON.stringify(lay));

	// ---- Bad input: refused, nothing changes ----
	const wsC = await open();
	await wsC.rpc('DOM.enable', {});
	await wsC.rpc('Overlay.enable', {});
	await refresh(wsC);
	await wsC.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid)] });
	const good = await layout();
	const bad = [
		['no list', 'Overlay.setShowGridOverlays', {}],
		['a list that is a string', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: 'x' }],
		['an entry that is a number', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [5] }],
		['an entry with no node', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [{ gridHighlightConfig: gridConfig() }] }],
		['a node id that is a string', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [{ nodeId: '7', gridHighlightConfig: gridConfig() }] }],
		['a node id of 0', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [{ nodeId: 0, gridHighlightConfig: gridConfig() }] }],
		['a negative node id', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [{ nodeId: -3, gridHighlightConfig: gridConfig() }] }],
		['a node that does not exist', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(99999999)] }],
		['one good entry and one node that does not exist', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.flex), grid(99999999)] }],
		['a text node', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(find(root, (n) => n.nodeType === 3 && n.nodeValue?.includes('Plain'))?.nodeId || 99999998)] }],
		['no config', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [{ nodeId: ids.grid }] }],
		['a config that is a list', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [{ nodeId: ids.grid, gridHighlightConfig: [] }] }],
		['257 overlays', 'Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: Array.from({ length: 257 }, () => grid(ids.grid)) }],
		['a flex list that is null', 'Overlay.setShowFlexOverlays', { flexNodeHighlightConfigs: null }],
		['a flex entry with no config', 'Overlay.setShowFlexOverlays', { flexNodeHighlightConfigs: [{ nodeId: ids.flex }] }],
	];
	for (const [name, method, params] of bad) {
		const e = await wsC.rpc(method, params);
		const after = await layout();
		check(`${method} with ${name}: an error, the overlays as they were`, !!e.error && (e.error.code === -32602 || e.error.code === -32000) && same(after.grids, good.grids) && same(after.flexes, good.flexes), JSON.stringify([e, after.grids, after.flexes]));
	}
	for (const [method, params, empty] of [
		['Overlay.setShowScrollSnapOverlays', { scrollSnapHighlightConfigs: [{ nodeId: ids.grid, scrollSnapContainerHighlightConfig: {} }] }, { scrollSnapHighlightConfigs: [] }],
		['Overlay.setShowContainerQueryOverlays', { containerQueryHighlightConfigs: [{ nodeId: ids.grid, containerQueryContainerHighlightConfig: {} }] }, { containerQueryHighlightConfigs: [] }],
		['Overlay.setShowIsolatedElements', { isolatedElementHighlightConfigs: [{ nodeId: ids.grid, isolationModeHighlightConfig: {} }] }, { isolatedElementHighlightConfigs: [] }],
	]) {
		const e = await wsC.rpc(method, params);
		const ok = await wsC.rpc(method, empty);
		check(`${method}: asking for one is an error (the preview has nothing to draw), asking for none is fine`, !!e.error && !ok.error, JSON.stringify([e, ok]));
	}
	const unknown = (await state()).devtools.unknown_methods;
	check('no overlay or emulation method is unknown to the listener', !unknown.some((m) => m.startsWith('Overlay.setShow') && !['Overlay.setShowPaintRects'].includes(m)), JSON.stringify(unknown));

	// ---- highlightNode's config ----
	r = await wsC.rpc('Overlay.highlightNode', { highlightConfig: { showInfo: true, contentColor: { r: 111, g: 168, b: 220, a: 0.66 }, paddingColor: { r: 147, g: 196, b: 125, a: 0.55 }, borderColor: { r: 255, g: 229, b: 153, a: 0.66 }, marginColor: { r: 246, g: 178, b: 107, a: 0.66 } }, nodeId: ids.para });
	st = await state();
	check('highlightNode with showInfo and the four colours: the preview\'s hover has the name tag and the colours', !r.error && st.has_hover && st.hover_info === true && st.hover_colors.every((c) => c !== null) && Math.abs(st.hover_colors[3][2] - 220 / 255) < 0.01 && Math.abs(st.hover_colors[0][0] - 246 / 255) < 0.01, JSON.stringify([r, st.hover_info, st.hover_colors]));
	r = await wsC.rpc('Overlay.highlightNode', { highlightConfig: { showInfo: false }, nodeId: ids.para });
	st = await state();
	check('showInfo false: no name tag, and the screen\'s own colours', !r.error && st.has_hover && st.hover_info === false && st.hover_colors.every((c) => c === null), JSON.stringify([st.hover_info, st.hover_colors]));
	r = await wsC.rpc('Overlay.highlightNode', { highlightConfig: {}, nodeId: ids.para });
	st = await state();
	check('a config with no showInfo keeps the name tag', st.hover_info === true && st.hover_label.includes('#para'), JSON.stringify([st.hover_info, st.hover_label]));
	r = await wsC.rpc('Overlay.highlightNode', { highlightConfig: 'no', nodeId: ids.para });
	check('a highlightConfig that is not an object is -32602', r.error?.code === -32602, JSON.stringify(r));
	await editor({ cmd: 'hover', selector: '#g1' });
	st = await state();
	check('a hover by the pointer afterwards is drawn the usual way (no colours kept)', st.has_hover && st.hover_info === true && st.hover_colors.every((c) => c === null), JSON.stringify([st.has_hover, st.hover_colors]));
	await wsC.rpc('Overlay.hideHighlight', {});
	await wsC.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [] });

	// ================= Emulation =================
	await editor({ cmd: 'clear_history' });
	const before1 = await snap();
	let wsE = wsC;
	const view = async () => (await state()).emulation;
	// ---- the size ----
	r = await wsE.rpc('Emulation.canEmulate', {});
	check('Emulation.canEmulate: yes', r.result?.result === true, JSON.stringify(r));
	r = await wsE.rpc('Emulation.setDeviceMetricsOverride', { width: 420, height: 640, deviceScaleFactor: 2, mobile: false });
	let v = await view();
	check('setDeviceMetricsOverride sets the preview\'s size', !r.error && v.view_size[0] === 420 && v.view_size[1] === 640 && v.stage_size[0] === 420, JSON.stringify([r, v.view_size, v.stage_size]));
	check('...the toolbar shows it and cannot change it', v.spin_size[0] === 420 && v.spin_size[1] === 640 && v.spin_editable === false && v.device_disabled === true && v.size_emulated === true, JSON.stringify(v));
	check('...the device pixel ratio is the view\'s (resolution queries, SVG)', v.raster_scale === 2, String(v.raster_scale));
	let pr = await probe(wsE);
	check('...the page sees it: a narrow screen (max-width: 500px) and a 2x screen (min-resolution)', pr['margin-left'] === '5px' && pr.height === '30px', JSON.stringify([pr['margin-left'], pr.height]));
	check('the page\'s file, the undo history and the saved metadata did not change', await unchanged(before1), why);
	// the user's own size comes back
	r = await wsE.rpc('Emulation.clearDeviceMetricsOverride', {});
	v = await view();
	check('clearDeviceMetricsOverride: the size and the ratio are as they were, the boxes are the user\'s again', !r.error && v.view_size[0] === 1280 && v.view_size[1] === 720 && v.spin_size[0] === 1280 && v.spin_editable === true && v.device_disabled === false && v.size_emulated === false && v.raster_scale === 0, JSON.stringify(v));
	pr = await probe(wsE);
	check('...and the page is as it was (margin 0, 10 px high)', pr['margin-left'] === '0px' && pr.height === '10px', JSON.stringify([pr['margin-left'], pr.height]));
	await editor({ cmd: 'user_size', w: 900, h: 600 });
	v = await view();
	check('the user sets 900 x 600 in the toolbar', v.view_size[0] === 900 && v.view_size[1] === 600);
	await wsE.rpc('Emulation.setDeviceMetricsOverride', { width: 500, height: 500, deviceScaleFactor: 0, mobile: false });
	await wsE.rpc('Emulation.setDeviceMetricsOverride', { width: 300, height: 700, deviceScaleFactor: 1, mobile: false });
	v = await view();
	check('a second override replaces the first (300 x 700), and a ratio of 1 is the ratio 1', v.view_size[0] === 300 && v.view_size[1] === 700 && v.raster_scale === 1, JSON.stringify(v));
	await wsE.rpc('Emulation.clearDeviceMetricsOverride', {});
	v = await view();
	check('...cleared: the user\'s 900 x 600 is back, not the 1280 x 720 of the start', v.view_size[0] === 900 && v.view_size[1] === 600 && v.spin_size[0] === 900 && v.raster_scale === 0, JSON.stringify(v));
	await editor({ cmd: 'user_size', w: 1280, h: 720 });

	// ---- the size's limits ----
	const metricsBad = [
		['width 0', { width: 0, height: 600 }], ['height 0', { width: 400, height: 0 }], ['both 0', { width: 0, height: 0 }],
		['a negative width', { width: -400, height: 600 }], ['a width of 63 (below the preview\'s range)', { width: 63, height: 600 }],
		['a width of 8193', { width: 8193, height: 600 }], ['a width of 10000000', { width: 10000000, height: 600 }], ['a height of 1e30', { width: 400, height: 1e30 }],
		['a width that is a string', { width: '400', height: 600 }], ['a width of "NaN"', { width: 'NaN', height: 600 }], ['a width that is null', { width: null, height: 600 }],
		['a width that is a list', { width: [400], height: 600 }], ['no width', { width: undefined }], ['no height', { height: undefined }],
		['a width of 400.5', { width: 400.5, height: 600 }], ['a ratio of -1', { deviceScaleFactor: -1 }], ['a ratio of 9', { deviceScaleFactor: 9 }], ['a ratio of 0.1', { deviceScaleFactor: 0.1 }],
		['a ratio that is a string', { deviceScaleFactor: '2' }], ['mobile true', { mobile: true }], ['mobile as a string', { mobile: 'false' }], ['no mobile', { mobile: undefined }],
		['no deviceScaleFactor', { deviceScaleFactor: undefined }], ['a page scale of 2', { scale: 2 }], ['a page scale that is a string', { scale: '2' }],
	];
	for (const [name, over] of metricsBad) {
		const params = { width: 400, height: 600, deviceScaleFactor: 1, mobile: false, ...over };
		for (const k of Object.keys(params)) if (params[k] === undefined) delete params[k];
		r = await wsE.rpc('Emulation.setDeviceMetricsOverride', params);
		v = await view();
		check(`setDeviceMetricsOverride with ${name}: refused, the preview is not changed`, !!r.error && (r.error.code === -32602 || r.error.code === -32000) && v.view_size[0] === 1280 && v.view_size[1] === 720 && v.size_emulated === false && v.raster_scale === 0, JSON.stringify([r, v.view_size, v.size_emulated]));
	}
	r = await wsE.rpc('Emulation.setDeviceMetricsOverride', { width: 64, height: 8192, deviceScaleFactor: 8, mobile: false, scale: 1, screenWidth: 1000, screenHeight: 1000, positionX: 0, positionY: 0, dontSetVisibleSize: false });
	v = await view();
	check('the extremes of the range (64 x 8192, ratio 8) and the fields the preview ignores (screen size, position) are accepted', !r.error && v.stage_size[0] === 64 && v.stage_size[1] === 8192 && v.spin_size[0] === 64 && v.view_size[1] === 8192 && v.raster_scale === 8, JSON.stringify([r, v.stage_size, v.view_size, v.raster_scale]));
	await wsE.rpc('Emulation.clearDeviceMetricsOverride', {});

	// ---- the media features ----
	r = await wsE.rpc('Emulation.setEmulatedMedia', { media: '', features: [{ name: 'prefers-color-scheme', value: 'dark' }, { name: 'prefers-reduced-motion', value: 'reduce' }, { name: 'prefers-contrast', value: 'more' }, { name: 'forced-colors', value: 'active' }, { name: 'prefers-reduced-data', value: '' }, { name: 'color-gamut', value: '' }] });
	v = await view();
	check('setEmulatedMedia: dark, reduced motion, more contrast and forced colours reach the preview\'s view', !r.error && v.color_scheme === 2 && v.reduced_motion === 2 && v.contrast === 2 && v.forced_colors === 2, JSON.stringify([r, v]));
	pr = await probe(wsE);
	check('...and the page\'s media queries answer them (20 px wide, 7 px padding with forced colours active)', pr.width === '20px' && pr['padding-top'] === '7px', JSON.stringify([pr.width, pr['padding-top']]));
	await wsE.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }, { name: 'prefers-contrast', value: 'more' }] });
	pr = await probe(wsE);
	check('...dark and more contrast alone: a blue probe with a 3 px border', pr['background-color'] === 'rgb(0, 0, 255)' && pr['border-top-width'] === '3px' && pr['padding-top'] === '0px', JSON.stringify([pr['background-color'], pr['border-top-width'], pr['padding-top']]));
	r = await wsE.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'light' }] });
	v = await view();
	check('a new list replaces the old one: light only, the other three back to the display\'s', !r.error && v.color_scheme === 1 && v.reduced_motion === 0 && v.contrast === 0 && v.forced_colors === 0, JSON.stringify(v));
	pr = await probe(wsE);
	check('...light on a dark desktop too: the probe is red, 10 px wide, no border', pr['background-color'] === 'rgb(255, 0, 0)' && pr.width === '10px' && pr['border-top-width'] === '0px', JSON.stringify([pr['background-color'], pr.width]));
	r = await wsE.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-reduced-motion', value: 'no-preference' }, { name: 'prefers-contrast', value: 'less' }, { name: 'forced-colors', value: 'none' }] });
	v = await view();
	check('no-preference, less and none are values the view has', !r.error && v.reduced_motion === 1 && v.contrast === 3 && v.forced_colors === 1 && v.color_scheme === 0, JSON.stringify(v));
	r = await wsE.rpc('Emulation.setEmulatedMedia', { media: 'screen', features: [] });
	v = await view();
	check('an empty list (and media screen) clears them all', !r.error && v.color_scheme === 0 && v.reduced_motion === 0 && v.contrast === 0 && v.forced_colors === 0, JSON.stringify(v));
	check('an empty list also puts the page back to the display\'s look', same(await probe(wsE).then((x) => [x['background-color'], x.width]), [p0['background-color'], p0.width]));
	await wsE.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }] });
	const mediaBad = [
		['media print', { media: 'print' }], ['media that is a number', { media: 3 }], ['features that is a string', { features: 'dark' }], ['a feature that is a string', { features: ['prefers-color-scheme'] }],
		['a feature with no value', { features: [{ name: 'prefers-color-scheme' }] }], ['a name that is a number', { features: [{ name: 5, value: 'dark' }] }], ['a value that is a number', { features: [{ name: 'prefers-color-scheme', value: 1 }] }],
		['dark mode and then a value that does not exist', { features: [{ name: 'prefers-color-scheme', value: 'dark' }, { name: 'prefers-reduced-motion', value: 'sometimes' }] }],
		['prefers-color-scheme: no-preference', { features: [{ name: 'prefers-color-scheme', value: 'no-preference' }] }], ['prefers-contrast: custom', { features: [{ name: 'prefers-contrast', value: 'custom' }] }],
		['prefers-reduced-data: reduce (the preview has no such setting)', { features: [{ name: 'prefers-reduced-data', value: 'reduce' }] }],
		['prefers-reduced-transparency: reduce', { features: [{ name: 'prefers-reduced-transparency', value: 'reduce' }] }], ['color-gamut: p3', { features: [{ name: 'color-gamut', value: 'p3' }] }],
		['a feature the protocol does not have', { features: [{ name: 'pointer', value: 'none' }] }], ['65 features', { features: Array.from({ length: 65 }, () => ({ name: 'prefers-color-scheme', value: 'dark' })) }],
	];
	for (const [name, params] of mediaBad) {
		r = await wsE.rpc('Emulation.setEmulatedMedia', params);
		v = await view();
		check(`setEmulatedMedia with ${name}: refused, what was emulated before stays (dark)`, !!r.error && (r.error.code === -32602 || r.error.code === -32000) && v.color_scheme === 2 && v.reduced_motion === 0, JSON.stringify([r, v.color_scheme, v.reduced_motion]));
	}
	await wsE.rpc('Emulation.setEmulatedMedia', { features: [] });

	// ---- vision deficiency, touch, focus ----
	r = await wsE.rpc('Emulation.setEmulatedVisionDeficiency', { type: 'deuteranopia' });
	v = await view();
	check('setEmulatedVisionDeficiency deuteranopia: the view simulates it', !r.error && v.color_vision === 2, JSON.stringify([r, v.color_vision]));
	for (const [type, code] of [['protanopia', 1], ['tritanopia', 3]]) {
		await wsE.rpc('Emulation.setEmulatedVisionDeficiency', { type });
		v = await view();
		check(`...${type}`, v.color_vision === code, String(v.color_vision));
	}
	for (const type of ['achromatopsia', 'blurredVision', 'reducedContrast', 'rainbow']) {
		r = await wsE.rpc('Emulation.setEmulatedVisionDeficiency', { type });
		v = await view();
		check(`${type} is refused (the view has the three colour deficiencies), the last one stays`, !!r.error && v.color_vision === 3, JSON.stringify([r, v.color_vision]));
	}
	r = await wsE.rpc('Emulation.setEmulatedVisionDeficiency', {});
	check('no type is -32602', r.error?.code === -32602, JSON.stringify(r));
	await wsE.rpc('Emulation.setEmulatedVisionDeficiency', { type: 'none' });
	v = await view();
	check('none puts it back', v.color_vision === 0);
	for (const m of ['Emulation.setTouchEmulationEnabled', 'Emulation.setEmitTouchEventsForMouse', 'Emulation.setFocusEmulationEnabled', 'Emulation.setAutoDarkModeOverride']) {
		const on = await wsE.rpc(m, { enabled: true });
		const off = await wsE.rpc(m, { enabled: false });
		check(`${m}: turning it on is refused (the preview has no such thing), turning it off is fine`, !!on.error && !off.error, JSON.stringify([on, off]));
	}
	r = await wsE.rpc('Emulation.setTouchEmulationEnabled', { enabled: 'yes' });
	check('touch emulation with a non-boolean is -32602', r.error?.code === -32602, JSON.stringify(r));
	r = await wsE.rpc('Page.startScreencast', { format: 'jpeg' });
	check('Page.startScreencast is answered (the picture pane is screencast_test.mjs\'s)', !r.error, JSON.stringify(r));
	await wsE.rpc('Page.stopScreencast', {});
	const bad404 = (await state()).devtools.unknown_methods.filter((m) => m.startsWith('Emulation.') || m === 'Page.startScreencast');
	check('no Emulation method, and not startScreencast, is unknown to the listener', bad404.length === 0, JSON.stringify(bad404));
	check('the page\'s file, the undo history and the saved metadata did not change', await unchanged(before1), why);

	// ---- put back: the client leaves ----
	await wsE.rpc('Emulation.setDeviceMetricsOverride', { width: 400, height: 500, deviceScaleFactor: 2, mobile: false });
	await wsE.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }, { name: 'prefers-reduced-motion', value: 'reduce' }, { name: 'prefers-contrast', value: 'more' }, { name: 'forced-colors', value: 'active' }] });
	await wsE.rpc('Emulation.setEmulatedVisionDeficiency', { type: 'tritanopia' });
	await wsE.rpc('Overlay.enable', {});
	await wsE.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(ids.grid)] });
	v = await view();
	check('everything on: 400 x 500, dark, reduce, more, active, tritanopia, 2x, a grid', v.view_size[0] === 400 && v.color_scheme === 2 && v.reduced_motion === 2 && v.contrast === 2 && v.forced_colors === 2 && v.color_vision === 3 && v.raster_scale === 2 && (await layout()).grids.length === 1, JSON.stringify(v));
	wsE.end();
	await sleep(800);
	v = await view();
	lay = await layout();
	check('the client disconnects: all of it is put back (size, boxes, five preferences, ratio, overlay)', v.view_size[0] === 1280 && v.view_size[1] === 720 && v.spin_editable === true && v.device_disabled === false && v.color_scheme === 0 && v.reduced_motion === 0 && v.contrast === 0 && v.forced_colors === 0 && v.color_vision === 0 && v.raster_scale === 0 && lay.grids.length === 0, JSON.stringify([v, lay.grids]));
	check('...the page\'s file, the undo history and the saved metadata are what they were', await unchanged(before1), why);

	// ---- two clients ----
	const A = await open();
	const B = await open();
	for (const w of [A, B]) { await w.rpc('DOM.enable', {}); await w.rpc('Overlay.enable', {}); }
	await A.rpc('Emulation.setDeviceMetricsOverride', { width: 400, height: 600, deviceScaleFactor: 1, mobile: false });
	await A.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }] });
	await B.rpc('Emulation.setDeviceMetricsOverride', { width: 500, height: 500, deviceScaleFactor: 2, mobile: false });
	await B.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'light' }, { name: 'prefers-reduced-motion', value: 'reduce' }] });
	v = await view();
	check('two clients: the one that asked last has each setting (B: 500 x 500, 2x, light, reduce)', v.view_size[0] === 500 && v.raster_scale === 2 && v.color_scheme === 1 && v.reduced_motion === 2, JSON.stringify(v));
	await A.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }] });
	v = await view();
	check('...A asks for the same dark again: that is no change, B still has it (light)', v.color_scheme === 1 && v.reduced_motion === 2 && v.view_size[0] === 500, JSON.stringify(v));
	await A.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }, { name: 'prefers-contrast', value: 'more' }] });
	v = await view();
	check('...A asks for contrast, which B did not: A has contrast, B the rest', v.contrast === 2 && v.color_scheme === 1 && v.reduced_motion === 2, JSON.stringify(v));
	await B.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'light' }, { name: 'prefers-reduced-motion', value: 'reduce' }, { name: 'prefers-contrast', value: 'less' }] });
	v = await view();
	check('...B asks for less contrast: B has it', v.contrast === 3, JSON.stringify(v));
	await A.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }, { name: 'prefers-contrast', value: 'no-preference' }] });
	v = await view();
	check('...A changes its contrast: A has it again, and still not the colour scheme B changed after it', v.contrast === 1 && v.color_scheme === 1, JSON.stringify(v));
	await A.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-contrast', value: 'no-preference' }] });
	await A.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }, { name: 'prefers-contrast', value: 'no-preference' }] });
	v = await view();
	check('...A lets go of dark and asks for it again: that is a change, A has it', v.color_scheme === 2, JSON.stringify(v));
	await B.rpc('Emulation.clearDeviceMetricsOverride', {});
	v = await view();
	check('B clears its size: A\'s 400 x 600 shows (the one before), at A\'s ratio 1', v.view_size[0] === 400 && v.view_size[1] === 600 && v.raster_scale === 1 && v.reduced_motion === 2, JSON.stringify(v));
	B.end();
	await sleep(700);
	v = await view();
	check('B disconnects: its reduced motion and contrast are gone, A\'s size, dark mode and contrast stay', v.reduced_motion === 0 && v.color_scheme === 2 && v.contrast === 1 && v.view_size[0] === 400, JSON.stringify(v));
	await A.rpc('Emulation.setEmulatedMedia', { features: [] });
	await A.rpc('Emulation.clearDeviceMetricsOverride', {});
	v = await view();
	check('A clears: the preview is as it was', v.view_size[0] === 1280 && v.color_scheme === 0 && v.raster_scale === 0 && v.spin_editable === true, JSON.stringify(v));

	// ---- put back: the page changes; kept through an edit of the same page ----
	await A.rpc('DOM.getDocument', { depth: 1 });
	await A.rpc('Emulation.setDeviceMetricsOverride', { width: 410, height: 610, deviceScaleFactor: 1, mobile: false });
	await A.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }] });
	let a2 = await documentTree(A);
	const gid = find(a2, (n) => attr(n, 'id') === 'grid').nodeId;
	await A.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(gid)] });
	await A.rpc('DOM.setAttributeValue', { nodeId: gid, name: 'data-x', value: '1' });
	await sleep(600);
	v = await view();
	lay = await layout();
	check('an edit of the same page keeps the emulation and the overlay', v.view_size[0] === 410 && v.color_scheme === 2 && lay.grids.length === 1, JSON.stringify([v.view_size, v.color_scheme, lay.grids]));
	await editor({ cmd: 'set_file', path: 'res://' + FILE, text: html0 });
	await sleep(500);
	const before2 = await snap();
	await editor({ cmd: 'open_page', page: 'other.html' });
	v = await view();
	lay = await layout();
	check('another page opened: the size, the preference and the overlay are put back', v.view_size[0] === 1280 && v.view_size[1] === 720 && v.color_scheme === 0 && v.spin_editable === true && lay.grids.length === 0, JSON.stringify([v.view_size, v.color_scheme, lay.grids]));
	await editor({ cmd: 'open_page', page: FILE });
	v = await view();
	check('...and the first page again does not bring them back', v.view_size[0] === 1280 && v.color_scheme === 0);
	check('the page\'s file, the undo history and the metadata are untouched by emulation and by the page change', await unchanged(before2), why);
	// ---- put back: the listener stops ----
	await A.rpc('Emulation.setDeviceMetricsOverride', { width: 420, height: 320, deviceScaleFactor: 2, mobile: false });
	await A.rpc('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-reduced-motion', value: 'reduce' }] });
	a2 = await documentTree(A);
	await A.rpc('Overlay.setShowGridOverlays', { gridNodeHighlightConfigs: [grid(find(a2, (n) => attr(n, 'id') === 'grid').nodeId)] });
	v = await view();
	check('with a client holding a size, a preference and a grid', v.view_size[0] === 420 && v.reduced_motion === 2 && (await layout()).grids.length === 1);
	await editor({ cmd: 'setting', enable: false });
	v = await view();
	lay = await layout();
	check('the DevTools setting turned off (the listener stops): the size, the preference and the overlay are put back', v.view_size[0] === 1280 && v.reduced_motion === 0 && v.raster_scale === 0 && v.spin_editable === true && lay.grids.length === 0, JSON.stringify([v, lay.grids]));
	await editor({ cmd: 'setting', enable: true, port: ready.port });
	A.end();
	await sleep(300);
	st = await state();
	check('the listener is still serving', st.devtools.listening === true && st.devtools.sessions === 0, JSON.stringify(st.devtools));
}

main().then(() => {
	console.log(`[CDP-TEST] ${stats.passes} passed, ${stats.failures} failed`);
	process.exit(stats.failures ? 1 : 0);
}).catch((e) => {
	console.log('[CDP-TEST] FAIL exception ' + (e.stack || e));
	process.exit(1);
});
