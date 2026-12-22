// The CSS domain of the UI main screen's DevTools listener (modules/html_ui/editor/cdp, board task 406 stage 2), by the raw client of
// cdp_client.mjs against a windowed editor with styled.html open: the sheets and their events, matched, inline and computed styles with
// real source ranges, every kind of edit with the files' text compared exactly, undo and redo, hostile input, and edits made in the editor
// reaching the client. The project's files are read from CDP_TEST_PROJECT.
//   node css_test.mjs <CDP_TEST_DIR>
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, open, find, attr, documentTree } from './cdp_client.mjs';

const PROJECT = process.env.CDP_TEST_PROJECT;
const read = (f) => fs.readFileSync(path.join(PROJECT, f), 'utf8');

// ---- Positions as the protocol counts them: 0-based lines, UTF-16 columns (the same units as a JavaScript string) ----
function lineStarts(t) {
	const s = [0];
	for (let i = 0; i < t.length; i++) { const c = t[i]; if (c === '\n' || c === '\f' || (c === '\r' && t[i + 1] !== '\n')) s.push(i + 1); }
	return s;
}
const indexOf = (t, line, col) => lineStarts(t)[line] + col;
const slice = (t, r) => t.slice(indexOf(t, r.startLine, r.startColumn), indexOf(t, r.endLine, r.endColumn));
const rangeOf = (t, begin, end) => {
	const s = lineStarts(t);
	const pos = (o) => { let l = 0; while (l + 1 < s.length && s[l + 1] <= o) l++; return [l, o - s[l]]; };
	const [startLine, startColumn] = pos(begin), [endLine, endColumn] = pos(end);
	return { startLine, startColumn, endLine, endColumn };
};

async function main() {
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	ctx.port = ready.port;
	ctx.target = JSON.parse((await get('/json/list')).body)[0].id;
	const CSS_FILE = 'styled.css', HTML_FILE = 'styled.html';
	const css0 = read(CSS_FILE), html0 = read(HTML_FILE);
	const styleText0 = html0.slice(html0.indexOf('<style>') + 7, html0.indexOf('</style>'));
	let css = css0, html = html0;
	const files = () => ({ css: read(CSS_FILE), html: read(HTML_FILE) });
	const rpc = async (ws, method, params) => (await ws.rpc(method, params));
	const sleepFor = sleep;

	const ws = await open();
	const events = (from, method) => ws.events.slice(from).filter((e) => !method || e.method === method);
	await ws.rpc('DOM.enable', {});

	// ---- CSS.enable and the sheets ----
	let before = ws.events.length;
	let m = await ws.rpc('CSS.enable', {});
	check('CSS.enable', !m.error, JSON.stringify(m));
	const added = events(before, 'CSS.styleSheetAdded').map((e) => e.params.header);
	check('CSS.enable sends styleSheetAdded for every sheet (the file, the <style> element, the user agent sheet)', added.length === 3, JSON.stringify(added.map((h) => h.sourceURL)));
	const linkHeader = added.find((h) => h.sourceURL.endsWith('/styled.css'));
	const styleHeader = added.find((h) => h.isInline);
	const uaHeader = added.find((h) => h.origin === 'user-agent');
	check('the linked file: a regular, not inline, sheet at its file URL', linkHeader && linkHeader.origin === 'regular' && linkHeader.isInline === false && linkHeader.sourceURL === 'file://' + path.join(PROJECT, CSS_FILE), JSON.stringify(linkHeader));
	check('the file header has its length and end position', linkHeader.length === css0.length && JSON.stringify([linkHeader.endLine, linkHeader.endColumn]) === JSON.stringify([css0.split('\n').length - 1, 0]), JSON.stringify(linkHeader));
	const styleOffset = html0.indexOf('<style>') + 7;
	check('the <style> element: inline, its text starts where it does in the page', styleHeader && styleHeader.sourceURL.endsWith('/styled.html') && styleHeader.startLine === html0.slice(0, styleOffset).split('\n').length - 1 && styleHeader.startColumn === 7 && styleHeader.length === styleText0.length, JSON.stringify(styleHeader));
	check('the user agent sheet is marked as such', uaHeader && uaHeader.sourceURL === '' && uaHeader.length > 1000, JSON.stringify(uaHeader)?.slice(0, 200));
	check('every header names the frame of the target', added.every((h) => h.frameId === ctx.target && /^\d+$/.test(h.styleSheetId)));
	check('sheet ids are distinct', new Set(added.map((h) => h.styleSheetId)).size === 3);
	const ids = { css: linkHeader.styleSheetId, style: styleHeader.styleSheetId, ua: uaHeader.styleSheetId };
	const sheetText = async (id) => (await ws.rpc('CSS.getStyleSheetText', { styleSheetId: id })).result?.text;
	check('CSS.getStyleSheetText of the file is the file', (await sheetText(ids.css)) === css0);
	check('CSS.getStyleSheetText of the <style> element is its content', (await sheetText(ids.style)) === styleText0);
	check('CSS.getStyleSheetText of the user agent sheet is its text', (await sheetText(ids.ua)).includes('display: block'));
	m = await ws.rpc('CSS.getStyleSheetText', { styleSheetId: '99999' });
	check('CSS.getStyleSheetText of an unknown id is an error', m.error?.code === -32000, JSON.stringify(m));
	for (const bad of [5, null, {}, [], true]) {
		m = await ws.rpc('CSS.getStyleSheetText', { styleSheetId: bad });
		check(`CSS.getStyleSheetText with styleSheetId ${JSON.stringify(bad)} is -32602`, m.error?.code === -32602, JSON.stringify(m));
	}
	m = await ws.rpc('CSS.getStyleSheetText', {});
	check('CSS.getStyleSheetText without an id is -32602', m.error?.code === -32602);

	// ---- Nodes ----
	let root = await documentTree(ws);
	const nodes = () => ({
		title: find(root, (n) => attr(n, 'id') === 'title'), sub: find(root, (n) => attr(n, 'id') === 'sub'), footer: find(root, (n) => attr(n, 'id') === 'footer'),
		sword: find(root, (n) => attr(n, 'id') === 'sword'), note: find(find(root, (n) => attr(n, 'id') === 'sword'), (n) => n.nodeName === 'P'),
		h3: find(find(root, (n) => attr(n, 'id') === 'sword'), (n) => n.nodeName === 'H3'), body: find(root, (n) => n.nodeName === 'BODY'), html: find(root, (n) => n.nodeName === 'HTML'),
		styleEl: find(root, (n) => n.nodeName === 'STYLE'),
	});
	let N = nodes();
	check('the <style> header names the <style> element as its owner', styleHeader.ownerNode === N.styleEl.nodeId, `${styleHeader.ownerNode} ${N.styleEl.nodeId}`);

	// ---- Checking a style against the text it came from ----
	const verifyStyle = (text, style, what) => {
		let ok = style && slice(text, style.range) === style.cssText;
		const bad = [];
		for (const p of style.cssProperties) {
			if (!p.range) { bad.push(p.name + ' has no range'); continue; }
			if (slice(text, p.range) !== p.text) bad.push(`${p.name}: "${slice(text, p.range)}" != "${p.text}"`);
			if (!(style.range.startLine < p.range.startLine || (style.range.startLine === p.range.startLine && style.range.startColumn <= p.range.startColumn))) bad.push(p.name + ' starts before the style');
		}
		check(`${what}: cssText is the text of the range, every property's text is the text of its range`, ok && bad.length === 0, JSON.stringify(bad) + ' ' + JSON.stringify(style).slice(0, 300));
	};
	const verifyRule = async (rule, what) => {
		const text = await sheetText(rule.styleSheetId);
		const list = rule.selectorList;
		check(`${what}: the selector list's text is the text of its range`, slice(text, list.range) === list.text, JSON.stringify(list).slice(0, 200));
		check(`${what}: the selectors are the list split at its commas`, list.selectors.map((s) => s.text).join(',') === list.text.split(',').map((s) => s.trim()).join(','), JSON.stringify(list.selectors));
		verifyStyle(text, rule.style, what);
		return text;
	};
	const matched = async (node) => (await ws.rpc('CSS.getMatchedStylesForNode', { nodeId: node.nodeId })).result;
	const props = (style) => style.cssProperties.map((p) => `${p.disabled ? '/' : ''}${p.name}:${p.value}`);
	const ruleBy = (res, selector) => res.matchedCSSRules.map((r) => r.rule).find((r) => r.selectorList.text === selector && r.origin === 'regular');

	// ---- Matched styles of <p class="note"> in #sword ----
	let res = await matched(N.note);
	check('getMatchedStylesForNode answers with the lists the panes read', ['inlineStyle', 'matchedCSSRules', 'inherited', 'pseudoElements'].every((k) => Array.isArray(res[k]) || res[k] !== undefined), Object.keys(res).join());
	const ua = res.matchedCSSRules.filter((r) => r.rule.origin === 'user-agent');
	const author = res.matchedCSSRules.filter((r) => r.rule.origin === 'regular');
	check('the user agent rules come first (the weakest first), then the page\'s', ua.length >= 1 && res.matchedCSSRules.slice(0, ua.length).every((r) => r.rule.origin === 'user-agent'), res.matchedCSSRules.map((r) => r.rule.origin).join());
	check('the user agent rules have no sheet id and no ranges (not editable)', ua.every((r) => !r.rule.style.styleSheetId && !r.rule.style.range && r.rule.style.cssProperties.every((p) => !p.range)));
	check('the page\'s rules for the note, weakest first: the .note of the file (in @media), the .note of the <style>, then .card p', author.map((r) => r.rule.selectorList.text).join() === '.note,.note,.card p', author.map((r) => r.rule.selectorList.text).join());
	for (const r of author) await verifyRule(r.rule, `rule ${r.rule.selectorList.text}`);
	const mediaRule = author[0].rule;
	check('a rule inside @media says so', mediaRule.media?.length === 1 && mediaRule.media[0].text === '(min-width: 200px)' && mediaRule.media[0].source === 'mediaRule', JSON.stringify(mediaRule.media));
	check('a rule not in @media has no media', !author[1].rule.media);
	check('the rule\'s sheet ids are the file\'s and the <style>\'s', author[0].rule.styleSheetId === ids.css && author[1].rule.styleSheetId === ids.style && author[2].rule.styleSheetId === ids.css);
	check('every rule matches with its only selector', res.matchedCSSRules.every((r) => JSON.stringify(r.matchingSelectors) === '[0]' || r.rule.origin === 'user-agent'));
	const cardP = ruleBy(res, '.card p');
	check('a declaration after a comment holding a character outside the BMP: its columns count it as two', slice(css0, cardP.style.cssProperties[0].range) === 'color: green;' && cardP.style.cssProperties[0].range.startColumn === css0.split('\n')[4].indexOf('color'), JSON.stringify(cardP.style.cssProperties[0].range));
	check('parsedOk is true for a declaration the engine understands', cardP.style.cssProperties[0].parsedOk === true);
	const noteStyle = ruleBy(res, '.note') && author[1].rule;
	check('the <style> rule\'s properties', JSON.stringify(props(noteStyle.style)) === '["color:#8a3b00","font-style:italic"]', JSON.stringify(props(noteStyle.style)));
	check('the note has no style attribute: an empty inline style that can be added to', res.inlineStyle.styleSheetId === 'inline:' + N.note.nodeId && res.inlineStyle.cssProperties.length === 0 && res.inlineStyle.cssText === '' && JSON.stringify(res.inlineStyle.range) === JSON.stringify({ startLine: 0, startColumn: 0, endLine: 0, endColumn: 0 }), JSON.stringify(res.inlineStyle));
	// inherited: one entry per ancestor element, nearest first
	check('inherited has an entry for every ancestor element, nearest first (div, body, html)', res.inherited.length === 3, String(res.inherited.length));
	check('...the body\'s rule is in the third-nearest... the second entry', res.inherited[1].matchedCSSRules.some((r) => r.rule.selectorList.text === 'body' && r.rule.styleSheetId === ids.css), JSON.stringify(res.inherited.map((i) => i.matchedCSSRules.map((r) => r.rule.selectorList.text))));
	for (const i of res.inherited) for (const r of i.matchedCSSRules) if (r.rule.origin === 'regular') await verifyRule(r.rule, 'inherited rule ' + r.rule.selectorList.text);
	// a comma list: which selector matches
	res = await matched(N.sub);
	const h12 = ruleBy(res, 'h1, h2');
	check('a rule with a list of selectors: only the one that matches the element is in matchingSelectors', JSON.stringify(res.matchedCSSRules.find((r) => r.rule === h12 || r.rule.selectorList.text === 'h1, h2').matchingSelectors) === '[1]' && h12.selectorList.selectors.length === 2, JSON.stringify(res.matchedCSSRules.map((r) => r.matchingSelectors)));
	await verifyRule(h12, 'h1, h2');
	res = await matched(N.title);
	check('the first selector of the list matches the h1', JSON.stringify(res.matchedCSSRules.find((r) => r.rule.selectorList.text === 'h1, h2').matchingSelectors) === '[0]');
	// a disabled declaration
	res = await matched(N.h3);
	const h3 = ruleBy(res, '.card h3');
	check('a declaration commented out as the Styles pane does is a disabled property with the comment as its range', h3.style.cssProperties.some((p) => p.disabled === true && p.name === 'font-weight' && p.value === 'bold' && p.text === '/* font-weight: bold; */'), JSON.stringify(props(h3.style)));
	await verifyRule(h3, '.card h3 with a disabled declaration');
	// inline style
	res = await matched(N.title);
	check('the inline style of the title: its declarations with ranges in the attribute value', JSON.stringify(props(res.inlineStyle)) === '["letter-spacing:1px","margin:0"]' && res.inlineStyle.cssText === 'letter-spacing: 1px; margin: 0', JSON.stringify(res.inlineStyle));
	verifyStyle(res.inlineStyle.cssText, res.inlineStyle, 'inline style');
	check('...it is not announced as a sheet and getStyleSheetText gives the attribute value', (await sheetText(res.inlineStyle.styleSheetId)) === 'letter-spacing: 1px; margin: 0');
	m = await ws.rpc('CSS.getInlineStylesForNode', { nodeId: N.title.nodeId });
	check('getInlineStylesForNode is the same inline style', JSON.stringify(m.result?.inlineStyle) === JSON.stringify(res.inlineStyle), JSON.stringify(m).slice(0, 200));
	// computed
	m = await ws.rpc('CSS.getComputedStyleForNode', { nodeId: N.title.nodeId });
	const computed = Object.fromEntries((m.result?.computedStyle || []).map((p) => [p.name, p.value]));
	check('getComputedStyleForNode: name/value pairs with the cascade\'s results', computed['color'] === 'rgb(36, 59, 83)' && computed['letter-spacing'] === '1px' && computed['display'] === 'block' && Object.keys(computed).length > 100, JSON.stringify([computed.color, computed['letter-spacing'], computed.display, Object.keys(computed).length]));
	// the text node and bad ids
	const textNode = N.title.children[0];
	for (const method of ['CSS.getMatchedStylesForNode', 'CSS.getInlineStylesForNode', 'CSS.getComputedStyleForNode']) {
		for (const bad of [{}, { nodeId: 0 }, { nodeId: -3 }, { nodeId: 99999999 }, { nodeId: 'x' }, { nodeId: textNode.nodeId }, { nodeId: 1e300 }]) {
			const x = await ws.rpc(method, bad);
			if (!(x.error && (x.error.code === -32602 || x.error.code === -32000))) check(`${method} ${JSON.stringify(bad)} is an error`, false, JSON.stringify(x).slice(0, 200));
		}
	}
	check('every style read refuses a missing, foreign or text node id', true);
	for (const [method, params] of [['CSS.getMediaQueries', {}], ['CSS.getPlatformFontsForNode', { nodeId: N.title.nodeId }], ['CSS.getLayersForNode', { nodeId: N.title.nodeId }], ['CSS.getEnvironmentVariables', {}], ['CSS.trackComputedStyleUpdates', { propertiesToTrack: [] }], ['CSS.takeComputedStyleUpdates', {}], ['CSS.forcePseudoState', { nodeId: N.title.nodeId, forcedPseudoClasses: [] }]]) {
		const x = await ws.rpc(method, params);
		check(`${method} is answered`, !x.error, JSON.stringify(x).slice(0, 200));
	}
	let x = await ws.rpc('CSS.forcePseudoState', { nodeId: N.title.nodeId, forcedPseudoClasses: 'hover' });
	check('forcePseudoState with a bad list is -32602', x.error?.code === -32602);
	x = await ws.rpc('CSS.setMediaText', { styleSheetId: ids.css, range: { startLine: 0, startColumn: 0, endLine: 0, endColumn: 0 }, text: 'x' });
	check('editing an @media condition is refused plainly (the editor cannot write it back)', x.error?.code === -32000 && /cannot be edited/.test(x.error.message), JSON.stringify(x));

	// ---- Edits: each kind, the files compared exactly ----
	// The style of a rule of a sheet, found by its selector, as the client holds it.
	const ruleNow = async (node, selector) => ruleBy(await matched(node), selector);
	const setTexts = (edits) => ws.rpc('CSS.setStyleTexts', { edits });
	const editRule = async (rule, text) => setTexts([{ styleSheetId: rule.style.styleSheetId, range: rule.style.range, text }]);
	const diff = (a, b) => { const x = a.split('\n'), y = b.split('\n'); for (let i = 0; i < Math.max(x.length, y.length); i++) if (x[i] !== y[i]) return `line ${i}: got ${JSON.stringify(x[i])} want ${JSON.stringify(y[i])}`; return ''; };
	const sameFiles = (name) => { const f = files(); check(`${name}: the CSS file is exactly what was expected`, f.css === css, diff(f.css, css)); check(`${name}: the page is exactly what was expected`, f.html === html, diff(f.html, html)); };
	const cdpEvents = (from) => events(from).map((e) => e.method).join();

	await ws.rpc('DOM.setInspectedNode', { nodeId: N.note.nodeId });
	await sleep(300);

	// 1. A value.
	before = ws.events.length;
	let rule = await ruleNow(N.note, '.card p');
	m = await editRule(rule, rule.style.cssText.replace('green', 'blue'));
	css = css.replace('color: green;', 'color: blue;');
	check('setStyleTexts: a value', !m.error && m.result.styles.length === 1, JSON.stringify(m).slice(0, 300));
	sameFiles('a value');
	const cssNow = await sheetText(ids.css);
	check('...the style it answers with is the style as it is now, with its ranges', m.result.styles[0].cssText === ' /* \u{1F600} */ color: blue; ' && slice(css, m.result.styles[0].range) === m.result.styles[0].cssText && m.result.styles[0].styleSheetId === ids.css);
	verifyStyle(css, m.result.styles[0], 'the answer of a value edit');
	check('...and getStyleSheetText gives the new file', cssNow === css);
	let st = (await editor({ cmd: 'state' })).state;
	let rows = (await editor({ cmd: 'styles' })).rows;
	check('...the editor\'s own Styles pane shows the new value (DevTools selected the note)', rows.some((r) => r.startsWith('.card p | color: blue')), JSON.stringify(rows));
	await sleep(500);
	check('...the client that made the edit is not sent styleSheetChanged for it', !events(before, 'CSS.styleSheetChanged').length, cdpEvents(before));
	check('...nor documentUpdated (the tree is the same)', !events(before, 'DOM.documentUpdated').length, cdpEvents(before));
	res = await matched(N.note);
	check('...and the matched styles show it', props(ruleBy(res, '.card p').style).join() === 'color:blue');

	// 2. A second client hears of it.
	const ws2 = await open();
	await ws2.rpc('DOM.enable', {});
	await ws2.rpc('CSS.enable', {});
	check('a second client gets the sheets too', ws2.events.filter((e) => e.method === 'CSS.styleSheetAdded').length === 3 && ws2.events.filter((e) => e.method === 'CSS.styleSheetAdded').some((e) => e.params.header.styleSheetId === ids.css), String(ws2.events.length));
	const before2 = ws2.events.length;
	before = ws.events.length;
	rule = await ruleNow(N.note, '.card p');
	m = await editRule(rule, rule.style.cssText.replace('blue', 'green'));
	css = css.replace('color: blue;', 'color: green;');
	sameFiles('a value, back');
	let ev = await ws2.waitEvent('CSS.styleSheetChanged', 3000, before2);
	check('another client is sent styleSheetChanged with the sheet\'s id', ev?.params?.styleSheetId === ids.css, JSON.stringify(ev));
	await sleep(500);
	check('...and the one that edited is not', !events(before, 'CSS.styleSheetChanged').length);

	// 3. Rename, add, delete, toggle off and on.
	rule = await ruleNow(N.h3, '.card h3');
	m = await editRule(rule, rule.style.cssText.replace('color: #9a2a2a', 'background-color: #9a2a2a'));
	css = css.replace('color: #9a2a2a;', 'background-color: #9a2a2a;');
	check('setStyleTexts: a name', !m.error, JSON.stringify(m).slice(0, 200));
	sameFiles('a name');
	rule = await ruleNow(N.body, 'body');
	m = await editRule(rule, rule.style.cssText + 'border: 0; ');
	css = css.replace('padding: 12px; }', 'padding: 12px; border: 0; }');
	check('setStyleTexts: a declaration added', !m.error && m.result.styles[0].cssProperties.length === 4, JSON.stringify(m).slice(0, 200));
	sameFiles('a declaration added');
	verifyStyle(css, m.result.styles[0], 'the answer of an added declaration');
	rule = await ruleNow(N.title, 'h1, h2');
	m = await editRule(rule, ' color: #243b53; ');
	css = css.replace(' margin: 0 0 8px 0; }', ' }');
	check('setStyleTexts: a declaration deleted', !m.error, JSON.stringify(m).slice(0, 200));
	sameFiles('a declaration deleted');
	rule = await ruleNow(N.note, '.card p');
	m = await editRule(rule, ' /* \u{1F600} */ /* color: green; */ ');
	css = css.replace('color: green; }', '/* color: green; */ }');
	check('setStyleTexts: a declaration switched off (commented out)', !m.error && m.result.styles[0].cssProperties.length === 1 && m.result.styles[0].cssProperties[0].disabled === true, JSON.stringify(m).slice(0, 300));
	sameFiles('a declaration switched off');
	verifyStyle(css, m.result.styles[0], 'the answer of a toggle');
	res = await matched(N.note);
	check('...matched styles list it as disabled', ruleBy(res, '.card p').style.cssProperties[0].disabled === true && ruleBy(res, '.card p').style.cssProperties[0].name === 'color');
	rule = await ruleNow(N.note, '.card p');
	m = await editRule(rule, ' /* \u{1F600} */ color: green; ');
	css = css.replace('/* color: green; */ }', 'color: green; }');
	sameFiles('a declaration switched on');
	// DevTools sends a style's text with no space at its ends (`a {color: red;}`): the rule keeps the spaces it had.
	rule = await ruleNow(N.note, '.card p');
	m = await editRule(rule, '/* \u{1F600} */ color: teal;');
	css = css.replace('color: green; }', 'color: teal; }');
	check('a text with no outer whitespace keeps the whitespace the rule had', !m.error, JSON.stringify(m).slice(0, 200));
	sameFiles('outer whitespace kept');
	rule = await ruleNow(N.note, '.card p');
	m = await editRule(rule, rule.style.cssText.replace('teal', 'green'));
	css = css.replace('color: teal; }', 'color: green; }');
	sameFiles('back to green');

	// 4. A <style> element, and an inline style.
	rule = await ruleNow(N.note, '.note');
	rule = (await matched(N.note)).matchedCSSRules.map((r) => r.rule).find((r) => r.styleSheetId === ids.style);
	m = await editRule(rule, rule.style.cssText.replace('italic', 'normal'));
	html = html.replace('font-style: italic;', 'font-style: normal;');
	check('setStyleTexts in a <style> element: the page file is patched', !m.error && m.result.styles[0].styleSheetId === ids.style, JSON.stringify(m).slice(0, 200));
	sameFiles('a <style> element');
	verifyStyle(await sheetText(ids.style), m.result.styles[0], 'the answer of a <style> edit');
	check('...the <style> sheet text is the element\'s content now', (await sheetText(ids.style)) === html.slice(html.indexOf('<style>') + 7, html.indexOf('</style>')));
	rule = (await matched(N.note)).matchedCSSRules.map((r) => r.rule).find((r) => r.styleSheetId === ids.style);
	m = await editRule(rule, rule.style.cssText.replace('normal', 'italic'));
	html = html.replace('font-style: normal;', 'font-style: italic;');
	sameFiles('the <style> element, back');
	before = ws.events.length;
	m = await setTexts([{ styleSheetId: 'inline:' + N.title.nodeId, range: { startLine: 0, startColumn: 0, endLine: 0, endColumn: 30 }, text: 'letter-spacing: 2px; margin: 0' }]);
	html = html.replace('letter-spacing: 1px;', 'letter-spacing: 2px;');
	check('setStyleTexts of an inline style: the attribute is patched', !m.error && m.result.styles[0].styleSheetId === 'inline:' + N.title.nodeId && m.result.styles[0].cssText === 'letter-spacing: 2px; margin: 0', JSON.stringify(m).slice(0, 300));
	sameFiles('an inline style');
	ev = await ws.waitEvent('DOM.attributeModified', 3000, before);
	check('...the client is told the element\'s attribute changed', ev?.params?.nodeId === N.title.nodeId && ev.params.name === 'style' && ev.params.value === 'letter-spacing: 2px; margin: 0', JSON.stringify(ev));
	check('...with no documentUpdated', !events(before, 'DOM.documentUpdated').length);
	m = await setTexts([{ styleSheetId: 'inline:' + N.footer.nodeId, range: { startLine: 0, startColumn: 0, endLine: 0, endColumn: 0 }, text: 'color: red;' }]);
	html = html.replace('<p id="footer">', '<p id="footer" style="color: red;">');
	check('setStyleTexts of an element with no style attribute adds one', !m.error && m.result.styles[0].cssText === 'color: red;', JSON.stringify(m).slice(0, 300));
	sameFiles('a style attribute added');
	m = await setTexts([{ styleSheetId: 'inline:' + N.footer.nodeId, range: { startLine: 0, startColumn: 0, endLine: 0, endColumn: 11 }, text: '' }]);
	html = html.replace('<p id="footer" style="color: red;">', '<p id="footer">');
	check('an inline style with nothing left takes the attribute away', !m.error && m.result.styles[0].cssText === '', JSON.stringify(m).slice(0, 300));
	sameFiles('a style attribute removed');
	ev = await ws.waitEvent('DOM.attributeRemoved', 3000, before);
	check('...and the client is told the attribute went', ev?.params?.nodeId === N.footer.nodeId && ev.params.name === 'style', JSON.stringify(ev));
	m = await setTexts([{ styleSheetId: 'inline:' + N.title.nodeId, range: { startLine: 0, startColumn: 0, endLine: 0, endColumn: 30 }, text: 'content: "a \\"quoted\\" \\\' value"; color: red' }]);
	html = html.replace('style="letter-spacing: 2px; margin: 0"', 'style="content: &quot;a \\&quot;quoted\\&quot; \\\' value&quot;; color: red"');
	check('an inline value with quotes is written escaped for the attribute', !m.error, JSON.stringify(m).slice(0, 200));
	{
		const h = read(HTML_FILE);
		check('...the page still has the element with a parsable attribute', h.includes('<h1 id="title" style="') && /<h1 id="title" style="[^"]*">Inventory<\/h1>/.test(h), h.split('\n')[9]);
		html = h; // The exact form is the patcher's; what matters is below: the value reads back the same.
		res = await matched(N.title);
		check('...and reads back the same', res.inlineStyle.cssText === 'content: "a \\"quoted\\" \\\' value"; color: red', JSON.stringify(res.inlineStyle.cssText));
	}
	m = await setTexts([{ styleSheetId: 'inline:' + N.title.nodeId, range: res.inlineStyle.range, text: 'letter-spacing: 1px; margin: 0' }]);
	html = read(HTML_FILE);
	check('the title\'s style is back as it was', html === html0, diff(html, html0));

	// 5. A selector, a new rule, the whole text of a sheet.
	rule = await ruleNow(N.h3, '.card h3');
	m = await ws.rpc('CSS.setRuleSelector', { styleSheetId: ids.css, range: rule.selectorList.range, selector: '.card h4' });
	css = css.replace('.card h3 {', '.card h4 {');
	check('setRuleSelector answers with the new selector list and its range', !m.error && m.result.selectorList.text === '.card h4' && slice(css, m.result.selectorList.range) === '.card h4', JSON.stringify(m).slice(0, 300));
	sameFiles('a selector');
	m = await ws.rpc('CSS.setRuleSelector', { styleSheetId: ids.css, range: m.result.selectorList.range, selector: '.card h3,  .card  h5' });
	css = css.replace('.card h4 {', '.card h3,  .card  h5 {');
	check('a selector list is written as it was given', !m.error && m.result.selectorList.selectors.length === 2 && m.result.selectorList.text === '.card h3,  .card  h5', JSON.stringify(m).slice(0, 300));
	sameFiles('a selector list');
	m = await ws.rpc('CSS.setRuleSelector', { styleSheetId: ids.css, range: m.result.selectorList.range, selector: '.card h3' });
	css = css.replace('.card h3,  .card  h5 {', '.card h3 {');
	sameFiles('a selector, back');
	// a new rule at the end of the file
	const endOf = (t) => rangeOf(t, t.length, t.length);
	m = await ws.rpc('CSS.addRule', { styleSheetId: ids.css, ruleText: '.fresh {\n\tcolor: red;\n}', location: endOf(css) });
	css = css + '\n.fresh {\n\tcolor: red;\n}\n';
	check('addRule at the end of a file: the rule comes back with its ranges', !m.error && m.result.rule.selectorList.text === '.fresh' && m.result.rule.styleSheetId === ids.css && m.result.rule.origin === 'regular', JSON.stringify(m).slice(0, 300));
	sameFiles('a new rule');
	verifyStyle(css, m.result.rule.style, 'the new rule');
	check('...its selector range is where it is', slice(css, m.result.rule.selectorList.range) === '.fresh');
	const styleSheetNow = await sheetText(ids.style);
	m = await ws.rpc('CSS.addRule', { styleSheetId: ids.style, ruleText: 'em {\n}', location: endOf(styleSheetNow) });
	html = html.replace('\n</style>', '\n\nem {\n}\n</style>');
	check('addRule in a <style> element', !m.error && m.result.rule.styleSheetId === ids.style && m.result.rule.selectorList.text === 'em', JSON.stringify(m).slice(0, 300));
	sameFiles('a new rule in a <style> element');
	// the whole text
	before = ws.events.length;
	const whole = 'h1 { color: #123456; }\n.card p { color: green; }\n';
	m = await ws.rpc('CSS.setStyleSheetText', { styleSheetId: ids.css, text: whole });
	const cssBeforeWhole = css;
	css = whole;
	check('setStyleSheetText: the file is the text', !m.error, JSON.stringify(m));
	sameFiles('the whole text of a file');
	check('...and getStyleSheetText gives it', (await sheetText(ids.css)) === whole);
	m = await ws.rpc('CSS.setStyleSheetText', { styleSheetId: ids.css, text: css0 });
	css = css0;
	sameFiles('the whole text, back');
	m = await ws.rpc('CSS.setStyleSheetText', { styleSheetId: ids.style, text: styleText0 });
	html = html0;
	check('setStyleSheetText on a <style> element', !m.error, JSON.stringify(m));
	sameFiles('everything as at the start');
	m = await ws.rpc('CSS.createStyleSheet', { frameId: ctx.target });
	check('createStyleSheet answers with a sheet of the page the new rules can go to', !m.error && [ids.css, ids.style].includes(m.result.styleSheetId), JSON.stringify(m));

	// 6. Several edits in one call are one step of the editor's undo.
	rule = await ruleNow(N.note, '.card p');
	const rule2 = await ruleNow(N.title, 'h1, h2');
	const body = await ruleNow(N.body, 'body');
	m = await setTexts([
		{ styleSheetId: rule.style.styleSheetId, range: rule.style.range, text: rule.style.cssText.replace('green', 'purple') },
		{ styleSheetId: body.style.styleSheetId, range: body.style.range, text: body.style.cssText.replace('12px', '20px') },
		{ styleSheetId: 'inline:' + N.title.nodeId, range: { startLine: 0, startColumn: 0, endLine: 0, endColumn: 30 }, text: 'letter-spacing: 9px; margin: 0' },
	]);
	const cssBeforeMulti = css, htmlBeforeMulti = html;
	css = css.replace('green', 'purple').replace('12px', '20px');
	html = html.replace('letter-spacing: 1px', 'letter-spacing: 9px');
	check('three edits in one call (two rules of one file and an attribute of the page)', !m.error && m.result.styles.length === 3, JSON.stringify(m).slice(0, 300));
	sameFiles('three edits at once');
	verifyStyle(css, m.result.styles[0], 'the first of three');
	verifyStyle(css, m.result.styles[1], 'the second of three');
	before = ws.events.length;
	let r = await editor({ cmd: 'undo' });
	check('the editor\'s undo reverts all three at once', r.done === true, JSON.stringify(r).slice(0, 100));
	css = cssBeforeMulti; html = htmlBeforeMulti;
	sameFiles('undo of three edits');
	ev = await ws.waitEvent('CSS.styleSheetChanged', 3000, before);
	check('an undo in the editor: styleSheetChanged reaches the client', ev?.params?.styleSheetId === ids.css, JSON.stringify(ev));
	ev = await ws.waitEvent('DOM.attributeModified', 3000, before);
	check('...and the attribute that changed back', ev?.params?.nodeId === N.title.nodeId && ev.params.value === 'letter-spacing: 1px; margin: 0', JSON.stringify(ev));
	check('...with no documentUpdated: the client\'s place in the tree is kept', !events(before, 'DOM.documentUpdated').length);
	res = await matched(N.note);
	check('...and the matched styles are the old ones again', props(ruleBy(res, '.card p').style).join() === 'color:green');
	await editor({ cmd: 'click', selector: '#sword .note' });
	rows = (await editor({ cmd: 'styles' })).rows;
	check('...and the editor\'s Styles pane shows them', rows.some((r) => r.startsWith('.card p | color: green')), JSON.stringify(rows));
	before = ws.events.length;
	r = await editor({ cmd: 'redo' });
	css = css.replace('green', 'purple').replace('12px', '20px'); html = html.replace('letter-spacing: 1px', 'letter-spacing: 9px');
	sameFiles('redo of three edits');
	ev = await ws.waitEvent('CSS.styleSheetChanged', 3000, before);
	check('a redo in the editor reaches the client too', !!ev);
	await editor({ cmd: 'undo' });
	css = cssBeforeMulti; html = htmlBeforeMulti;
	sameFiles('undone again');

	// 7. Edits made in the editor.
	await editor({ cmd: 'click', selector: '#sword .note' });
	before = ws.events.length;
	r = await editor({ cmd: 'style_edit', op: 'set_value', selector: '.card p', property: 'color', value: 'orange' });
	css = css.replace('color: green;', 'color: orange;');
	check('an edit in the editor\'s own Styles pane', r.done === true, JSON.stringify(r).slice(0, 200));
	sameFiles('an edit in the Styles pane');
	ev = await ws.waitEvent('CSS.styleSheetChanged', 3000, before);
	check('...reaches the client as styleSheetChanged', ev?.params?.styleSheetId === ids.css);
	res = await matched(N.note);
	check('...and the client reads the new value', props(ruleBy(res, '.card p').style).join() === 'color:orange');
	r = await editor({ cmd: 'undo' });
	css = css.replace('color: orange;', 'color: green;');
	sameFiles('undo of the Styles pane edit');
	before = ws.events.length;
	r = await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css.replace('padding: 12px;', 'padding: 3px;') });
	css = css.replace('padding: 12px;', 'padding: 3px;');
	ev = await ws.waitEvent('CSS.styleSheetChanged', 3000, before);
	check('the file\'s text set the way undo and the designer set it reaches the client', ev?.params?.styleSheetId === ids.css && (await sheetText(ids.css)) === css);
	await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0 });
	css = css0;
	sameFiles('the file back');
	before = ws.events.length;
	await editor({ cmd: 'source_replace', from: 'letter-spacing: 1px', to: 'letter-spacing: 4px' });
	html = html.replace('letter-spacing: 1px', 'letter-spacing: 4px');
	ev = await ws.waitEvent('DOM.attributeModified', 4000, before);
	check('typing in the Source view changes an attribute: the client is told, not sent a new document', ev?.params?.nodeId === N.title.nodeId && ev.params.value === 'letter-spacing: 4px; margin: 0' && !events(before, 'DOM.documentUpdated').length, JSON.stringify(events(before).map((e) => e.method)));
	res = await matched(N.title);
	check('...and the inline style reads the typed text', res.inlineStyle.cssText === 'letter-spacing: 4px; margin: 0');
	await editor({ cmd: 'source_replace', from: 'letter-spacing: 4px', to: 'letter-spacing: 1px' });
	html = html0;
	// a source change that adds a sheet and one that takes it away
	before = ws.events.length;
	await editor({ cmd: 'set_file', path: 'res://' + HTML_FILE, text: html0.replace('<link rel="stylesheet" href="styled.css">\n', '') });
	ev = await ws.waitEvent('CSS.styleSheetRemoved', 3000, before);
	check('a <link> taken out of the page: styleSheetRemoved with the file\'s id', ev?.params?.styleSheetId === ids.css, JSON.stringify(events(before).map((e) => e.method)));
	check('...and the <link> leaves the tree the client has (DOM.childNodeRemoved, not a new document)', !!(await ws.waitEvent('DOM.childNodeRemoved', 3000, before)) && !events(before, 'DOM.documentUpdated').length, JSON.stringify(events(before).map((e) => e.method)));
	root = await documentTree(ws); N = nodes();
	before = ws.events.length;
	await editor({ cmd: 'set_file', path: 'res://' + HTML_FILE, text: html0 });
	ev = await ws.waitEvent('CSS.styleSheetAdded', 3000, before);
	check('the <link> put back: styleSheetAdded, with the same id as before', ev?.params?.header?.styleSheetId === ids.css, JSON.stringify(ev)?.slice(0, 300));
	root = await documentTree(ws); N = nodes();
	before = ws.events.length;
	await editor({ cmd: 'set_file', path: 'res://' + HTML_FILE, text: html0.replace('.note { color: #8a3b00;', '.note { color: #ff0000;') });
	ev = await ws.waitEvent('CSS.styleSheetChanged', 3000, before);
	check('a change in a <style> element reaches the client as styleSheetChanged', ev?.params?.styleSheetId === ids.style && (await sheetText(ids.style)).includes('#ff0000'), JSON.stringify(ev));
	await editor({ cmd: 'set_file', path: 'res://' + HTML_FILE, text: html0 });
	html = html0;
	sameFiles('back at the start');

	// ---- Hostile input: refused with a protocol error, the files untouched ----
	root = await documentTree(ws); N = nodes();
	rule = await ruleNow(N.note, '.card p');
	const good = { styleSheetId: ids.css, range: rule.style.range, text: ' /* x */ color: red; ' };
	const refused = async (name, method, params, code = -32000) => {
		const x = await ws.rpc(method, params);
		const f = files();
		check(`${name}: error ${code} and no file changed`, x.error?.code === code && f.css === css0 && f.html === html0, JSON.stringify(x).slice(0, 220) + (f.css !== css0 ? ' CSS CHANGED' : '') + (f.html !== html0 ? ' HTML CHANGED' : ''));
		return x;
	};
	const R = (sl, sc, el, ec) => ({ startLine: sl, startColumn: sc, endLine: el, endColumn: ec });
	const rg = rule.style.range;
	await refused('a range that starts one column late', 'CSS.setStyleTexts', { edits: [{ ...good, range: { ...rg, startColumn: rg.startColumn + 1 } }] });
	await refused('a range that ends one column early', 'CSS.setStyleTexts', { edits: [{ ...good, range: { ...rg, endColumn: rg.endColumn - 1 } }] });
	await refused('a range on another line', 'CSS.setStyleTexts', { edits: [{ ...good, range: R(rg.startLine + 1, rg.startColumn, rg.endLine + 1, rg.endColumn) }] });
	await refused('a range past the end of the sheet', 'CSS.setStyleTexts', { edits: [{ ...good, range: R(0, 0, 99999, 0) }] });
	await refused('a range past the end of its line', 'CSS.setStyleTexts', { edits: [{ ...good, range: R(4, 9, 4, 99999) }] });
	await refused('a range that ends before it starts', 'CSS.setStyleTexts', { edits: [{ ...good, range: R(4, 20, 4, 10) }] });
	await refused('a range in the middle of a surrogate pair', 'CSS.setStyleTexts', { edits: [{ ...good, range: R(4, 14, 4, 33) }] });
	await refused('a range that is the whole sheet', 'CSS.setStyleTexts', { edits: [{ ...good, range: rangeOf(css0, 0, css0.length) }] });
	await refused('a range that is the rule with its selector and braces', 'CSS.setStyleTexts', { edits: [{ ...good, range: rangeOf(css0, css0.indexOf('.card p'), css0.indexOf('.card p') + '.card p { /* \u{1F600} */ color: green; }'.length) }] });
	await refused('an empty range where no style is', 'CSS.setStyleTexts', { edits: [{ ...good, range: R(0, 0, 0, 0) }] });
	for (const bad of [-1, 1.5, 'a', null, 1e30, NaN, true, {}, [], 2 ** 53]) await refused(`a range with startLine ${JSON.stringify(bad)}`, 'CSS.setStyleTexts', { edits: [{ ...good, range: { ...rg, startLine: bad } }] }, -32602);
	await refused('a range with a missing field', 'CSS.setStyleTexts', { edits: [{ ...good, range: { startLine: 4, startColumn: 9, endLine: 4 } }] }, -32602);
	for (const bad of [undefined, 5, 'x', null, [], true]) await refused(`a range that is ${JSON.stringify(bad)}`, 'CSS.setStyleTexts', { edits: [{ ...good, range: bad }] }, -32602);
	await refused('a text that is a number', 'CSS.setStyleTexts', { edits: [{ ...good, text: 5 }] }, -32602);
	await refused('a text that is missing', 'CSS.setStyleTexts', { edits: [{ styleSheetId: ids.css, range: rg }] }, -32602);
	await refused('edits that is not an array', 'CSS.setStyleTexts', { edits: 'x' }, -32602);
	await refused('edits missing', 'CSS.setStyleTexts', {}, -32602);
	await refused('an edit that is not an object', 'CSS.setStyleTexts', { edits: [5] }, -32602);
	await refused('a styleSheetId that is a number', 'CSS.setStyleTexts', { edits: [{ ...good, styleSheetId: 1 }] }, -32602);
	await refused('an unknown styleSheetId', 'CSS.setStyleTexts', { edits: [{ ...good, styleSheetId: '4242' }] });
	await refused('an inline id of a node that does not exist', 'CSS.setStyleTexts', { edits: [{ ...good, styleSheetId: 'inline:99999999' }] });
	await refused('an inline id of a text node', 'CSS.setStyleTexts', { edits: [{ ...good, styleSheetId: 'inline:' + N.title.children[0].nodeId }] });
	for (const id of ['inline:', 'inline:abc', 'inline:-1', 'inline:1e3', 'inline:0', 'inline:9999999999999999999', 'inline:1:2']) await refused(`the id "${id}"`, 'CSS.setStyleTexts', { edits: [{ ...good, styleSheetId: id }] });
	await refused('the user agent sheet is refused', 'CSS.setStyleTexts', { edits: [{ styleSheetId: ids.ua, range: R(0, 0, 0, 0), text: 'x' }] });
	await refused('the user agent sheet\'s text cannot be set', 'CSS.setStyleSheetText', { styleSheetId: ids.ua, text: 'x' });
	await refused('a rule cannot be added to the user agent sheet', 'CSS.addRule', { styleSheetId: ids.ua, ruleText: 'a {}', location: R(0, 0, 0, 0) });
	x = await ws.rpc('CSS.setStyleTexts', { edits: [{ styleSheetId: ids.ua, range: R(0, 0, 0, 0), text: 'x' }] });
	check('...with a message that says so', /user agent/i.test(x.error?.message), x.error?.message);
	await refused('two edits of the same style', 'CSS.setStyleTexts', { edits: [good, good] });
	await refused('65 edits', 'CSS.setStyleTexts', { edits: Array.from({ length: 65 }, () => good) }, -32602);
	await refused('an edit that closes the block (injects a rule)', 'CSS.setStyleTexts', { edits: [{ ...good, text: ' color: red; } body { display: none; ' }] });
	await refused('an edit that opens a block it does not close', 'CSS.setStyleTexts', { edits: [{ ...good, text: ' color: red; a { ' }] });
	await refused('an edit with an unterminated comment', 'CSS.setStyleTexts', { edits: [{ ...good, text: ' color: red; /* ' }] });
	await refused('an edit with an unterminated string', 'CSS.setStyleTexts', { edits: [{ ...good, text: ' content: "x; ' }] });
	await refused('an edit with an unbalanced parenthesis', 'CSS.setStyleTexts', { edits: [{ ...good, text: ' width: calc(1px; ' }] });
	// A backslash that ends the text escapes whatever the file has next: the `}` or `;` that ends the block (stage 3 closed this hole).
	await refused('an edit that ends in a lone backslash (it would escape the closing brace)', 'CSS.setStyleTexts', { edits: [{ ...good, text: 'color: red\\' }] });
	await refused('...with a space and a semicolon before it', 'CSS.setStyleTexts', { edits: [{ ...good, text: ' color: red; margin: 0\\' }] });
	await refused('an edit that is one backslash', 'CSS.setStyleTexts', { edits: [{ ...good, text: '\\' }] });
	await refused('an edit that ends in three backslashes (the last is unpaired)', 'CSS.setStyleTexts', { edits: [{ ...good, text: 'color: red\\\\\\' }] });
	await refused('an edit with a backslash before a line break outside a string', 'CSS.setStyleTexts', { edits: [{ ...good, text: 'color: red\\\n; ' }] });
	await refused('an edit with a backslash and a carriage return', 'CSS.setStyleTexts', { edits: [{ ...good, text: 'color: red\\\r' }] });
	await refused('an edit with a string that ends in a lone backslash', 'CSS.setStyleTexts', { edits: [{ ...good, text: 'content: "a\\' }] });
	await refused('an edit with an unterminated string that ends in a backslash and a quote', 'CSS.setStyleTexts', { edits: [{ ...good, text: 'content: "a\\"' }] });
	await refused('an edit in a <style> element that ends in a lone backslash', 'CSS.setStyleTexts', { edits: [{ styleSheetId: ids.style, range: (await matched(N.note)).matchedCSSRules.map((r) => r.rule).find((r) => r.styleSheetId === ids.style).style.range, text: 'color: red\\' }] });
	await refused('an inline style that ends in a lone backslash', 'CSS.setStyleTexts', { edits: [{ styleSheetId: 'inline:' + N.title.nodeId, range: R(0, 0, 0, 30), text: 'letter-spacing: 2px\\' }] });
	await refused('a selector that ends in a lone backslash', 'CSS.setRuleSelector', { styleSheetId: ids.css, range: (await ruleNow(N.note, '.card p')).selectorList.range, selector: '.card p\\' });
	await refused('a rule text that ends in a lone backslash', 'CSS.addRule', { styleSheetId: ids.css, ruleText: 'a { color: red }\\', location: endOf(css0) });
	await refused('a rule text with a lone backslash before its closing brace', 'CSS.addRule', { styleSheetId: ids.css, ruleText: 'a { color: red\\}', location: endOf(css0) });
	// What stays valid: an escaped backslash, an escaped space, an escape in a string, a line continued in a string (CR LF too).
	for (const [name, text, want] of [
		['an escaped backslash at the end', 'content: "x"; font-family: a\\\\', 'font-family: a\\\\'],
		['an escape before a space', ' color: red\\ ; ', 'color: red\\ ;'],
		['an escaped quote in a string', ' content: "a\\"b"; ', 'content: "a\\"b";'],
		['a string continued over a line break', ' content: "a\\\nb"; ', 'content: "a\\\nb";'],
		['a string continued over CR LF', ' content: "a\\\r\nb"; ', 'content: "a\\\r\nb";'],
	]) {
		x = await ws.rpc('CSS.setStyleTexts', { edits: [{ ...good, text }] });
		check(`${name} is accepted and written as given`, !x.error && read(CSS_FILE).includes(want), JSON.stringify(x).slice(0, 200));
		await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0 });
	}
	// The same text in a <style> element may not end the element, in a rule or a selector either.
	{
		const sr = (await matched(N.note)).matchedCSSRules.map((r) => r.rule).find((r) => r.styleSheetId === ids.style);
		await refused('a <style> rule edit that ends the element', 'CSS.setStyleTexts', { edits: [{ styleSheetId: ids.style, range: sr.style.range, text: ' color: red </style><b onclick=x> ' }] });
		await refused('a <style> selector edit that ends the element', 'CSS.setRuleSelector', { styleSheetId: ids.style, range: sr.selectorList.range, selector: '.a</STYLE ><b>' });
	}
	// New text joined to what is already in the file: a `/` left before the `*` of a new rule would open a comment that swallows the rest.
	await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0 + '/\n' });
	{
		const withSlash = css0 + '/\n';
		x = await ws.rpc('CSS.addRule', { styleSheetId: ids.css, ruleText: '*{ margin: 0 }', location: rangeOf(withSlash, withSlash.length - 1, withSlash.length - 1) });
		check('a rule starting with * added right after a lone slash would open a comment: refused, file untouched', x.error?.code === -32000 && read(CSS_FILE) === withSlash, JSON.stringify(x).slice(0, 200) + ' ' + JSON.stringify(read(CSS_FILE).slice(-40)));
	}
	await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0 + '\\' });
	{
		const withBackslash = css0 + '\\';
		x = await ws.rpc('CSS.addRule', { styleSheetId: ids.css, ruleText: 'a { color: red }', location: endOf(withBackslash) });
		check('a rule added right after a lone backslash would be escaped by it: refused, file untouched', x.error?.code === -32000 && read(CSS_FILE) === withBackslash, JSON.stringify(x).slice(0, 200));
	}
	await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0 });
	check('(the stylesheet is back for what follows)', read(CSS_FILE) === css0);
	// A NUL cannot live in the engine's strings: the JSON parser drops it, so the edit is the text without it. Either way the file never holds one.
	x = await ws.rpc('CSS.setStyleTexts', { edits: [{ ...good, text: ' color: red;\u0000 ' }] });
	check('an edit with a NUL: refused, or written without it', (x.error ? true : !read(CSS_FILE).includes('\u0000')) && !read(CSS_FILE).includes('\u0000'), JSON.stringify(x).slice(0, 200));
	await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0 });
	await refused('an edit whose text is 300000 characters', 'CSS.setStyleTexts', { edits: [{ ...good, text: ' x: ' + 'a'.repeat(300000) + '; ' }] });
	await refused('a sheet text of 600000 characters', 'CSS.setStyleSheetText', { styleSheetId: ids.css, text: 'a {}'.repeat(150000) });
	await refused('a <style> text that ends the element', 'CSS.setStyleSheetText', { styleSheetId: ids.style, text: 'a { color: red }</style><script>x</script><style>' });
	await refused('a <style> text that ends the element in capitals', 'CSS.setStyleSheetText', { styleSheetId: ids.style, text: 'a { color: red }</STYLE >' });
	await refused('a rule added to a <style> that ends the element', 'CSS.addRule', { styleSheetId: ids.style, ruleText: 'a { color: red }</style>', location: endOf(styleText0) });
	await refused('a text for setStyleSheetText that is not a string', 'CSS.setStyleSheetText', { styleSheetId: ids.css, text: 7 }, -32602);
	await refused('setStyleSheetText of an inline style', 'CSS.setStyleSheetText', { styleSheetId: 'inline:' + N.title.nodeId, text: 'x' });
	await refused('a rule inside another rule', 'CSS.addRule', { styleSheetId: ids.css, ruleText: 'a {}', location: R(4, 12, 4, 12) });
	await refused('a rule text of two rules', 'CSS.addRule', { styleSheetId: ids.css, ruleText: 'a {} b {}', location: endOf(css0) });
	await refused('a rule text that is an at-rule', 'CSS.addRule', { styleSheetId: ids.css, ruleText: '@media print { a {} }', location: endOf(css0) });
	await refused('a rule text that is not a rule', 'CSS.addRule', { styleSheetId: ids.css, ruleText: 'color: red;', location: endOf(css0) });
	await refused('an empty rule text', 'CSS.addRule', { styleSheetId: ids.css, ruleText: '  ', location: endOf(css0) });
	await refused('a rule text with an unclosed brace', 'CSS.addRule', { styleSheetId: ids.css, ruleText: 'a {', location: endOf(css0) });
	await refused('a rule at a location outside the sheet', 'CSS.addRule', { styleSheetId: ids.css, ruleText: 'a {}', location: R(999, 0, 999, 0) });
	await refused('a rule with a location that is not a range', 'CSS.addRule', { styleSheetId: ids.css, ruleText: 'a {}', location: 'end' }, -32602);
	await refused('addRule without a rule text', 'CSS.addRule', { styleSheetId: ids.css, location: endOf(css0) }, -32602);
	const selRange = ruleBy(await matched(N.note), '.card p').selectorList.range;
	await refused('a selector with a brace', 'CSS.setRuleSelector', { styleSheetId: ids.css, range: selRange, selector: 'a { color: red } b' });
	await refused('a selector with a semicolon', 'CSS.setRuleSelector', { styleSheetId: ids.css, range: selRange, selector: 'a; b' });
	await refused('an empty selector', 'CSS.setRuleSelector', { styleSheetId: ids.css, range: selRange, selector: '   ' });
	await refused('a selector that does not parse', 'CSS.setRuleSelector', { styleSheetId: ids.css, range: selRange, selector: 'a >> >>' });
	await refused('a selector of 5000 characters', 'CSS.setRuleSelector', { styleSheetId: ids.css, range: selRange, selector: 'a'.repeat(5000) });
	await refused('a selector range that is the style\'s', 'CSS.setRuleSelector', { styleSheetId: ids.css, range: rule.style.range, selector: 'a' });
	await refused('a stale selector range', 'CSS.setRuleSelector', { styleSheetId: ids.css, range: { ...selRange, endColumn: selRange.endColumn + 1 }, selector: 'a' });
	await refused('a selector that is a number', 'CSS.setRuleSelector', { styleSheetId: ids.css, range: selRange, selector: 5 }, -32602);
	await refused('setRuleSelector of an inline style', 'CSS.setRuleSelector', { styleSheetId: 'inline:' + N.title.nodeId, range: selRange, selector: 'a' });
	await refused('setKeyframeKey on the selector of a style rule', 'CSS.setKeyframeKey', { styleSheetId: ids.css, range: selRange, keyText: '10%' });
	for (const method of ['CSS.setContainerQueryText', 'CSS.setSupportsText', 'CSS.setScopeText']) await refused(method, method, { styleSheetId: ids.css, range: selRange, text: 'x' });
	// A stale range: the file changed under the client.
	before = ws.events.length;
	await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0.replace('.card p { /* \u{1F600} */ color: green; }', '.card p { color: green; }') });
	const staleCss = css0.replace('.card p { /* \u{1F600} */ color: green; }', '.card p { color: green; }');
	x = await ws.rpc('CSS.setStyleTexts', { edits: [good] });
	check('a range from before the file changed (stale) is refused, and the file is as the editor made it', x.error?.code === -32000 && /changed|outside/.test(x.error.message) && read(CSS_FILE) === staleCss, JSON.stringify(x).slice(0, 250));
	await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0.replace('.card p { /* \u{1F600} */ color: green; }', '.card p { /* \u{1F600} */ color: green;  }') });
	x = await ws.rpc('CSS.setStyleTexts', { edits: [good] });
	check('a range that is inside the text but is not the style any more is refused too', x.error?.code === -32000 && /changed/.test(x.error.message) && read(CSS_FILE).includes('green;  }'), JSON.stringify(x).slice(0, 250));
	await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0 });
	check('(the file is back for what follows)', read(CSS_FILE) === css0);
	// An id of an element that is gone (the tree changed under the client).
	const gone = N.footer.nodeId;
	await editor({ cmd: 'set_file', path: 'res://' + HTML_FILE, text: html0.replace('<p id="footer">2 items</p>', '') });
	x = await ws.rpc('CSS.setStyleTexts', { edits: [{ styleSheetId: 'inline:' + gone, range: R(0, 0, 0, 0), text: 'color: red;' }] });
	check('an inline id of an element that has left the page is refused, the page untouched', x.error?.code === -32000 && read(HTML_FILE) === html0.replace('<p id="footer">2 items</p>', ''), JSON.stringify(x).slice(0, 250));
	x = await ws.rpc('CSS.getMatchedStylesForNode', { nodeId: gone });
	check('...and its styles cannot be read', x.error?.code === -32000, JSON.stringify(x).slice(0, 200));
	await editor({ cmd: 'set_file', path: 'res://' + HTML_FILE, text: html0 });
	root = await documentTree(ws); N = nodes();
	// the listener is alive and the editor too
	const w3 = await open();
	const v = await w3.rpc('Browser.getVersion', {});
	const stNow = (await editor({ cmd: 'state' })).state;
	check('the listener and the editor are still up after all of it', !!v.result?.product && stNow.devtools.listening === true);
	check('the methods the frontend asked for that are not built are listed by the editor', Array.isArray(stNow.devtools.unknown_methods), JSON.stringify(stNow.devtools.unknown_methods));
	w3.end();

	// ---- CSS.disable ----
	await ws.rpc('CSS.disable', {});
	before = ws.events.length;
	await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0.replace('padding: 12px;', 'padding: 5px;') });
	await sleep(700);
	check('after CSS.disable no sheet events are sent', !events(before).some((e) => e.method.startsWith('CSS.')), cdpEvents(before));
	await editor({ cmd: 'set_file', path: 'res://' + CSS_FILE, text: css0 });
	ws2.end();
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
