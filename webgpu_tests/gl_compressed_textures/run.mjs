// Which texture pack a WebGL 2 export fetches, and what stays compressed on the device that runs it (board task 882).
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node run.mjs --template <godot.web.template_release...webgl.zip>
//
// The export has both texture families in separate packs. Software Chrome (SwiftShader) offers every WebGL compression
// extension, so other devices are played by hiding extensions from the page before the engine starts. --gpu adds the
// real card. --report only prints the figures (for a build without the fix). --project <folder> keeps the exported site
// there, --site <folder> serves an export already made, --export-only stops after exporting. --bench prints one BENCH
// line of load and first frame times (media-bench only, system Chrome). EDITOR_BIN overrides the editor.

import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import zlib from "node:zlib";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, "../..");
const opt = (name) => {
	const i = process.argv.indexOf(`--${name}`);
	return i >= 0 ? (process.argv[i + 1] ?? "") : undefined;
};
const report = process.argv.includes("--report");
const bench = process.argv.includes("--bench");
const SIZE = 1024;

// Left and right halves in one colour each, on block boundaries, so every codec keeps them.
function png(left, right) {
	const raw = Buffer.alloc((SIZE * 3 + 1) * SIZE);
	for (let y = 0; y < SIZE; y++) {
		for (let x = 0; x < SIZE; x++) {
			raw.set(x < SIZE / 2 ? left : right, y * (SIZE * 3 + 1) + 1 + x * 3);
		}
	}
	const chunk = (type, data) => {
		const body = Buffer.concat([Buffer.from(type), data]);
		const out = Buffer.alloc(body.length + 8);
		out.writeUInt32BE(data.length, 0);
		body.copy(out, 4);
		out.writeUInt32BE(zlib.crc32(body), body.length + 4);
		return out;
	};
	const header = Buffer.alloc(13);
	header.writeUInt32BE(SIZE, 0);
	header.writeUInt32BE(SIZE, 4);
	header.set([8, 2, 0, 0, 0], 8);
	return Buffer.concat([Buffer.from("\x89PNG\r\n\x1a\n", "latin1"), chunk("IHDR", header), chunk("IDAT", zlib.deflateSync(raw)), chunk("IEND", Buffer.alloc(0))]);
}

// A flat Radiance RGBE file: 0.5 on the left, 0.25 on the right.
function hdr() {
	const pixels = Buffer.alloc(SIZE * SIZE * 4);
	for (let y = 0; y < SIZE; y++) {
		for (let x = 0; x < SIZE; x++) {
			pixels.set(x < SIZE / 2 ? [128, 128, 128, 128] : [128, 128, 128, 127], (y * SIZE + x) * 4);
		}
	}
	return Buffer.concat([Buffer.from(`#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y ${SIZE} +X ${SIZE}\n`), pixels]);
}

const importFile = (params) => `[remap]\n\nimporter="texture"\ntype="CompressedTexture2D"\n\n[params]\n\ncompress/mode=2\nmipmaps/generate=true\n${params}`;

function exportSite(out) {
	const editor = process.env.EDITOR_BIN ?? path.join(ROOT, "bin/godot.linuxbsd.editor.x86_64");
	const template = path.resolve(opt("template") ?? path.join(ROOT, "bin/godot.web.template_release.wasm32.nothreads.webgl.zip"));
	if (!fs.existsSync(template)) {
		throw new Error("no web template at " + template);
	}
	const work = fs.mkdtempSync(path.join(os.tmpdir(), "gl-compressed-"));
	const project = path.join(work, "project");
	fs.cpSync(path.join(HERE, "project"), project, {recursive: true});
	const files = {
		"albedo.png": [png([255, 0, 0], [0, 255, 0]), ""],
		"normal.png": [png([128, 128, 255], [192, 128, 219]), "compress/normal_map=1\n"],
		"hq.png": [png([0, 0, 255], [255, 255, 0]), "compress/high_quality=true\n"],
		"hdr.hdr": [hdr(), ""],
	};
	for (const [name, [data, params]] of Object.entries(files)) {
		fs.writeFileSync(path.join(project, name), data);
		fs.writeFileSync(path.join(project, name + ".import"), importFile(params));
	}
	fs.writeFileSync(path.join(project, "export_presets.cfg"), fs.readFileSync(path.join(HERE, "export_presets.template"), "utf8").replaceAll("@TEMPLATE@", template));
	const env = {...process.env, XDG_CONFIG_HOME: path.join(work, "xdg/c"), XDG_DATA_HOME: path.join(work, "xdg/d"), XDG_CACHE_HOME: path.join(work, "xdg/k")};
	execFileSync(editor, ["--headless", "--path", project, "--import"], {stdio: "ignore", env});
	fs.mkdirSync(out, {recursive: true});
	execFileSync(editor, ["--headless", "--path", project, "--export-release", "Web", path.join(out, "index.html")], {stdio: "ignore", env});
	if (!fs.existsSync(path.join(out, "index.html"))) {
		throw new Error("the export made no index.html");
	}
}

let site = opt("site") && path.resolve(opt("site"));
if (!site) {
	site = opt("project") ? path.resolve(opt("project")) : path.join(fs.mkdtempSync(path.join(os.tmpdir(), "gl-compressed-site-")), "site");
	exportSite(site);
}
if (process.argv.includes("--export-only")) {
	process.exit(0);
}

const types = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm", ".pck": "application/octet-stream", ".png": "image/png"};
const server = http.createServer((req, res) => {
	const file = path.join(site, decodeURIComponent(new URL(req.url, "http://x").pathname));
	if (!file.startsWith(site) || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream"});
	res.end(fs.readFileSync(file));
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));

// Runs in the page before the engine: what this "device" does not offer. It also logs what every texture allocation
// takes on the GPU, so the engine's monitor is not the only witness.
function play({hide, hdrProfile}) {
	// When the engine printed that the last texture was in and drawn, in ms since navigation.
	const log = console.log;
	console.log = (...args) => {
		if (String(args[0]).startsWith("GLCT pixel") && window.glctDrawn === undefined) {
			window.glctDrawn = performance.now();
		}
		log.apply(console, args);
	};
	const proto = WebGL2RenderingContext.prototype;
	// Bytes of one level: [block width, block height, bytes per block].
	const block = (format) => {
		if ([0x83F0, 0x9274].includes(format)) {
			return [4, 4, 8]; // DXT1, ETC2 RGB8.
		}
		if ((format >= 0x8E8C && format <= 0x8E8F) || (format >= 0x8DBB && format <= 0x8DBE) || format === 0x83F2 || format === 0x83F3 || (format >= 0x9270 && format <= 0x9279) || format === 0x93B0) {
			return [4, 4, 16]; // BPTC, RGTC, DXT3/5, EAC, ETC2 RGBA8, ASTC 4x4.
		}
		if (format === 0x93B7) {
			return [8, 8, 16]; // ASTC 8x8.
		}
		const texel = {0x8229: 1, 0x822B: 2, 0x8051: 3, 0x8058: 4, 0x8C3D: 4, 0x822D: 2, 0x822F: 4, 0x881B: 6, 0x881A: 8, 0x8815: 12, 0x8814: 16}[format];
		return [1, 1, texel ?? 0];
	};
	const size = (format, w, h) => {
		const [bw, bh, bytes] = block(format);
		return Math.ceil(w / bw) * Math.ceil(h / bh) * bytes;
	};
	const count = (name, bytesOf) => {
		const real = proto[name];
		proto[name] = function (...args) {
			console.log(`GLALLOC ${bytesOf(args)}`);
			return real.apply(this, args);
		};
	};
	count("texStorage2D", ([, levels, format, w, h]) => {
		let total = 0;
		for (let i = 0; i < levels; i++) {
			total += size(format, Math.max(1, w >> i), Math.max(1, h >> i));
		}
		return total;
	});
	count("texImage2D", (a) => (a.length > 6 ? size(a[2], a[3], a[4]) : 0));
	count("compressedTexImage2D", ([, , format, w, h]) => size(format, w, h));
	const hidden = (name) => hide.some((h) => name.includes(h));
	const get = proto.getExtension;
	const list = proto.getSupportedExtensions;
	proto.getSupportedExtensions = function () {
		return list.call(this).filter((name) => !hidden(name));
	};
	proto.getExtension = function (name) {
		if (hidden(name)) {
			return null;
		}
		const extension = get.call(this, name);
		if (hdrProfile && extension && name === "WEBGL_compressed_texture_astc") {
			return {__proto__: extension, getSupportedProfiles: () => ["ldr", "hdr"]};
		}
		return extension;
	};
}

async function run(device) {
	let launch = {mode: "software", headless: true};
	if (device.gpu) {
		launch = {mode: "real", args: ["--use-angle=vulkan"]};
	} else if (bench) {
		// The machine that times has only the system Chrome.
		launch = {mode: "real", args: ["--use-angle=swiftshader", "--enable-unsafe-swiftshader"]};
	}
	const browser = await launchChrome(launch);
	const page = await browser.newPage();
	const lines = [];
	const packs = [];
	page.on("console", (m) => lines.push(m.text()));
	page.on("pageerror", (e) => lines.push("PAGEERROR " + e.message));
	page.on("request", (r) => {
		const name = new URL(r.url()).pathname.split("/").pop();
		if (name.includes(".textures_")) {
			packs.push(name);
		}
	});
	await page.addInitScript(play, {hide: device.hide ?? [], hdrProfile: !!device.hdrProfile});
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
	const deadline = Date.now() + 90000;
	while (Date.now() < deadline && !lines.some((l) => l.startsWith("GLCT DONE"))) {
		await page.waitForTimeout(100);
	}
	const drawn = await page.evaluate(() => window.glctDrawn);
	// The choice on this "device" for packs the fixture does not make, and what the exporter wrote for the fixture.
	const picks = await page.evaluate((projects) => projects.map((bytes) => Engine.pickTexturePack({bc: "bc", etc2_astc: "etc2_astc", bytes}, null)), PROJECTS);
	await browser.close();
	const result = {packs, lines, drawn, picks, warnings: lines.filter((l) => l.includes("not supported by hardware")), loads: {}, pixels: {}};
	let allocated = 0;
	for (const line of lines) {
		let m;
		if ((m = line.match(/^GLCT features (.*)/))) {
			result.features = m[1];
			allocated = 0;
		} else if ((m = line.match(/^GLCT load (\w+) usec=(\d+) bytes=(\d+)/))) {
			result.loads[m[1]] = {usec: +m[2], monitor: +m[3], bytes: allocated};
			allocated = 0;
		} else if ((m = line.match(/^GLALLOC (\d+)/))) {
			allocated += +m[1];
		} else if ((m = line.match(/^GLCT total usec=(\d+) bytes=(\d+)/))) {
			result.total = {usec: +m[1], bytes: +m[2]};
		} else if ((m = line.match(/^GLCT pixel (\w+) (.*)/))) {
			result.pixels[m[1]] = m[2].split(" ").map((c) => c.split(",").map(Number));
		}
	}
	return result;
}

// Decompressed sizes of the formats of two made-up projects: high quality LDR textures, then HDR ones as the only BPTC.
const PROJECTS = [{s3tc: 4000, bptc: 4000, etc2: 4000, astc: 4000}, {s3tc: 4000, bptc: 8000, etc2: 4000, astc_hdr: 8000}];

// What each device should end up with: the pack it fetches and the textures it has to decompress.
const DEVICES = [
	{name: "every extension", pack: "bc", picks: ["bc", "bc"], decompressed: []},
	{name: "no bptc", hide: ["texture_compression_bptc"], pack: "etc2_astc", picks: ["etc2_astc", "bc"], decompressed: ["hdr"]},
	{name: "phone (ASTC and ETC2)", hide: ["compressed_texture_s3tc", "texture_compression_bptc", "texture_compression_rgtc"], pack: "etc2_astc", decompressed: ["hdr"]},
	{name: "phone with HDR ASTC", hide: ["compressed_texture_s3tc", "texture_compression_bptc", "texture_compression_rgtc"], hdrProfile: true, pack: "etc2_astc", decompressed: []},
];
if (bench) {
	const out = {};
	for (const [key, name] of [["card", "the card"], ["no_bptc", "no bptc"], ["hdr_astc", "phone with HDR ASTC"]]) {
		const device = key === "card" ? {name, gpu: true} : DEVICES.find((d) => d.name === name);
		const r = await run(device);
		if (!r.total || r.drawn === undefined) {
			console.log("FAIL: an incomplete run\n" + r.lines.slice(-20).join("\n"));
			process.exit(1);
		}
		out[key] = {load_ms: r.total.usec / 1000, first_frame_ms: r.drawn};
	}
	console.log("BENCH " + JSON.stringify(out));
	server.close();
	process.exit(0);
}
if (process.argv.includes("--gpu")) {
	DEVICES.unshift({name: "the card", gpu: true, pack: "bc", decompressed: []});
}

let failed = false;
const check = (name, pass, detail) => {
	console.log(`${pass ? "PASS" : "FAIL"} ${name} ${detail ?? ""}`);
	failed ||= !pass;
};
let reference;
for (const device of DEVICES) {
	const r = await run(device);
	console.log(`\n== ${device.name}: pack ${r.packs.join(",") || "none"}; features ${r.features}; ${r.warnings.length} decompressed`);
	for (const [name, load] of Object.entries(r.loads)) {
		console.log(`   ${name}: ${(load.usec / 1000).toFixed(1)} ms, ${load.bytes} bytes on the GPU (monitor ${load.monitor})`);
	}
	const gpu = Object.values(r.loads).reduce((sum, l) => sum + l.bytes, 0);
	console.log(`   total: ${r.total ? (r.total.usec / 1000).toFixed(1) + " ms, " + gpu + " bytes on the GPU (monitor " + r.total.bytes + ")" : "?"}; pixels ${JSON.stringify(r.pixels)}`);
	if (!r.total || !r.lines.some((l) => l.startsWith("GLCT DONE"))) {
		check(`${device.name}: finished`, false, r.lines.slice(-10).join(" | "));
		continue;
	}
	if (report) {
		continue;
	}
	check(`${device.name}: pack`, r.packs.length === 1 && r.packs[0].includes(`.textures_${device.pack}.`), r.packs.join(","));
	// 1024x1024 with mipmaps: about 0.7 to 1.4 MB compressed, 2.8 MB and up decompressed.
	for (const [name, load] of Object.entries(r.loads)) {
		const decompressed = device.decompressed.includes(name);
		check(`${device.name}: ${name} ${decompressed ? "decompressed" : "stays compressed"}`, decompressed === load.bytes > 2000000, `${load.bytes} bytes`);
		check(`${device.name}: ${name} monitor`, Math.abs(load.monitor - load.bytes) <= load.bytes * 0.01, `${load.monitor} against ${load.bytes}`);
	}
	check(`${device.name}: warnings`, r.warnings.length === device.decompressed.length, r.warnings.join(" | "));
	if (device.picks) {
		check(`${device.name}: choice for other projects`, String(r.picks) === String(device.picks), String(r.picks));
	}
	const errors = r.lines.filter((l) => /GL_INVALID|WebGL: INVALID|PAGEERROR|SCRIPT ERROR/.test(l));
	check(`${device.name}: no GL or script errors`, !errors.length, errors.slice(0, 3).join(" | "));
	reference ??= r.pixels;
	for (const [name, colors] of Object.entries(r.pixels)) {
		// SwiftShader has no HDR ASTC decoder, so the played HDR device draws its error colour.
		if (device.hdrProfile && name === "hdr") {
			continue;
		}
		const off = Math.max(...colors.flatMap((c, i) => c.map((v, j) => Math.abs(v - reference[name][i][j]))));
		check(`${device.name}: ${name} pixels`, off <= 8, `off by ${off}`);
	}
}
const written = JSON.parse(fs.readFileSync(path.join(site, "index.html"), "utf8").match(/"texturePacks":(\{(?:[^{}]|\{[^{}]*\})*\})/)[1]).bytes;
if (!report) {
	// The fixture's one HDR texture is 1398128 bytes of BC6H and 349568 of ASTC, and both decode to about 11 MB.
	check("exporter counts HDR ASTC apart", written.astc_hdr > 11000000 && written.astc_hdr < 11500000 && written.astc < 6000000, JSON.stringify(written));
}
server.close();
if (!report) {
	console.log(failed ? "gl_compressed_textures: FAIL" : "gl_compressed_textures: PASS");
}
process.exit(failed ? 1 : 0);
