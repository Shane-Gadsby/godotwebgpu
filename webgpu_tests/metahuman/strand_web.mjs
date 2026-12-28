// The strand hair pass in a WebGPU export (task 1163): the export's shader bake holds the pass's shaders when
// rendering/hair/strand_pass is on, so none compiles in the running game, and holds none of them when it is off.
// Runs headed system Chrome on the real card.
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node strand_web.mjs --project <run.sh's work/strands>
//       [--template <godot.web.template_release...dlink.zip>]
//
// PLAYWRIGHT_DIR=<node_modules> as for the other harnesses. EDITOR_BIN overrides the editor, OUT=<dir> keeps the
// exports, logs and pictures.

import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, "../..");
const arg = (name, fallback) => {
	const i = process.argv.indexOf(name);
	return i >= 0 ? path.resolve(process.argv[i + 1]) : fallback;
};
const editor = process.env.EDITOR_BIN ?? path.join(ROOT, "bin/godot.linuxbsd.editor.x86_64");
const template = arg("--template", path.join(ROOT, "bin/godot.web.template_release.wasm32.nothreads.dlink.zip"));
const source = arg("--project", path.join(HERE, "work/strands"));
for (const needed of [editor, template, path.join(source, "MH/head.dna")]) {
	if (!fs.existsSync(needed)) {
		throw new Error("missing " + needed);
	}
}

const work = fs.mkdtempSync(path.join(os.tmpdir(), "strand-web-"));
const out = path.resolve(process.env.OUT ?? work);
fs.mkdirSync(out, {recursive: true});
const STRAND_SHADERS = ["MetahumanStrandRasterShaderRD", "MetahumanStrandResolveShaderRD", "MetahumanStrandSolidShaderRD", "MetahumanStrandUpsampleShaderRD", "MetahumanStrandShadowShaderRD", "StrandHairCompositeShaderRD"];

// A copy of the project with its own editor settings and caches: what one has been exported as before does not
// reach the next, unless an export is made in the same copy on purpose.
const copyProject = (name) => {
	const project = path.join(work, name);
	fs.cpSync(source, project, {recursive: true});
	fs.rmSync(path.join(project, ".godot/exported"), {recursive: true, force: true});
	setUp(project);
	return project;
};
const setUp = (project) => {
fs.writeFileSync(path.join(project, "web_main.gd"), `extends Node3D

var frame := 0
var hair: MetaHumanStrandHair
var center: Vector3

func _ready() -> void:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.5, 0.5, 0.5)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.4, 0.4, 0.4)
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-30, 30, 0)
	add_child(light)
	var character: Node3D = (load("res://MH/head.dna") as PackedScene).instantiate()
	add_child(character)
	for node in character.find_children("*_strand_pass", "MetaHumanStrandHair", true, false):
		if not node.face_hair:
			hair = node
	center = hair.get_strand_transform() * hair.strand_data.get_aabb().get_center()
	var camera := Camera3D.new()
	camera.fov = 30
	add_child(camera)
	camera.look_at_from_position(center + Vector3(0.45, 0.05, 0.85), center + Vector3(0, -0.02, 0))

# Each of the resolve's variants in turn: neither, an area light, a probe, both.
func _process(_delta: float) -> void:
	frame += 1
	if frame == 30 or frame == 90:
		var light := AreaLight3D.new()
		light.name = "Area"
		light.area_size = Vector2(0.5, 0.5)
		add_child(light)
		light.look_at_from_position(center + Vector3(-0.5, 0.3, 0.6), center)
	if frame == 60:
		get_node("Area").free()
		var probe := ReflectionProbe.new()
		probe.size = Vector3(4, 4, 4)
		probe.ambient_mode = ReflectionProbe.AMBIENT_COLOR
		probe.ambient_color = Color(1, 0.3, 0.3)
		add_child(probe)
		probe.global_position = center
	if frame == 120:
		print("STRANDWEB done, strand pass active: ", hair.is_strand_pass_active())
`);
fs.writeFileSync(path.join(project, "web_main.tscn"), `[gd_scene load_steps=2 format=3]

[ext_resource type="Script" path="res://web_main.gd" id="1"]

[node name="Main" type="Node3D"]
script = ExtResource("1")
`);
let settings = fs.readFileSync(path.join(project, "project.godot"), "utf8");
settings = settings.includes("run/main_scene") ? settings.replace(/run\/main_scene=.*/, 'run/main_scene="res://web_main.tscn"') : settings.replace("[application]", '[application]\nrun/main_scene="res://web_main.tscn"');
fs.writeFileSync(path.join(project, "project.godot"), settings);
fs.writeFileSync(path.join(project, "export_presets.cfg"), `[preset.0]

name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
exclude_filter="MH/Clothing/*,MH/Geometry/*,MH/*.json,MH/body.dna,*.gdshader.bak"
export_path="index.html"
script_export_mode=1

[preset.0.options]

custom_template/release="${template}"
variant/extensions_support=true
variant/thread_support=false
html/export_icon=false
html/canvas_resize_policy=1
shader_baker/enabled=true
`);
};

const exportTo = (project, site, strands) => {
	const settings = fs.readFileSync(path.join(project, "project.godot"), "utf8");
	fs.writeFileSync(path.join(project, "project.godot"), settings.replace(/hair\/strand_pass=.*/, "hair/strand_pass=" + strands));
	const env = {...process.env, XDG_CONFIG_HOME: project + ".xdg/c", XDG_DATA_HOME: project + ".xdg/d", XDG_CACHE_HOME: project + ".xdg/k"};
	fs.mkdirSync(site, {recursive: true});
	// Not headless: the export bakes shaders, which takes a RenderingDevice.
	const log = execFileSync(editor, ["--rendering-driver", "vulkan", "--audio-driver", "Dummy", "--path", project, "--export-release", "Web", path.join(site, "index.html")], {env, encoding: "utf8"});
	fs.writeFileSync(site + ".export.log", log);
};
// The names of the strand shaders a site's packs hold (a pack's directory has its files' paths in the clear).
const baked = (site) => {
	const found = new Set();
	for (const file of fs.readdirSync(site).filter((f) => /\.(pck|bin)$/.test(f))) {
		const bytes = fs.readFileSync(path.join(site, file));
		for (const name of STRAND_SHADERS) {
			if (bytes.includes(name)) {
				found.add(name);
			}
		}
	}
	return [...found];
};
const sizes = (site) => Object.fromEntries(fs.readdirSync(site).sort().map((f) => [f, fs.statSync(path.join(site, f)).size]));

let failed = false;
const check = (ok, what) => {
	failed ||= !ok;
	console.log(`${ok ? "PASS" : "FAIL"} ${what}`);
};

const offBefore = path.join(out, "off_before");
const on = path.join(out, "on");
const offAfter = path.join(out, "off_after");
const fresh = copyProject("off");
exportTo(fresh, offBefore, false);
const reused = copyProject("on");
exportTo(reused, on, true);
exportTo(reused, offAfter, false);
check(baked(on).length === STRAND_SHADERS.length, `an export with strand hair bakes the pass's shaders (${baked(on).join(", ") || "none"})`);
check(baked(offBefore).length === 0 && baked(offAfter).length === 0, `an export without bakes none of them, before and after one with (${baked(offAfter).join(", ") || "none"})`);
check(JSON.stringify(sizes(offBefore)) === JSON.stringify(sizes(offAfter)), "an export without is not a byte larger after one with");
console.log("sizes without: " + JSON.stringify(sizes(offBefore)));
console.log("sizes without, after one with: " + JSON.stringify(sizes(offAfter)));
console.log("sizes with: " + JSON.stringify(sizes(on)));

const TYPES = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm"};
const server = http.createServer((request, response) => {
	const file = path.join(on, decodeURIComponent(new URL(request.url, "http://x").pathname));
	if (!fs.existsSync(file) || !fs.statSync(file).isFile()) {
		response.writeHead(404).end();
		return;
	}
	response.writeHead(200, {"Content-Type": TYPES[path.extname(file)] ?? "application/octet-stream"});
	if (file.endsWith("index.html")) {
		// Verbose, so that a shader that is not in the bake is named.
		response.end(fs.readFileSync(file, "utf8").replace('"args":[]', '"args":["--verbose"]'));
		return;
	}
	fs.createReadStream(file).pipe(response);
});
await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
const browser = await launchChrome({mode: "real"});
const page = await browser.newPage({viewport: {width: 960, height: 540}});
const lines = [];
page.on("console", (m) => lines.push(m.text()));
page.on("pageerror", (e) => lines.push("pageerror: " + e.message));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
const end = Date.now() + 180000;
while (Date.now() < end && !lines.some((l) => l.startsWith("STRANDWEB done"))) {
	await page.waitForTimeout(250);
}
await page.waitForTimeout(1000);
await page.locator("canvas").screenshot({path: path.join(out, "web.png")});
await browser.close();
server.close();
fs.writeFileSync(path.join(out, "browser.log"), lines.join("\n"));
const misses = lines.filter((l) => l.includes("Shader cache miss"));
const strandMisses = misses.filter((l) => STRAND_SHADERS.some((name) => l.includes(name)));
const errors = lines.filter((l) => /^(pageerror|ERROR|USER ERROR|SCRIPT ERROR)|WebGPU.*(error|invalid)/i.test(l));
check(lines.includes("STRANDWEB done, strand pass active: true"), "the game runs with the strand pass active");
check(lines.some((l) => l.includes("SHA256")), "the game's log is verbose");
check(strandMisses.length === 0, `no strand shader is compiled at run time (${strandMisses.length} missed: ${strandMisses.join("; ")}; ${misses.length} misses in all)`);
check(errors.length === 0, "no errors: " + errors.slice(0, 5).join(" | "));
console.log("exports, logs and picture: " + out);
process.exit(failed ? 1 : 0);
