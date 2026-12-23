// The picture pane (board task 472, under 406): Page.startScreencast and its frames, the acknowledgement rule, Page.captureScreenshot, and the
// pointer and keys the pane sends back, against the UI screen's preview (pic.html) and the pages of a running game (a view under a scale, in a
// CanvasLayer, in a SubViewport). Pictures are decoded (image_decode.mjs) and their pixels read where the page's boxes are.
//   node screencast_test.mjs <CDP_TEST_DIR>
import fs from 'node:fs';
import path from 'node:path';
import { DIR, ctx, stats, check, sleep, editor, get, wsConnect, find, attr, documentTree } from './cdp_client.mjs';
import { decodeImage, jpegSize, pixel, near } from './image_decode.mjs';

let seq = 0;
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
async function attach(id) { const r = await wsConnect({ id }); if (!r.ws) throw new Error('no upgrade ' + r.status); for (const d of ['DOM', 'Page', 'Performance']) await r.ws.rpc(d + '.enable', {}); return r.ws; }
const frames = (ws, from = 0) => ws.events.slice(from).filter((e) => e.method === 'Page.screencastFrame');
const picture = (f) => Buffer.from(f.params.data, 'base64');
// A frame as pixels, with `k`: the pixels of the picture to a unit of the metadata (the view's own units, which every coordinate of the protocol is in).
const decodeFrame = (f) => { const img = decodeImage(picture(f)); img.k = img.width / f.params.metadata.deviceWidth; return img; };
const pv = (img, x, y) => pixel(img, x * img.k, y * img.k);
const ack = (ws, f) => ws.rpc('Page.screencastFrameAck', { sessionId: f.params.sessionId });
const metrics = async (ws) => Object.fromEntries((await ws.rpc('Performance.getMetrics', {})).result.metrics.map((m) => [m.name, m.value]));
// The next frame after `from` events, or null.
async function nextFrame(ws, from, ms = 6000) { await ws.until(() => frames(ws, from).length > 0, ms); return frames(ws, from)[0] || null; }
// A frame that shows the colour `want` at (x, y) of the picture (the page is drawn a moment after the input that changes it), acknowledging each.
async function frameWith(ws, from, x, y, want, tol = 6, ms = 6000) {
	const end = Date.now() + ms; let seen = from, last = null;
	while (Date.now() < end) {
		const f = await nextFrame(ws, seen, 1500);
		if (!f) continue;
		seen = ws.events.indexOf(f) + 1; last = f;
		const img = decodeFrame(f);
		if (matches(pv(img, x, y), want, tol)) return { f, img };
		await ack(ws, f);
	}
	return { f: last, img: last ? decodeFrame(last) : null };
}
// The centre of an element in the page's own units, from its box model.
async function centre(ws, id) {
	const nodeId = find(await documentTree(ws), (n) => attr(n, 'id') === id).nodeId;
	const q = (await ws.rpc('DOM.getBoxModel', { nodeId })).result.model.content;
	return { nodeId, x: (q[0] + q[4]) / 2, y: (q[1] + q[5]) / 2, left: q[0], top: q[1], right: q[4], bottom: q[5] };
}
const mouse = (ws, type, x, y, extra = {}) => ws.rpc('Input.emulateTouchFromMouseEvent', { type, x, y, button: type === 'mouseMoved' ? 'none' : 'left', clickCount: 1, ...extra });
const RED = [255, 0, 0], DARKGREEN = [0, 128, 0], BG = [244, 241, 234];
// The editor's preview tints the element under the pointer with its own highlight (and keeps the one a click selected), so the :hover and :active
// colours are read as what they are mostly, not as exact values.
const BLUE = (p) => p[2] > 180 && p[0] < 120 && p[1] < 140, GREEN = (p) => p[1] > 180 && p[0] < 120 && p[2] < 140, REDDISH = (p) => p[0] > 150 && p[0] > p[1] + 50 && p[0] > p[2] + 30 && p[2] < 170;
const matches = (p, want, tol) => (typeof want === 'function' ? want(p) : near(p, want, tol));

async function editorSection() {
	const before = await list();
	ctx.target = before[0].id;
	const ws = await attach(ctx.target);
	let m = await metrics(ws);
	await sleep(1200);
	const m2 = await metrics(ws);
	check('a page nobody asked a picture of has taken none', m.ScreencastSamples === 0 && m2.ScreencastSamples === 0 && m2.ScreencastFrames === 0, JSON.stringify(m2));
	check('the screencast commands are not "unknown" any more', !(await ws.rpc('Page.screencastFrameAck', { sessionId: 1 })).error);

	// Bad parameters.
	for (const [what, params] of [['an unknown format', { format: 'gif' }], ['a quality of 101', { quality: 101 }], ['a negative width', { maxWidth: -1 }], ['everyNthFrame 0', { everyNthFrame: 0 }], ['a string for a number', { maxHeight: 'tall' }]]) {
		const r = await ws.rpc('Page.startScreencast', params);
		check(`startScreencast with ${what} is refused`, r.error?.code === -32602, JSON.stringify(r));
	}
	check('and none of them started anything', (await metrics(ws)).ScreencastSamples === 0);

	// The first frame.
	const preview = (await ws.rpc('Page.getLayoutMetrics', {})).result.cssLayoutViewport;
	let from = ws.events.length;
	let r = await ws.rpc('Page.startScreencast', { format: 'png' });
	check('startScreencast answers', !r.error && JSON.stringify(r.result) === '{}', JSON.stringify(r));
	const first = await nextFrame(ws, from);
	check('a frame arrives, with its metadata and a session id to acknowledge', !!first && typeof first.params.sessionId === 'number' && typeof first.params.data === 'string', JSON.stringify(first)?.slice(0, 200));
	if (!first) throw new Error('no frame');
	const md = first.params.metadata;
	check('the metadata is the view\'s size, with no scroll and no page scale', md.deviceWidth === preview.clientWidth && md.deviceHeight === preview.clientHeight && md.pageScaleFactor === 1 && md.offsetTop === 0 && md.scrollOffsetX === 0 && md.scrollOffsetY === 0 && md.timestamp > 1.7e9, JSON.stringify(md));
	let img = decodeFrame(first);
	check('the picture is a PNG of the view\'s area (the preview is shown smaller than its size, which the metadata is in)', img.width < md.deviceWidth && Math.abs(img.width / img.height - md.deviceWidth / md.deviceHeight) < 0.01, `${img.width}x${img.height} for ${md.deviceWidth}x${md.deviceHeight}`);
	check('the page\'s background is where the page has it', near(pixel(img, 2, 2), BG, 2) && near(pixel(img, img.width - 3, img.height - 3), BG, 2), JSON.stringify([pixel(img, 2, 2), pixel(img, img.width - 3, img.height - 3)]));
	const hot = await centre(ws, 'hot'), green = await centre(ws, 'green');
	check('a box is red where the box model says it is', near(pv(img, hot.x, hot.y), RED, 1) && near(pv(img, hot.left + 1, hot.top + 1), RED, 1) && near(pv(img, hot.left - 2, hot.top - 2), BG, 2), JSON.stringify([hot, pv(img, hot.x, hot.y)]));
	check('and the other is green where it is', near(pv(img, green.x, green.y), DARKGREEN, 1) && near(pv(img, green.right - 2, green.bottom - 2), DARKGREEN, 1) && near(pv(img, green.right + 3, green.bottom + 3), BG, 2));
	check('DOM.getNodeForLocation of a place in the picture is the element drawn there', (await ws.rpc('DOM.getNodeForLocation', { x: Math.round(hot.x), y: Math.round(hot.y) })).result?.nodeId === hot.nodeId && (await ws.rpc('DOM.getNodeForLocation', { x: Math.round(green.x), y: Math.round(green.y) })).result?.nodeId === green.nodeId);

	// The acknowledgement rule: the page changes, and nothing is sent until the frame in flight is acknowledged.
	from = ws.events.length;
	await mouse(ws, 'mouseMoved', hot.x, hot.y);
	await sleep(1500);
	check('a changed page sends nothing while the last frame is not acknowledged', frames(ws, from).length === 0, `${frames(ws, from).length}`);
	await ws.rpc('Page.screencastFrameAck', { sessionId: first.params.sessionId + 7 });
	await ws.rpc('Page.screencastFrameAck', { sessionId: 0 });
	await sleep(700);
	check('and an acknowledgement of another frame is not one', frames(ws, from).length === 0, `${frames(ws, from).length}`);
	await ack(ws, first);
	let got = await frameWith(ws, from, hot.x, hot.y, BLUE);
	check('the acknowledgement lets the changed page through, the hover seen from the pane', BLUE(pv(got.img, hot.x, hot.y)) && got.f.params.sessionId === first.params.sessionId + 1, JSON.stringify(got.f && got.f.params.sessionId));

	// A press and a release, and the pointer going away.
	await ack(ws, got.f);
	from = ws.events.length;
	await mouse(ws, 'mousePressed', hot.x, hot.y);
	got = await frameWith(ws, from, hot.x, hot.y, GREEN);
	check('a press made in the pane is :active in the page', !!got.img && GREEN(pv(got.img, hot.x, hot.y)), JSON.stringify(got.img && pv(got.img, hot.x, hot.y)));
	await ack(ws, got.f);
	from = ws.events.length;
	await mouse(ws, 'mouseReleased', hot.x, hot.y);
	got = await frameWith(ws, from, hot.x, hot.y, BLUE);
	check('the release lets go of it', !!got.img && BLUE(pv(got.img, hot.x, hot.y)), JSON.stringify(got.img && pv(got.img, hot.x, hot.y)));
	await ack(ws, got.f);
	from = ws.events.length;
	await mouse(ws, 'mouseMoved', hot.x + 300, hot.y + 150);
	got = await frameWith(ws, from, hot.x, hot.y, REDDISH);
	check('and the pointer leaving the box is the box as it was', !!got.img && REDDISH(pv(got.img, hot.x, hot.y)), JSON.stringify(got.img && pv(got.img, hot.x, hot.y)));
	check('a wheel and a key are taken', !(await ws.rpc('Input.emulateTouchFromMouseEvent', { type: 'mouseWheel', x: 10, y: 10, button: 'none', deltaX: 0, deltaY: 100 })).error && !(await ws.rpc('Input.dispatchKeyEvent', { type: 'keyDown', windowsVirtualKeyCode: 65, key: 'a', text: 'a' })).error);
	for (const [what, method, params] of [['a mouse type that is not one', 'Input.dispatchMouseEvent', { type: 'mouseTeleported', x: 1, y: 1 }], ['a position that is not a number', 'Input.dispatchMouseEvent', { type: 'mouseMoved', x: 'a', y: 1 }], ['a button that is not one', 'Input.dispatchMouseEvent', { type: 'mousePressed', x: 1, y: 1, button: 'seventh' }], ['a key type that is not one', 'Input.dispatchKeyEvent', { type: 'keyPress' }]]) {
		const e = await ws.rpc(method, params);
		check(`${what} is refused`, e.error?.code === -32602, JSON.stringify(e));
	}

	// A page that does not change sends nothing.
	let last = (await frameWith(ws, from, hot.x, hot.y, REDDISH)).f;
	if (last) await ack(ws, last);
	await sleep(800);
	m = await metrics(ws);
	from = ws.events.length;
	await sleep(2000);
	const m3 = await metrics(ws);
	check('a page that does not change is not sent again', frames(ws, from).length === 0, `${frames(ws, from).length}`);
	check('and is looked at no more than a few times a second', m3.ScreencastSamples - m.ScreencastSamples <= 12 && m3.ScreencastFrames === m.ScreencastFrames, JSON.stringify([m.ScreencastSamples, m3.ScreencastSamples]));

	// JPEG, a size limit, and two clients that want different things.
	const ws2 = await attach(ctx.target);
	from = ws.events.length;
	const from2 = ws2.events.length;
	await ws2.rpc('Page.startScreencast', { format: 'jpeg', quality: 70, maxWidth: 420, maxHeight: 300 });
	const small = await nextFrame(ws2, from2);
	check('a second client gets a JPEG within its limits, with the same metadata', !!small && jpegSize(picture(small)) && jpegSize(picture(small)).width <= 420 && jpegSize(picture(small)).height <= 300 && small.params.metadata.deviceWidth === md.deviceWidth, JSON.stringify(small && jpegSize(picture(small))));
	const sj = decodeFrame(small), k = sj.k;
	// The corner far from the boxes: the page's top-left corner of a JPEG rings next to a box, by an amount that follows the size of the view.
	check('the JPEG shows the same boxes where they are, smaller', REDDISH(pv(sj, hot.x, hot.y)) && near(pv(sj, green.x, green.y), DARKGREEN, 40) && near(pv(sj, md.deviceWidth - 3, md.deviceHeight - 3), BG, 20), JSON.stringify([sj.width, sj.height, pv(sj, hot.x, hot.y), pv(sj, green.x, green.y), pv(sj, md.deviceWidth - 3, md.deviceHeight - 3)]));
	check('the aspect ratio is kept', Math.abs(sj.width / sj.height - md.deviceWidth / md.deviceHeight) < 0.03);
	const sj2 = frames(ws2).length;
	await mouse(ws, 'mouseMoved', hot.x, hot.y);
	const again = await frameWith(ws, from, hot.x, hot.y, BLUE);
	check('a client that does not acknowledge holds back nobody else', !!again.img && BLUE(pv(again.img, hot.x, hot.y)) && frames(ws2).length === sj2, JSON.stringify(again.img && pv(again.img, hot.x, hot.y)));
	await ack(ws, again.f);
	await ws2.rpc('Page.screencastFrameAck', { sessionId: small.params.sessionId });
	const hov = await frameWith(ws2, from2 + 1, hot.x, hot.y, BLUE);
	check('and each gets the change in its own size once it acknowledges', !!hov.img && hov.img.width === sj.width && BLUE(pv(hov.img, hot.x, hot.y)));

	// Screenshots.
	const shot = async (params) => { const x = await ws.rpc('Page.captureScreenshot', params); if (x.error) return x; const raw = Buffer.from(x.result.data, 'base64'), img = decodeImage(raw); img.k = img.width / md.deviceWidth; return { img, raw }; };
	const shotAt = async (params, x, y) => { const r = await shot(params); return r.img ? pv(r.img, x, y) : null; };
	let s = await shot({});
	check('captureScreenshot is a PNG of the view, as it is now, at the size it is shown', !!s.img && s.img.width === img.width && s.img.height === img.height && BLUE(pv(s.img, hot.x, hot.y)) && near(pv(s.img, green.x, green.y), DARKGREEN, 1), JSON.stringify(s.error || [s.img?.width, s.img?.height]));
	s = await shot({ format: 'jpeg', quality: 90 });
	check('as a JPEG too', !!s.img && jpegSize(s.raw)?.width === img.width && BLUE(pv(s.img, hot.x, hot.y)), JSON.stringify(s.error));
	s = await shot({ clip: { x: green.left, y: green.top, width: green.right - green.left, height: green.bottom - green.top, scale: 2 } });
	check('a clip is that part of the page, scaled', !!s.img && s.img.width === Math.round((green.right - green.left) * 2) && s.img.height === Math.round((green.bottom - green.top) * 2) && near(pixel(s.img, 30, 30), DARKGREEN, 1) && near(pixel(s.img, s.img.width - 30, s.img.height - 30), DARKGREEN, 1), JSON.stringify(s.error || [s.img?.width, s.img?.height]));
	for (const [what, params] of [['a clip outside the view', { clip: { x: 99999, y: 0, width: 10, height: 10, scale: 1 } }], ['a clip with no size', { clip: { x: 0, y: 0, width: 0, height: 10, scale: 1 } }], ['a format that is not one', { format: 'bmp' }], ['a scale of 100', { clip: { x: 0, y: 0, width: 10, height: 10, scale: 100 } }]]) {
		const e = await ws.rpc('Page.captureScreenshot', params);
		check(`${what} is an error and not a crash`, !!e.error && typeof e.error.message === 'string', JSON.stringify(e));
	}
	check('the editor still answers after them', !(await ws.rpc('Page.getLayoutMetrics', {})).error);

	// Stopping, leaving and the pointer the pane held.
	await ws2.rpc('Page.stopScreencast', {});
	from = ws.events.length;
	await ack(ws, again.f);
	await ws.rpc('Page.stopScreencast', {});
	await mouse(ws, 'mouseMoved', hot.x + 300, hot.y + 150);
	await sleep(500);
	m = await metrics(ws);
	await sleep(1200);
	const m4 = await metrics(ws);
	check('after stopScreencast no frame comes and nothing is read back', frames(ws, from).length === 0 && m4.ScreencastSamples === m.ScreencastSamples && m4.ScreencastFrames === m.ScreencastFrames, JSON.stringify([m, m4]));
	check('and it can be started again', !(await ws.rpc('Page.startScreencast', { format: 'png' })).error && !!(await nextFrame(ws, from)));
	await ws.rpc('Page.stopScreencast', {});
	// A client that leaves with the pointer over a box lets go of it.
	const ws3 = await attach(ctx.target);
	await mouse(ws3, 'mouseMoved', hot.x, hot.y);
	await sleep(300);
	let held = await ws.rpc('Page.captureScreenshot', {});
	check('a pointer held over the box shows (the hover)', BLUE(pv(Object.assign(decodeImage(Buffer.from(held.result.data, 'base64')), { k: img.k }), hot.x, hot.y)));
	ws3.end();
	await sleep(700);
	held = await ws.rpc('Page.captureScreenshot', {});
	check('and leaving lets go of it', REDDISH(pv(Object.assign(decodeImage(Buffer.from(held.result.data, 'base64')), { k: img.k }), hot.x, hot.y)));
	const ws4 = await attach(ctx.target);
	await ws4.rpc('Page.startScreencast', { format: 'jpeg' });
	await nextFrame(ws4, 0);
	ws4.end();
	await sleep(900);
	m = await metrics(ws);
	await sleep(1200);
	check('a client that disconnects takes the screencast with it', (await metrics(ws)).ScreencastSamples === m.ScreencastSamples, JSON.stringify(m));
	ws.end(); ws2.end();
}

async function gameSection() {
	await editor({ cmd: 'play' });
	const hud = await target('game.html'), menu = await target('menu.html');
	check('the game\'s pages are listed', !!hud && !!menu);
	if (!hud || !menu) throw new Error('no game');
	const wh = await attach(hud.id), wm = await attach(menu.id);
	await game({ cmd: 'paint', view: 'Menu', id: 'sw', style: 'left:20px;top:20px;width:50px;height:50px;background:#aa00aa' });
	await game({ cmd: 'paint', view: 'Hud', id: 'sw2', style: 'left:300px;top:100px;width:40px;height:30px;background:#00aa00' });
	await sleep(300);
	check('a game page that was never asked for a picture has taken none', (await metrics(wm)).ScreencastSamples === 0);

	// The second view sits at 310 in the window: its picture is its own area, and a click is in its own units.
	let from = wm.events.length;
	await wm.rpc('Page.startScreencast', { format: 'png' });
	let f = await nextFrame(wm, from, 10000);
	check('a frame of a game page arrives', !!f);
	if (!f) throw new Error('no game frame');
	let img = decodeImage(picture(f));
	check('it is the view\'s area (600 x 190), and not the window', img.width === 600 && img.height === 190 && f.params.metadata.deviceWidth === 600 && f.params.metadata.deviceHeight === 190, `${img.width}x${img.height}`);
	check('the box is where it is in the page', near(pixel(img, 45, 45), [170, 0, 170], 1) && !near(pixel(img, 5, 5), [170, 0, 170], 40) && !near(pixel(img, 75, 75), [170, 0, 170], 40));
	let hits = (await game({ cmd: 'read', selector: '#menu', view: 'Menu' })).hits;
	await mouse(wm, 'mousePressed', 45, 45); await mouse(wm, 'mouseReleased', 45, 45);
	await sleep(300);
	let now = (await game({ cmd: 'read', selector: '#menu', view: 'Menu' })).hits;
	check('a click at a place in the picture is a click on the element drawn there', now.sw === (hits.sw || 0) + 1 && (now.sw2 || 0) === (hits.sw2 || 0), JSON.stringify([hits, now]));
	hits = now;
	await mouse(wm, 'mousePressed', 400, 150); await mouse(wm, 'mouseReleased', 400, 150);
	await sleep(300);
	now = (await game({ cmd: 'read', selector: '#menu', view: 'Menu' })).hits;
	check('and a click beside it is not', now.sw === hits.sw && (now.sw2 || 0) === (hits.sw2 || 0), JSON.stringify(now));
	hits = now;
	// The Hud's box is at 300,100 of its own view, which is 310 higher than the menu's.
	await ack(wm, f);

	// A scaled view: the picture is of the pixels, the coordinates are the view's.
	from = wm.events.length;
	await game({ cmd: 'set', view: 'Menu', prop: 'scale', value: [2, 2] });
	{
		const r = await frameWith(wm, from, 90, 90, [170, 0, 170], 1, 8000);
		check('a view under a scale of 2 is a picture twice the size, with the metadata in the view\'s units', !!r.img && r.img.width === 1200 && r.img.height === 380 && r.f.params.metadata.deviceWidth === 600 && near(pixel(r.img, 90, 90), [170, 0, 170], 1), `${r.img?.width}x${r.img?.height}`);
		await ack(wm, r.f);
	}
	await mouse(wm, 'mousePressed', 45, 45); await mouse(wm, 'mouseReleased', 45, 45);
	await sleep(300);
	now = (await game({ cmd: 'read', selector: '#menu', view: 'Menu' })).hits;
	check('and a click in the view\'s units still lands on the same box', now.sw === hits.sw + 1, JSON.stringify(now));
	await wm.rpc('Page.stopScreencast', {});
	await game({ cmd: 'set', view: 'Menu', prop: 'scale', value: [1, 1] });
	from = wm.events.length;
	await wm.rpc('Page.startScreencast', { format: 'jpeg', maxWidth: 300 });
	f = await nextFrame(wm, from);
	check('maxWidth limits a game page\'s picture', !!f && jpegSize(picture(f)).width === 300 && jpegSize(picture(f)).height === 95, JSON.stringify(f && jpegSize(picture(f))));
	await wm.rpc('Page.stopScreencast', {});

	// A CanvasLayer and a SubViewport.
	await game({ cmd: 'layer' });
	const layered = await target('Layered');
	check('a view in a CanvasLayer is listed', !!layered);
	const wl = await attach(layered.id);
	await game({ cmd: 'paint', view: 'Layer/Layered', id: 'swL', style: 'left:10px;top:10px;width:40px;height:40px;background:#ff8800' });
	from = wl.events.length;
	await wl.rpc('Page.startScreencast', { format: 'png' });
	const rl = await frameWith(wl, from, 30, 30, [255, 136, 0], 1, 8000);
	check('a view in a CanvasLayer is cut out where the layer puts it', !!rl.img && rl.img.width === 300 && rl.img.height === 160 && near(pixel(rl.img, 30, 30), [255, 136, 0], 1) && !near(pixel(rl.img, 60, 30), [255, 136, 0], 40), `${rl.img?.width}x${rl.img?.height}`);
	await mouse(wl, 'mousePressed', 30, 30); await mouse(wl, 'mouseReleased', 30, 30);
	await sleep(300);
	check('and a click in it lands', (await game({ cmd: 'read', selector: '#menu', view: 'Layer/Layered' })).hits.swL === 1);
	const shotL = await wl.rpc('Page.captureScreenshot', {});
	check('so does a screenshot', !shotL.error && near(pixel(decodeImage(Buffer.from(shotL.result.data, 'base64')), 30, 30), [255, 136, 0], 1), JSON.stringify(shotL.error));
	await wl.rpc('Page.stopScreencast', {});
	await game({ cmd: 'subview' });
	const sub = await target('Sub)');
	check('a view in a SubViewport is listed', !!sub, JSON.stringify((await list()).map((t) => t.title)));
	if (sub) {
		const wsub = await attach(sub.id);
		await game({ cmd: 'paint', view: 'Box/Port/Sub', id: 'swS', style: 'left:100px;top:50px;width:60px;height:60px;background:#0088ff' });
		from = wsub.events.length;
		await wsub.rpc('Page.startScreencast', { format: 'png' });
		const rs = await frameWith(wsub, from, 120, 70, [0, 136, 255], 1, 8000);
		check('a view in a SubViewport is the picture that viewport drew', !!rs.img && rs.img.width === 300 && rs.img.height === 200 && near(pixel(rs.img, 120, 70), [0, 136, 255], 1) && !near(pixel(rs.img, 20, 20), [0, 136, 255], 40), `${rs.img?.width}x${rs.img?.height}`);
		await mouse(wsub, 'mousePressed', 120, 70); await mouse(wsub, 'mouseReleased', 120, 70);
		await sleep(300);
		check('and a click in it lands', (await game({ cmd: 'read', selector: '#menu', view: 'Box/Port/Sub' })).hits.swS === 1);
		await wsub.rpc('Page.stopScreencast', {});
		wsub.end();
	}

	// A page the game changes every frame is sent at a rate the page can use, and one it leaves alone is not sent.
	from = wh.events.length;
	await wh.rpc('Page.startScreencast', { format: 'jpeg', quality: 50 });
	await game({ cmd: 'count', on: true });
	let n = 0; const t0 = Date.now(); let seen = from;
	while (Date.now() - t0 < 2500) { const g = await nextFrame(wh, seen, 800); if (!g) continue; seen = wh.events.indexOf(g) + 1; n++; await ack(wh, g); }
	check('a page that changes every frame is cast at a rate the pane can use', n >= 4 && n <= 90, `${n} frames in 2.5 s`);
	// everyNthFrame: the same page, a frame only when the game has drawn this many since the last.
	await wh.rpc('Page.stopScreencast', {});
	from = wh.events.length;
	await wh.rpc('Page.startScreencast', { format: 'jpeg', quality: 50, everyNthFrame: 20 });
	let slow = 0; const t2 = Date.now(); seen = from;
	while (Date.now() - t2 < 2500) { const g = await nextFrame(wh, seen, 800); if (!g) continue; seen = wh.events.indexOf(g) + 1; slow++; await ack(wh, g); }
	check('everyNthFrame makes it rarer', slow >= 1 && slow < n * 0.7, `${slow} frames of every 20th, ${n} of every one`);
	await wh.rpc('Page.startScreencast', { format: 'jpeg', quality: 50 });
	await game({ cmd: 'count', on: false });
	await sleep(600);
	for (const g of frames(wh, seen)) await ack(wh, g);
	await sleep(500);
	from = wh.events.length;
	await sleep(1800);
	check('and one that has stopped changing is not', frames(wh, from).length === 0, `${frames(wh, from).length}`);
	// Keys: a click focuses the button, the key reaches its listener.
	const use = await game({ cmd: 'read', selector: '#use' });
	await mouse(wh, 'mousePressed', use.lx, use.ly); await mouse(wh, 'mouseReleased', use.lx, use.ly);
	await wh.rpc('Input.dispatchKeyEvent', { type: 'keyDown', windowsVirtualKeyCode: 65, key: 'a', code: 'KeyA', text: 'a' });
	await wh.rpc('Input.dispatchKeyEvent', { type: 'keyUp', windowsVirtualKeyCode: 65, key: 'a', code: 'KeyA' });
	await wh.rpc('Input.dispatchKeyEvent', { type: 'rawKeyDown', windowsVirtualKeyCode: 13, key: 'Enter', code: 'Enter' });
	await wh.rpc('Input.dispatchKeyEvent', { type: 'keyUp', windowsVirtualKeyCode: 13, key: 'Enter', code: 'Enter' });
	await sleep(300);
	const keys = (await game({ cmd: 'read', selector: '#use' })).keys;
	check('keys from the pane reach the focused element', keys.some((k) => k === 'a') && keys.some((k) => k === 'Enter'), JSON.stringify(keys));

	// A view that is hidden.
	from = wh.events.length;
	await game({ cmd: 'set', view: 'Hud', prop: 'visible', value: false });
	check('a hidden view is told to the client', !!(await wh.until(() => wh.events.slice(from).some((e) => e.method === 'Page.screencastVisibilityChanged' && e.params.visible === false), 4000)));
	const hidden = await wh.rpc('Page.captureScreenshot', {});
	check('and has no screenshot', hidden.error?.message.includes('not visible'), JSON.stringify(hidden));
	await game({ cmd: 'set', view: 'Hud', prop: 'visible', value: true });
	check('shown again, it is told so', !!(await wh.until(() => wh.events.slice(from).some((e) => e.method === 'Page.screencastVisibilityChanged' && e.params.visible === true), 4000)));
	check('and has one', !(await wh.rpc('Page.captureScreenshot', {})).error);

	// A game stopped at a breakpoint draws no frame: refused, not hung.
	await game({ cmd: 'count', on: true });
	await game({ cmd: 'break' });
	await sleep(1500);
	const t1 = Date.now();
	const paused = await wh.rpc('Page.captureScreenshot', {}, 8000);
	check('a game stopped at a breakpoint refuses a screenshot, and says why', paused.error?.message.includes('no frame') && Date.now() - t1 < 3000, JSON.stringify(paused));
	check('and still answers the rest', !(await wh.rpc('Page.getLayoutMetrics', {})).error);
	await editor({ cmd: 'stop' });
	await wh.waitClose(8000);
	check('stopping the game ends its screencast with the client', wh.closed || wh.closeCode === 1001);
	await editor({ cmd: 'quit' });
}

async function main() {
	ctx.port = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8')).port;
	await editorSection();
	await gameSection();
	console.log(`[CDP-TEST] screencast: ${stats.passes} passed, ${stats.failures} failed`);
	process.exit(stats.failures);
}

main().catch(async (e) => {
	console.log('[CDP-TEST] FAIL the test itself broke: ' + (e.stack || e));
	await editor({ cmd: 'stop' }).catch(() => {});
	await editor({ cmd: 'quit' }).catch(() => {});
	process.exit(99);
});
