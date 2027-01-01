// run.mjs <web export dir> <chrome|firefox> : board task 931, see run.sh.
import http from 'node:http';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { launchBrowser, loadPlaywright } from '../lib/launch.mjs';

const [, , root, browserName = 'chrome'] = process.argv;
const MB = 1024 * 1024;
const pw = await loadPlaywright();

const types = { html: 'text/html', js: 'text/javascript', wasm: 'application/wasm', png: 'image/png' };
let csp = null; // Set for the "workers refused" case.
const server = http.createServer((request, response) => {
	const name = request.url.split('?')[0].slice(1) || 'index.html';
	const file = path.join(root, name);
	if (!fs.existsSync(file)) {
		response.writeHead(404);
		return response.end();
	}
	const headers = { 'content-type': types[file.split('.').pop()] || 'application/octet-stream', 'content-length': fs.statSync(file).size };
	if (csp) {
		headers['content-security-policy'] = csp;
	}
	response.writeHead(200, headers);
	fs.createReadStream(file).pipe(response);
}).listen(0, '127.0.0.1');
await new Promise((resolve) => server.on('listening', resolve));
const url = `http://127.0.0.1:${server.address().port}/`;

let failures = 0;
function check(ok, what) {
	console.log(`${ok ? 'PASS' : 'FAIL'} [${browserName}] ${what}`);
	if (!ok) {
		failures++;
	}
}
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const profiles = [];
const newProfile = () => {
	const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'userfs-sync-'));
	profiles.push(dir);
	return dir;
};

// Records, on the main thread, the size and duration of every IndexedDB put.
function instrument() {
	window.__puts = [];
	const put = IDBObjectStore.prototype.put;
	IDBObjectStore.prototype.put = function (value, key) {
		const start = performance.now();
		const request = put.call(this, value, key);
		window.__puts.push({ key: String(key), bytes: value && value.contents ? value.contents.byteLength : 0, ms: performance.now() - start, hidden: document.visibilityState === 'hidden' });
		return request;
	};
}

async function open(profile) {
	const context = await launchBrowser(browserName, browserName === 'firefox'
		? { pw, userDataDir: profile, headless: false, webgpu: false }
		: { pw, userDataDir: profile, mode: 'real', args: ['--mute-audio'] });
	const page = context.pages()[0] || await context.newPage();
	page.on('pageerror', (error) => console.log('pageerror', error.message));
	page.on('console', (message) => {
		if (message.type() === 'error') {
			console.log('console', message.text().slice(0, 300));
		}
	});
	await page.addInitScript(instrument);
	await load(page);
	return { context, page };
}

async function load(page) {
	await page.goto(url);
	await page.waitForFunction(() => window.godotCommand, null, { timeout: 120000 });
}

const command = (page, ...args) => page.evaluate((a) => {
	window.godotDone = 0;
	window.godotCommand(...a);
}, args);

// The stored entry's size, first byte, and whether it is all that byte. Null when there is none.
const stored = (page, name) => page.evaluate(async (name) => {
	const ask = (request) => new Promise((resolve, reject) => {
		request.onsuccess = () => resolve(request.result);
		request.onerror = () => reject(request.error);
	});
	const db = await ask(indexedDB.open('/userfs'));
	try {
		const store = () => db.transaction('FILE_DATA').objectStore('FILE_DATA');
		const key = (await ask(store().getAllKeys())).find((k) => String(k).endsWith('/' + name));
		if (!key) {
			return null;
		}
		const entry = await ask(store().get(key));
		const bytes = new Uint8Array(entry.contents.buffer, entry.contents.byteOffset, entry.contents.byteLength);
		let uniform = true;
		for (let i = 1; i < bytes.length && uniform; i++) {
			uniform = bytes[i] === bytes[0];
		}
		return { size: bytes.length, value: bytes.length ? bytes[0] : -1, uniform };
	} finally {
		db.close();
	}
}, name);

// Waits until the entry's timestamp differs from `before` (asking only for keys, which costs next to nothing).
const stamp = (page, name) => page.evaluate((name) => new Promise((resolve, reject) => {
	const open = indexedDB.open('/userfs');
	open.onsuccess = () => {
		const db = open.result;
		let found = 0;
		const cursor = db.transaction('FILE_DATA').objectStore('FILE_DATA').index('timestamp').openKeyCursor();
		cursor.onsuccess = () => {
			const c = cursor.result;
			if (c && String(c.primaryKey).endsWith('/' + name)) {
				found = c.key.getTime();
			}
			if (c) {
				c.continue();
			} else {
				db.close();
				resolve(found);
			}
		};
		cursor.onerror = () => reject(cursor.error);
	};
}), name);

async function waitStored(page, name, before = 0, timeout = 20000, poll = 40) {
	const end = Date.now() + timeout;
	while (Date.now() < end) {
		const now = await stamp(page, name);
		if (now && now !== before) {
			return true;
		}
		await sleep(poll);
	}
	return false;
}

async function save(page, name, size, value) {
	const before = await stamp(page, name);
	await command(page, 'save', name, size, value);
	return waitStored(page, name, before);
}

const same = (entry, size, value) => !!entry && entry.uniform && entry.size === size && entry.value === value;
const describe = (entry) => entry ? `${entry.size} bytes of ${entry.value}${entry.uniform ? '' : ' (TORN)'}` : 'nothing';

// The longest task on the main thread from the engine's write until well after the entry is stored. Chrome: the
// renderer's own trace, leaving out the tasks tracing itself adds. Firefox has no such thing, so the longest gap
// between two messages of a MessageChannel loop, which also counts rendering between tasks and reads higher.
async function watch(page, ms, start) {
	if (browserName === 'chrome') {
		const session = await page.context().newCDPSession(page);
		const events = [];
		session.on('Tracing.dataCollected', (e) => events.push(...e.value));
		await session.send('Tracing.start', { categories: 'toplevel,mojom,disabled-by-default-devtools.timeline', transferMode: 'ReportEvents' });
		await start();
		await sleep(ms);
		const complete = new Promise((resolve) => session.once('Tracing.tracingComplete', resolve));
		await session.send('Tracing.end');
		await complete;
		await session.detach();
		const thread = (e) => `${e.pid}:${e.tid}`;
		const main = new Set(events.filter((e) => e.name === 'thread_name' && e.args.name === 'CrRendererMain').map(thread));
		const on = events.filter((e) => e.ph === 'X' && main.has(thread(e)));
		const devtools = on.filter((e) => e.args?.chrome_mojo_event_info?.mojo_interface_tag?.includes('DevTools'));
		return Math.max(0, ...on.filter((t) => t.name === 'RunTask' && !devtools.some((d) => d.ts >= t.ts && d.ts <= t.ts + t.dur)).map((t) => t.dur / 1000));
	}
	await page.evaluate(() => {
		window.__longest = 0;
		window.__watch = true;
		const channel = new MessageChannel();
		let last = 0;
		channel.port1.onmessage = () => {
			const now = performance.now();
			if (last && window.godotDone && last >= window.godotDone) {
				window.__longest = Math.max(window.__longest, now - last);
			}
			last = now;
			if (window.__watch) {
				channel.port2.postMessage(0);
			}
		};
		window.godotDone = 0;
		channel.port2.postMessage(0);
	});
	await start();
	await sleep(ms);
	return page.evaluate(() => {
		window.__watch = false;
		return window.__longest;
	});
}

const median = (values) => values.slice().sort((a, b) => a - b)[values.length >> 1];
const list = (values) => `median ${median(values).toFixed(1)} ms (${values.map((v) => v.toFixed(1)).join(' ')})`;

async function basics() {
	const { context, page } = await open(newProfile());
	try {
		check(await save(page, 'small.bin', 1000, 3), 'a small save reaches IndexedDB');
		const idle = [];
		for (let i = 0; i < 3; i++) {
			idle.push(await watch(page, 1000, () => command(page, 'none', '')));
		}
		console.log(`INFO [${browserName}] idle: longest main-thread task, ${list(idle)}`);
		for (const size of [4 * MB, 32 * MB]) {
			const tasks = [];
			const latency = [];
			let mainPut = 0;
			let ok = true;
			for (let i = 0; i < 7; i++) {
				const before = await stamp(page, 'big.bin');
				await page.evaluate(() => {
					window.__puts.length = 0;
				});
				tasks.push(await watch(page, 1000 + size / MB * 30, () => command(page, 'save', 'big.bin', size, 10 + i)));
				ok = ok && await waitStored(page, 'big.bin', before);
				mainPut = Math.max(mainPut, ...await page.evaluate(() => window.__puts.map((p) => p.bytes)), 0);
				ok = ok && same(await stored(page, 'big.bin'), size, 10 + i);
				// Once more, untraced, for how long it takes until IndexedDB has it.
				const previous = await stamp(page, 'big.bin');
				const start = Date.now();
				await command(page, 'save', 'big.bin', size, 10 + i);
				ok = ok && await waitStored(page, 'big.bin', previous, 20000, 2);
				latency.push(Date.now() - start);
			}
			console.log(`INFO [${browserName}] ${size / MB} MB save: longest main-thread task, ${list(tasks)}; stored after ${list(latency)}; largest main-thread put ${(mainPut / MB).toFixed(1)} MB`);
			check(ok, `${size / MB} MB saves are stored whole`);
			check(mainPut < MB, `${size / MB} MB save is not put into IndexedDB from the main thread`);
			if (browserName === 'chrome') {
				check(median(tasks) < 15, `${size / MB} MB save makes no task of 15 ms or more`);
			}
		}
		await load(page);
		await command(page, 'read', 'big.bin');
		const read = await page.evaluate(() => window.godotRead);
		check(read === `${32 * MB} 16 true`, `the game reads the save back after a reload (${read})`);

		// Both files of one save go in one transaction.
		await command(page, 'save_pair', 'pair.bin', 2 * MB, 7);
		await waitStored(page, 'pair.bin2');
		check(same(await stored(page, 'pair.bin'), 2 * MB, 7) && same(await stored(page, 'pair.bin2'), 2 * MB, 7), 'two files saved in one frame are both stored');

		await command(page, 'remove', 'pair.bin2');
		await sleep(1000);
		check(await stored(page, 'pair.bin2') === null, 'a removed file is removed from IndexedDB');

		// Written again every frame while the copy is being made: nothing torn, and the last write wins.
		await command(page, 'churn', 'churn.bin', 12 * MB, 90);
		let torn = 0;
		for (let i = 0; i < 40; i++) {
			const entry = await stored(page, 'churn.bin');
			torn += entry && !(entry.uniform && entry.size === 12 * MB) ? 1 : 0;
			await sleep(50);
		}
		let last = null;
		for (let i = 0; i < 100 && !same(last, 12 * MB, 1); i++) {
			await sleep(200);
			last = await stored(page, 'churn.bin');
		}
		check(torn === 0, 'a file rewritten every frame is never stored torn');
		check(same(last, 12 * MB, 1), `...and ends as the last write (${describe(last)})`);
	} finally {
		await context.close();
	}
}

async function leaving() {
	const counts = { old: 0, new: 0 };
	const { context, page } = await open(newProfile());
	try {
		for (const [delay, size] of [[0, 8], [8, 8], [20, 8], [40, 32], [80, 8], [200, 32]]) {
			await save(page, 'leave.bin', 6 * MB, 1);
			await command(page, 'save', 'leave.bin', size * MB, 2);
			await sleep(delay);
			await page.goto('about:blank');
			await load(page);
			await sleep(200);
			const entry = await stored(page, 'leave.bin');
			const isNew = same(entry, size * MB, 2);
			counts[isNew ? 'new' : 'old']++;
			check(isNew || same(entry, 6 * MB, 1), `page left ${delay} ms after a ${size} MB save keeps a whole file (${describe(entry)})`);
			// Once the game has had a few frames, the write is on its way and leaving does not lose it.
			if (delay >= 40) {
				check(isNew, `...the new one, after ${delay} ms`);
			}
		}
	} finally {
		await context.close();
	}
	console.log(`INFO [${browserName}] page left mid-save: ${counts.old} kept the old file, ${counts.new} the new`);
}

// SIGKILL every process of the browser that was started with this profile.
function kill(profile) {
	for (const pid of fs.readdirSync('/proc').filter((n) => /^\d+$/.test(n))) {
		try {
			if (fs.readFileSync(`/proc/${pid}/cmdline`, 'utf8').includes(profile)) {
				process.kill(Number(pid), 'SIGKILL');
			}
		} catch {
			// gone already
		}
	}
}

async function killed() {
	const counts = { old: 0, new: 0 };
	for (const delay of [0, 15, 30, 60, 120]) {
		const profile = newProfile();
		let session = await open(profile);
		await save(session.page, 'kill.bin', 24 * MB, 1);
		await sleep(2000); // Let the browser put the old file on disk.
		await command(session.page, 'save', 'kill.bin', 32 * MB, 2);
		await sleep(delay);
		kill(profile);
		await session.context.close().catch(() => {});
		await sleep(500);
		session = await open(profile);
		const entry = await stored(session.page, 'kill.bin');
		const isNew = same(entry, 32 * MB, 2);
		counts[isNew ? 'new' : 'old']++;
		check(isNew || same(entry, 24 * MB, 1), `browser killed ${delay} ms after a save keeps a whole file (${describe(entry)})`);
		await session.context.close();
	}
	console.log(`INFO [${browserName}] browser killed mid-save: ${counts.old} kept the old file, ${counts.new} the new`);
}

// A content security policy that refuses the worker falls back to writing from the main thread.
async function refused() {
	csp = "worker-src 'none'";
	const { context, page } = await open(newProfile());
	try {
		check(await save(page, 'csp.bin', 4 * MB, 5) && same(await stored(page, 'csp.bin'), 4 * MB, 5), 'a large save is stored when the page refuses workers');
	} finally {
		await context.close();
		csp = null;
	}
}

try {
	for (const part of [basics, leaving, killed, refused]) {
		if (!process.env.ONLY || process.env.ONLY.split(',').includes(part.name)) {
			await part();
		}
	}
} catch (error) {
	check(false, `${error.stack || error}`);
} finally {
	server.close();
	for (const dir of profiles) {
		fs.rmSync(dir, { recursive: true, force: true, maxRetries: 5 });
	}
}
console.log(failures ? `${failures} FAILED` : 'ALL PASSED');
process.exit(failures ? 1 : 0);
