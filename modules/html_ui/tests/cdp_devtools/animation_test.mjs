// Animations in the UI main screen's DevTools listener (modules/html_ui/editor/cdp, board task 431), by the raw client of cdp_client.mjs
// against a windowed editor with animations.html open: the Animation domain (the animations announced as they begin and end, the panel's
// playback rate, pause and seek, and timing edits written into the style sheet that declares them as one step of the editor's undo), the
// @keyframes rules of an element in the CSS domain with their keys and declarations editable, and the animated styles of an element.
// The project's files are read from CDP_TEST_PROJECT.
//   node animation_test.mjs <CDP_TEST_DIR>
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, open, find, attr, documentTree, alive } from './cdp_client.mjs';

const PROJECT = process.env.CDP_TEST_PROJECT;
const read = (f) => fs.readFileSync(path.join(PROJECT, f), 'utf8');

async function main() {
	const ready = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8'));
	ctx.port = ready.port;
	ctx.target = JSON.parse((await get('/json/list')).body)[0].id;
	const CSS = 'animations.css', HTML = 'animations.html';
	const css0 = read(CSS), html0 = read(HTML);

	const ws = await open();
	await ws.rpc('DOM.enable', {});
	await ws.rpc('CSS.enable', {});
	const root = await documentTree(ws);
	const N = {};
	for (const id of ['pulse', 'hov', 'grow', 'multi']) N[id] = find(root, (n) => attr(n, 'id') === id);
	check('the fixture has its elements', Object.values(N).every((n) => n?.nodeId > 0), JSON.stringify(Object.keys(N)));

	// 1. Enable: every animation the page has is announced, created then started, and what the panel draws is in the object.
	const started = () => ws.events.filter((m) => m.method === 'Animation.animationStarted').map((m) => m.params.animation);
	const created = () => ws.events.filter((m) => m.method === 'Animation.animationCreated').map((m) => m.params.id);
	const canceled = () => ws.events.filter((m) => m.method === 'Animation.animationCanceled').map((m) => m.params.id);
	let r = await ws.rpc('Animation.enable', {});
	check('Animation.enable answers', !r.error, JSON.stringify(r));
	await ws.until(() => started().length >= 4, 5000);
	let anims = started();
	check('the four animations of the page are announced (pulse, grow, and the two of multi)', anims.length === 4, JSON.stringify(anims.map((a) => [a.name, a.type])));
	check('...each created before it started', anims.every((a) => created().includes(a.id)));
	const pulse = anims.find((a) => a.name === 'pulse' && a.source.backendNodeId === N.pulse.nodeId);
	check('pulse is a CSSAnimation of the pulse element', pulse?.type === 'CSSAnimation' && pulse.source.backendNodeId === N.pulse.nodeId, JSON.stringify(pulse));
	check('its timing is the style sheet\'s: 2 s, no delay, forever (no iterations in the object), and the ease-in-out is on its keyframes, as the browser has it', pulse?.source.duration === 2000 && pulse.source.delay === 0 && !('iterations' in pulse.source) && pulse.source.keyframesRule.keyframes.every((k) => k.easing === 'ease-in-out'), JSON.stringify(pulse?.source));
	check('its keyframes rule is pulse with the three offsets the sheet writes', pulse?.source.keyframesRule?.name === 'pulse' && pulse.source.keyframesRule.keyframes.map((k) => k.offset).join() === '0%,50%,100%', JSON.stringify(pulse?.source.keyframesRule));
	check('it is running, with a playback rate of 1', pulse?.playState === 'running' && pulse.playbackRate === 1 && pulse.pausedState === false, JSON.stringify(pulse));
	const grow = anims.find((a) => a.name === 'grow' && a.source.backendNodeId === N.grow.nodeId);
	check('grow reads its longhands: 3 s, alternate', grow?.source.duration === 3000 && grow.source.direction === 'alternate', JSON.stringify(grow?.source));
	const multi = anims.filter((a) => a.source.backendNodeId === N.multi.nodeId);
	check('multi has two, one for each name of its list', multi.length === 2 && multi.map((a) => a.name).sort().join() === 'grow,pulse', JSON.stringify(multi.map((a) => a.name)));
	check('the ids differ', new Set(anims.map((a) => a.id)).size === 4);

	// 2. The panel's controls.
	r = await ws.rpc('Animation.getPlaybackRate', {});
	check('the playback rate is 1 to begin with', r.result?.playbackRate === 1, JSON.stringify(r));
	r = await ws.rpc('Animation.setPlaybackRate', { playbackRate: 0.1 });
	check('setPlaybackRate 0.1 answers', !r.error, JSON.stringify(r));
	r = await ws.rpc('Animation.getPlaybackRate', {});
	check('...and getPlaybackRate reads it back', r.result?.playbackRate === 0.1, JSON.stringify(r));
	const time = async (a) => (await ws.rpc('Animation.getCurrentTime', { id: a.id })).result?.currentTime;
	let t0 = await time(grow);
	await sleep(1000);
	let t1 = await time(grow);
	check('at a tenth of the speed one second of the wall clock is about 100 ms of the animation', t1 - t0 > 40 && t1 - t0 < 220, `${t0} -> ${t1}`);
	r = await ws.rpc('Animation.setPlaybackRate', { playbackRate: 1 });
	t0 = await time(grow);
	await sleep(500);
	t1 = await time(grow);
	check('at the speed of 1 it follows the clock again (about 500 ms in 500 ms)', t1 - t0 > 300 && t1 - t0 < 900, `${t0} -> ${t1}`);
	for (const bad of [-1, 1e9, 'fast', null]) {
		r = await ws.rpc('Animation.setPlaybackRate', { playbackRate: bad });
		check(`setPlaybackRate ${JSON.stringify(bad)} is refused`, !!r.error, JSON.stringify(r));
	}
	r = await ws.rpc('Animation.setPaused', { animations: [grow.id], paused: true });
	check('setPaused true answers', !r.error, JSON.stringify(r));
	await sleep(300);
	t0 = await time(grow);
	await sleep(500);
	t1 = await time(grow);
	check('a paused animation stands still', t0 === t1, `${t0} -> ${t1}`);
	r = await ws.rpc('Animation.seekAnimations', { animations: [grow.id], currentTime: 1234 });
	check('seekAnimations answers', !r.error, JSON.stringify(r));
	check('...and the current time is where it was put', (await time(grow)) === 1234, String(await time(grow)));
	r = await ws.rpc('Animation.setPaused', { animations: [grow.id], paused: false });
	await sleep(400);
	check('resumed, it moves on from there', (await time(grow)) > 1300);
	for (const [method, params] of [['Animation.setPaused', { animations: ['anim:99999'], paused: true }], ['Animation.seekAnimations', { animations: ['nope'], currentTime: 1 }], ['Animation.getCurrentTime', { id: 'anim:99999' }], ['Animation.setPaused', { animations: 'x', paused: true }], ['Animation.seekAnimations', { animations: [grow.id], currentTime: 'soon' }], ['Animation.resolveAnimation', { animationId: grow.id }]]) {
		r = await ws.rpc(method, params);
		check(`${method} ${JSON.stringify(params)} is an error`, !!r.error, JSON.stringify(r).slice(0, 160));
	}
	r = await ws.rpc('Animation.releaseAnimations', { animations: [grow.id] });
	check('releaseAnimations answers (nothing is held for a client)', !r.error, JSON.stringify(r));

	// 3. The @keyframes rules of an element, with source ranges, and their edits.
	const matched = async (n) => (await ws.rpc('CSS.getMatchedStylesForNode', { nodeId: n.nodeId })).result;
	let m = await matched(N.pulse);
	let rules = m.cssKeyframesRules;
	check('pulse\'s matched styles list the @keyframes rule it names', rules?.length === 1 && rules[0].animationName.text === 'pulse' && rules[0].keyframes.length === 3, JSON.stringify(rules).slice(0, 200));
	const lines = (t) => { const s = [0]; for (let i = 0; i < t.length; i++) if (t[i] === '\n') s.push(i + 1); return s; };
	const off = (t, line, col) => lines(t)[line] + col;
	const slice = (t, rg) => t.slice(off(t, rg.startLine, rg.startColumn), off(t, rg.endLine, rg.endColumn));
	const frames = rules[0].keyframes;
	check('each keyframe\'s key is the text of the sheet at its range', frames.every((f) => slice(css0, f.keyText.range) === f.keyText.text) && frames.map((f) => f.keyText.text).join() === '0%,50%,100%', JSON.stringify(frames.map((f) => f.keyText)));
	check('...and its style has the sheet\'s id and a range of the text between the braces', frames[1].style.styleSheetId === frames[1].styleSheetId && slice(css0, frames[1].style.range).trim() === 'opacity: .4;', JSON.stringify(frames[1].style.range));
	check('...with the declaration', frames[1].style.cssProperties.length === 1 && frames[1].style.cssProperties[0].name === 'opacity' && frames[1].style.cssProperties[0].value === '.4', JSON.stringify(frames[1].style.cssProperties));
	m = await matched(N.grow);
	check('grow\'s keyframes are in the page\'s <style> element (the later of two sheets is where a name is looked up first)', m.cssKeyframesRules?.length === 1 && m.cssKeyframesRules[0].animationName.text === 'grow' && m.cssKeyframesRules[0].keyframes.map((f) => f.keyText.text).join() === 'from,to', JSON.stringify(m.cssKeyframesRules).slice(0, 200));
	m = await matched(N.multi);
	check('multi lists both of its names', m.cssKeyframesRules?.length === 2, JSON.stringify(m.cssKeyframesRules?.map((x) => x.animationName.text)));
	m = await matched(N.hov);
	check('an element with no animation lists none', Array.isArray(m.cssKeyframesRules) && m.cssKeyframesRules.length === 0);

	let css = css0, html = html0;
	const files = () => ({ css: read(CSS), html: read(HTML) });
	const sameFiles = (name) => { const f = files(); check(`${name}: the CSS file is exactly what was expected`, f.css === css, diffText(f.css, css)); check(`${name}: the page is exactly what was expected`, f.html === html, diffText(f.html, html)); };
	const diffText = (a, b) => { let i = 0; while (i < a.length && a[i] === b[i]) i++; return `at ${i}: got ${JSON.stringify(a.slice(Math.max(0, i - 20), i + 60))} wanted ${JSON.stringify(b.slice(Math.max(0, i - 20), i + 60))}`; };

	// The key of a keyframe is changed in the text of the file.
	const mid = frames[1];
	let before = ws.events.length;
	r = await ws.rpc('CSS.setKeyframeKey', { styleSheetId: mid.styleSheetId, range: mid.keyText.range, keyText: '60%' });
	check('setKeyframeKey answers the new key with its range', !r.error && r.result.keyText.text === '60%' && slice(css0.replace('50% {', '60% {'), r.result.keyText.range) === '60%', JSON.stringify(r));
	css = css0.replace('50% { opacity: .4; }', '60% { opacity: .4; }');
	sameFiles('a keyframe key changed');
	for (const bad of ['150%', 'banana', '', '-5%', '10', '50% 60%', 'from, , to', '1e1%', '+5%']) {
		const n = await matched(N.pulse);
		const f = n.cssKeyframesRules[0].keyframes[1];
		r = await ws.rpc('CSS.setKeyframeKey', { styleSheetId: f.styleSheetId, range: f.keyText.range, keyText: bad });
		check(`the key ${JSON.stringify(bad)} is refused`, !!r.error, JSON.stringify(r).slice(0, 160));
	}
	sameFiles('after the refused keys');
	let n = await matched(N.pulse);
	let f = n.cssKeyframesRules[0].keyframes[0];
	r = await ws.rpc('CSS.setKeyframeKey', { styleSheetId: f.styleSheetId, range: { ...f.keyText.range, endColumn: f.keyText.range.endColumn + 2 }, keyText: '5%' });
	check('a range that is not a key of the sheet is refused', !!r.error, JSON.stringify(r).slice(0, 160));
	r = await ws.rpc('CSS.setKeyframeKey', { styleSheetId: 'inline:' + N.pulse.nodeId, range: f.keyText.range, keyText: '5%' });
	check('an inline style is no keyframes rule', !!r.error);
	r = await ws.rpc('CSS.setKeyframeKey', { styleSheetId: f.styleSheetId, range: f.keyText.range, keyText: '0%, 10%' });
	check('a list of keys is accepted', !r.error && r.result.keyText.text === '0%, 10%', JSON.stringify(r));
	css = css.replace('0% { opacity: 1; }', '0%, 10% { opacity: 1; }');
	sameFiles('a list of keys');
	r = await editor({ cmd: 'undo' });
	r = await editor({ cmd: 'undo' });
	css = css0;
	sameFiles('both key edits undone by the editor\'s undo');

	// A keyframe's declarations are edited with setStyleTexts on its style.
	n = await matched(N.pulse);
	f = n.cssKeyframesRules[0].keyframes[1];
	r = await ws.rpc('CSS.setStyleTexts', { edits: [{ styleSheetId: f.style.styleSheetId, range: f.style.range, text: ' opacity: .2; color: red; ' }] });
	check('setStyleTexts on a keyframe\'s style answers the style as it is now', !r.error && r.result.styles[0].cssProperties.map((p) => p.name).join() === 'opacity,color', JSON.stringify(r).slice(0, 240));
	css = css0.replace('50% { opacity: .4; }', '50% { opacity: .2; color: red; }');
	sameFiles('a keyframe\'s declarations changed');
	// A property switched off in the pane is a comment, and the style still lists it as switched off.
	n = await matched(N.pulse);
	f = n.cssKeyframesRules[0].keyframes[1];
	r = await ws.rpc('CSS.setStyleTexts', { edits: [{ styleSheetId: f.style.styleSheetId, range: f.style.range, text: ' opacity: .2; /* color: red; */ ' }] });
	check('a switched-off declaration is listed as disabled', !r.error && r.result.styles[0].cssProperties.some((p) => p.name === 'color' && p.disabled === true), JSON.stringify(r).slice(0, 300));
	r = await editor({ cmd: 'undo' });
	r = await editor({ cmd: 'undo' });
	css = css0;
	sameFiles('both declaration edits undone');
	n = await matched(N.grow);
	f = n.cssKeyframesRules[0].keyframes[0];
	r = await ws.rpc('CSS.setKeyframeKey', { styleSheetId: f.styleSheetId, range: f.keyText.range, keyText: '10%' });
	check('a keyframe key of a <style> element is edited in the page\'s text', !r.error && r.result.keyText.text === '10%', JSON.stringify(r));
	html = html0.replace('@keyframes grow { from {', '@keyframes grow { 10% {');
	sameFiles('a key in the page\'s <style>');
	r = await editor({ cmd: 'undo' });
	html = html0;
	sameFiles('...undone');

	// 4. The animated styles of an element: what the animation is doing to it now.
	r = await ws.rpc('CSS.getAnimatedStylesForNode', { nodeId: N.pulse.nodeId });
	const a0 = r.result?.animationStyles?.[0];
	check('getAnimatedStylesForNode lists the animation with the property it changes and its value now', a0?.name === 'pulse' && a0.style.cssProperties[0].name === 'opacity' && parseFloat(a0.style.cssProperties[0].value) >= 0.39 && parseFloat(a0.style.cssProperties[0].value) <= 1.01, JSON.stringify(r).slice(0, 300));
	r = await ws.rpc('CSS.getAnimatedStylesForNode', { nodeId: N.hov.nodeId });
	check('an element with nothing running has neither list', !r.error && !r.result.animationStyles && !r.result.transitionsStyle, JSON.stringify(r));

	// 5. A timing edit writes the style sheet.
	let first = ws.events.length;
	r = await ws.rpc('Animation.setTiming', { animationId: pulse.id, duration: 1500, delay: 250 });
	check('setTiming on a CSS animation answers', !r.error, JSON.stringify(r));
	css = css0.replace('animation: pulse 2s ease-in-out infinite;', 'animation: pulse 2s ease-in-out infinite;\n\tanimation-duration: 1500ms;\n\tanimation-delay: 250ms;');
	sameFiles('the timing of an animation a shorthand declares: the longhands go after it');
	await ws.until(() => ws.events.slice(first).some((e) => e.method === 'Animation.animationUpdated'), 6000);
	const upd = ws.events.slice(first).filter((e) => e.method === 'Animation.animationUpdated').map((e) => e.params.animation).find((a) => a.id === pulse.id);
	check('the page reads it again and the panel is told the animation changed: 1500 ms, a delay of 250 ms, the same id', upd?.source.duration === 1500 && upd.source.delay === 250 && upd.name === 'pulse', JSON.stringify(ws.events.slice(first).map((e) => e.method)));
	check('the client that asked is told the style sheet changed too (its Styles pane is not refreshed by the Animations panel)', ws.events.slice(first).some((e) => e.method === 'CSS.styleSheetChanged'), JSON.stringify(ws.events.slice(first).map((e) => e.method)));
	r = await editor({ cmd: 'undo' });
	check('one undo of the editor takes both longhands back out', r.done === true);
	css = css0;
	sameFiles('timing edit undone');

	first = ws.events.length;
	r = await ws.rpc('Animation.setTiming', { animationId: grow.id, duration: 4500, delay: 0 });
	// (the delay is the 0 it already is: it is not written)
	check('setTiming on animation-duration written as a longhand changes that value in place', !r.error, JSON.stringify(r));
	const gf = files();
	check('the duration is replaced where it is written, and nothing else changes', gf.html === html0.replace('animation-duration: 3s;', 'animation-duration: 4500ms;'), gf.html.split('\n').filter((l) => l.includes('#grow')).join('\n'));
	r = await editor({ cmd: 'undo' });
	html = html0;
	sameFiles('...undone');
	await sleep(500);

	r = await ws.rpc('Animation.setTiming', { animationId: multi[0].id, duration: 1000, delay: 0 });
	check('an element with a list of animations has no one duration to set: refused with the reason', !!r.error && /animations/.test(r.error.message), JSON.stringify(r));
	sameFiles('...and nothing written');
	for (const bad of [{ duration: -1, delay: 0 }, { duration: 'x', delay: 0 }, { duration: 100 }, { duration: 1e12, delay: 0 }]) {
		r = await ws.rpc('Animation.setTiming', { animationId: pulse.id, ...bad });
		check(`setTiming ${JSON.stringify(bad)} is refused`, !!r.error, JSON.stringify(r).slice(0, 160));
	}
	sameFiles('hostile timing writes nothing');

	// 6. A transition appears when a pseudo state is forced, and its timing is written like an animation's.
	first = ws.events.length;
	await ws.rpc('CSS.forcePseudoState', { nodeId: N.hov.nodeId, forcedPseudoClasses: ['hover'] });
	await ws.until(() => ws.events.slice(first).some((e) => e.method === 'Animation.animationStarted'), 5000);
	const tr = ws.events.slice(first).filter((e) => e.method === 'Animation.animationStarted').map((e) => e.params.animation).find((a) => a.type === 'CSSTransition');
	check('a hover transition is announced as a CSSTransition of the width, 400 ms', tr?.name === 'width' && tr.source.duration === 400 && tr.source.backendNodeId === N.hov.nodeId, JSON.stringify(tr));
	check('...with its two ends as the keyframes', tr?.source.keyframesRule.keyframes.map((k) => k.offset).join() === '0%,100%', JSON.stringify(tr?.source.keyframesRule));
	r = await ws.rpc('Animation.setTiming', { animationId: tr.id, duration: 900, delay: 100 });
	check('setTiming on a transition answers', !r.error, JSON.stringify(r));
	css = css0.replace('transition: width .4s;', 'transition: width .4s;\n\ttransition-duration: 900ms;\n\ttransition-delay: 100ms;');
	sameFiles('a transition\'s timing');
	r = await editor({ cmd: 'undo' });
	css = css0;
	sameFiles('...undone');
	await ws.rpc('CSS.forcePseudoState', { nodeId: N.hov.nodeId, forcedPseudoClasses: [] });

	// 7. Disable puts the clock back and stops the events.
	await ws.rpc('Animation.setPlaybackRate', { playbackRate: 0.25 });
	await ws.rpc('Animation.disable', {});
	r = await ws.rpc('Animation.getPlaybackRate', {});
	check('disable puts the playback rate back to 1', r.result?.playbackRate === 1, JSON.stringify(r));
	const quiet = ws.events.length;
	await editor({ cmd: 'file_text', from: 'animation-duration: 3s;', to: 'animation-duration: 2s;' });
	await sleep(800);
	check('a client that disabled the domain is told nothing more of the animations', !ws.events.slice(quiet).some((e) => e.method.startsWith('Animation.')), JSON.stringify(ws.events.slice(quiet).map((e) => e.method)));
	await editor({ cmd: 'file_text', from: 'animation-duration: 2s;', to: 'animation-duration: 3s;' });

	// 8. A second client that enables the domain is told of what is running, and the first leaving puts the clock back.
	const ws2 = await open();
	await ws2.rpc('Animation.enable', {});
	await ws2.until(() => ws2.events.filter((m) => m.method === 'Animation.animationStarted').length >= 4, 5000);
	check('a client that attaches late is announced every animation that runs', ws2.events.filter((m) => m.method === 'Animation.animationStarted').length >= 4);
	await ws2.rpc('Animation.setPlaybackRate', { playbackRate: 0.5 });
	ws.end();
	ws2.end();
	await sleep(800);
	const ws3 = await open();
	r = await ws3.rpc('Animation.getPlaybackRate', {});
	check('the last client leaving put the playback rate back to 1', r.result?.playbackRate === 1, JSON.stringify(r));
	await alive('the end of the animation test');
	ws3.end();
}

main().then(() => { console.log(`[CDP-TEST] SUMMARY ${stats.passes} passed, ${stats.failures} failed`); process.exit(stats.failures ? 1 : 0); }).catch((e) => { console.log('[CDP-TEST] FAIL crashed ' + (e && e.stack || e)); process.exit(1); });
