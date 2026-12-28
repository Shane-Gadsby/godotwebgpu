#!/usr/bin/env python3
"""Writes the fixture project of the "Compile shaders while loading" tests (board task 382) into <dir>.

A Compatibility project whose first frames hitch: its main scene declares many things with their own shader programs
(StandardMaterial3D feature sets, custom spatial, canvas item and particle shaders, shadowed lights, 2D light), all hidden.
main.gd shows one stage every few frames and times every frame. Stage "fog" changes the Environment from code, which no
scene file declares: only a recording of the run (--gl-shader-record) knows it.
STATE_VARIANTS=1 in the environment adds a stage of materials that differ only in render state (texture filter, depth
draw mode), which have their own Shader resources and the same GLSL (board task 857). Off by default: the benchmark's
program list stays as it was.
MENU_FRAMES=<n> waits n frames before the first stage, as a game that shows its menu first (board task 854).
LATE_SHADER=1 adds a material whose shader is written by the script and whose mesh shows LATE_WAIT frames later (board
task 853): its programs can be started from the frame the code is set.
SSAO=1 switches ambient occlusion on, so that the last stage turns it off as it turns fog on (board task 954: the frame
waited for a compile). SSAO=pixels does the same, but the last stage only turns it off, with the picture stood still and
the readout hidden: the frame drawn with the stand-in program is compared with one drawn seconds later with its own
(printed as SSAOPIXELS, checked by run_browser.mjs --expect-same-pixels).
MOVING_LIGHT=1 adds a stage where a light moves in and out of the range of objects (board task 847). Off by default.
usage: make_project.py <dir>
"""

import os
import sys

out = sys.argv[1]
os.makedirs(out + "/shaders", exist_ok=True)
SSAO = os.environ.get("SSAO", "")

NOISE = """
float hash(vec3 p) { p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
float noise(vec3 x) {
	vec3 i = floor(x); vec3 f = fract(x); f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(hash(i + vec3(0,0,0)), hash(i + vec3(1,0,0)), f.x), mix(hash(i + vec3(0,1,0)), hash(i + vec3(1,1,0)), f.x), f.y),
			mix(mix(hash(i + vec3(0,0,1)), hash(i + vec3(1,0,1)), f.x), mix(hash(i + vec3(0,1,1)), hash(i + vec3(1,1,1)), f.x), f.y), f.z);
}
float fbm(vec3 p) { float a = 0.5; float v = 0.0; for (int i = 0; i < %d; i++) { v += a * noise(p); p = p * 2.02 + vec3(%d.7); a *= 0.5; } return v; }
"""


def spatial(n):
    # A material occlusion of its own, which the SSAO affects would change if a stand-in were given them.
    ao = "AO = 0.5; AO_LIGHT_AFFECT = 0.0;" if SSAO and n == 1 else ""
    return (
        "shader_type spatial;\n"
        + NOISE % (6 + n % 3, n)
        + f"""
uniform vec4 tint : source_color = vec4({0.2 + 0.1 * n}, 0.5, 0.8, 1.0);
void vertex() {{ VERTEX += NORMAL * fbm(VERTEX * {1.5 + n * 0.3}) * 0.08; }}
void fragment() {{
	float f = fbm(vec3(UV * {3 + n}.0, TIME * 0.1)) ;
	ALBEDO = tint.rgb * (0.4 + f) + vec3(fbm(NORMAL * {2 + n}.0)) * 0.2;
	ROUGHNESS = 0.3 + 0.5 * f; METALLIC = f > 0.5 ? 0.8 : 0.1;
	{"EMISSION = vec3(f * 0.3);" if n % 2 else ""}
	{"ALPHA = 0.7 + 0.3 * f;" if n % 3 == 0 else ""}
	{ao}
}}
"""
    )


def canvas(n):
    return (
        "shader_type canvas_item;\n"
        + NOISE % (6, n)
        + f"""
void fragment() {{
	float f = fbm(vec3(UV * {4 + n}.0, TIME * 0.2));
	COLOR = vec4(vec3(f, 1.0 - f, 0.5 + 0.1 * float({n})), 1.0) * texture(TEXTURE, UV);
}}
"""
    )


PARTICLE = (
    "shader_type particles;\n"
    + NOISE % (5, 3)
    + """
void start() { TRANSFORM[3].xyz = vec3(hash(vec3(float(INDEX))) - 0.5, 0.0, hash(vec3(float(INDEX) + 3.0)) - 0.5) * 2.0; VELOCITY = vec3(0.0, 1.0 + fbm(vec3(float(INDEX))), 0.0); }
void process() { VELOCITY.y -= 0.5 * DELTA; TRANSFORM[3].xyz += VELOCITY * DELTA; }
"""
)

for i in range(8):
    open(f"{out}/shaders/spatial{i}.gdshader", "w").write(spatial(i))
for i in range(3):
    open(f"{out}/shaders/canvas{i}.gdshader", "w").write(canvas(i))
open(f"{out}/shaders/particles0.gdshader", "w").write(PARTICLE)

ids = {"n": 1}
ext: list[str] = []
sub: list[str] = []
nodes = []


def ext_res(kind, path):
    ids["n"] += 1
    i = ids["n"]
    ext.append(f'[ext_resource type="{kind}" path="res://{path}" id="{i}"]')
    return i


def sub_res(kind, body, name=None):
    ids["n"] += 1
    sid = name or f"R{ids['n']}"
    sub.append(f'[sub_resource type="{kind}" id="{sid}"]\n{body}')
    return sid


script_id = ext_res("Script", "main.gd")
sphere = sub_res("SphereMesh", "radius = 0.5\nheight = 1.0\nradial_segments = 24\nrings = 12")
box = sub_res("BoxMesh", "size = Vector3(1, 1, 1)")
quad = sub_res("QuadMesh", "size = Vector2(1, 1)")
plane = sub_res("PlaneMesh", "size = Vector2(12, 12)")


def node(name, kind, parent=".", props=""):
    nodes.append(f'[node name="{name}" type="{kind}" parent="{parent}"]\n{props}'.rstrip())


nodes.append(f'[node name="Main" type="Node3D"]\nscript = ExtResource("{script_id}")')
node(
    "Camera3D",
    "Camera3D",
    props="transform = Transform3D(1, 0, 0, 0, 0.94, 0.34, 0, -0.34, 0.94, 0, 4.5, 9)\ncurrent = true",
)
sky_mat = sub_res("ProceduralSkyMaterial", "")
sky = sub_res("Sky", f'sky_material = SubResource("{sky_mat}")')
env = sub_res(
    "Environment",
    f'background_mode = 2\nsky = SubResource("{sky}")\nglow_enabled = true\ntonemap_mode = 3\nadjustment_enabled = true\nadjustment_contrast = 1.05'
    + (
        "\nssao_enabled = true\nssao_light_affect = 1.0\nssao_ao_channel_affect = 1.0\nssao_radius = 2.0\nssao_intensity = 8.0"
        if SSAO
        else ""
    ),
)
node("WorldEnvironment", "WorldEnvironment", props=f'environment = SubResource("{env}")')
node("Floor", "MeshInstance3D", props=f'mesh = SubResource("{plane}")')
node(
    "Sun",
    "DirectionalLight3D",
    props="transform = Transform3D(1, 0, 0, 0, 0.7, 0.7, 0, -0.7, 0.7, 0, 5, 0)\nshadow_enabled = true\ndirectional_shadow_mode = 2",
)

# A readout and a bar that moves every frame: a stall shows as a frozen bar and a red readout in a recording of the run.
node("Hud", "CanvasLayer")
node(
    "Panel",
    "ColorRect",
    "Hud",
    "offset_left = 0\noffset_top = 0\noffset_right = 960\noffset_bottom = 28\ncolor = Color(0, 0, 0, 0.7)",
)
node(
    "Readout",
    "Label",
    "Hud",
    'offset_left = 8\noffset_top = 2\noffset_right = 700\noffset_bottom = 26\ntext = "starting"',
)
node(
    "Bar",
    "ColorRect",
    "Hud",
    "offset_left = 0\noffset_top = 28\noffset_right = 40\noffset_bottom = 44\ncolor = Color(1, 0.9, 0.1, 1)",
)

stages = []  # (name, kind)


def stage3d(name):
    node(name, "Node3D", props="visible = false")
    stages.append(name)
    return name


std = [
    ("Plain", "albedo_color = Color(0.8, 0.3, 0.2, 1)"),
    (
        "Emissive",
        "emission_enabled = true\nemission = Color(1, 0.6, 0.1, 1)\nrim_enabled = true\nclearcoat_enabled = true\nmetallic = 0.7",
    ),
    ("Alpha", "transparency = 1\nalbedo_color = Color(0.2, 0.7, 1, 0.5)\nbillboard_mode = 1"),
    ("VertexColor", "shading_mode = 0\nvertex_color_use_as_albedo = true\nalbedo_color = Color(1, 1, 0.3, 1)"),
    (
        "Aniso",
        "anisotropy_enabled = true\nroughness = 0.3\nsubsurf_scatter_enabled = true\nbacklight_enabled = true\nbacklight = Color(0.5, 0.2, 0.2, 1)",
    ),
]
x = -6.0
for i, (name, body) in enumerate(std):
    stage3d("Std" + name)
    m = sub_res("StandardMaterial3D", body)
    node(
        "M",
        "MeshInstance3D",
        "Std" + name,
        f'transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, {x}, 1, 0)\nmesh = SubResource("{sphere}")\nmaterial_override = SubResource("{m}")',
    )
    x += 1.3
for i in range(8):
    stage3d(f"Spatial{i}")
    e = ext_res("Shader", f"shaders/spatial{i}.gdshader")
    m = sub_res("ShaderMaterial", f'shader = ExtResource("{e}")')
    node(
        "M",
        "MeshInstance3D",
        f"Spatial{i}",
        f'transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, {-5 + 1.4 * i}, 2.2, -1)\nmesh = SubResource("{sphere}")\nmaterial_override = SubResource("{m}")',
    )
stage3d("OmniShadow")
node(
    "L",
    "OmniLight3D",
    "OmniShadow",
    "transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 3, 2)\nshadow_enabled = true\nomni_range = 8.0\nlight_color = Color(1, 0.8, 0.6, 1)",
)
m = sub_res("StandardMaterial3D", "albedo_color = Color(0.6, 0.6, 0.9, 1)")
node(
    "M",
    "MeshInstance3D",
    "OmniShadow",
    f'transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 2)\nmesh = SubResource("{box}")\nmaterial_override = SubResource("{m}")',
)
stage3d("SpotShadow")
node(
    "L",
    "SpotLight3D",
    "SpotShadow",
    "transform = Transform3D(1, 0, 0, 0, 0, 1, 0, -1, 0, 3, 5, 0)\nshadow_enabled = true\nspot_range = 10.0",
)
node(
    "M",
    "MeshInstance3D",
    "SpotShadow",
    f'transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, 3, 1, 0)\nmesh = SubResource("{box}")',
)
stage3d("Particles")
pe = ext_res("Shader", "shaders/particles0.gdshader")
pm = sub_res("ShaderMaterial", f'shader = ExtResource("{pe}")')
node(
    "P",
    "GPUParticles3D",
    "Particles",
    f'amount = 64\nprocess_material = SubResource("{pm}")\ndraw_pass_1 = SubResource("{quad}")\nlifetime = 2.0',
)
for i in range(3):
    node(f"C{i}", "Node2D", props="visible = false")
    stages.append(f"C{i}")
    e = ext_res("Shader", f"shaders/canvas{i}.gdshader")
    m = sub_res("ShaderMaterial", f'shader = ExtResource("{e}")')
    node(
        "R",
        "ColorRect",
        f"C{i}",
        f'offset_left = {20 + 130 * i}\noffset_top = 20\noffset_right = {140 + 130 * i}\noffset_bottom = 140\nmaterial = SubResource("{m}")',
    )
node("Lit2D", "Node2D", props="visible = false")
stages.append("Lit2D")
node("L", "PointLight2D", "Lit2D", "position = Vector2(300, 300)\nshadow_enabled = true\nenergy = 1.0")
node("R", "ColorRect", "Lit2D", "offset_left = 250\noffset_top = 320\noffset_right = 350\noffset_bottom = 400")

if os.environ.get("STATE_VARIANTS") == "1":
    stage3d("StateVariants")
    states = [
        "texture_filter = 0",
        "texture_filter = 1",
        "texture_filter = 2",
        "texture_filter = 4",
        "depth_draw_mode = 1",
    ]
    for i, body in enumerate(states):
        m = sub_res("StandardMaterial3D", body + "\nalbedo_color = Color(0.4, 0.9, 0.5, 1)")
        node(
            f"M{i}",
            "MeshInstance3D",
            "StateVariants",
            f'transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, {-4 + 1.4 * i}, 3.4, 0)\nmesh = SubResource("{sphere}")\nmaterial_override = SubResource("{m}")',
        )

if SSAO:
    # Both draw in the transparent pass, after the opaque one that took the stand-in: a surface reading the depth texture,
    # whose unit the SSAO texture shares, and a faded copy of an opaque material, whose shader has an SSAO program.
    open(f"{out}/shaders/depth_read.gdshader", "w").write(
        "shader_type spatial;\nrender_mode unshaded;\nuniform sampler2D depth_tex : hint_depth_texture, filter_nearest;\n"
        "void fragment() { ALBEDO = vec3(fract(texture(depth_tex, SCREEN_UV).r * 200.0), 0.3, 0.6); ALPHA = 0.8; }\n"
    )
    depth_shader = ext_res("Shader", "shaders/depth_read.gdshader")
    depth_mat = sub_res("ShaderMaterial", f'shader = ExtResource("{depth_shader}")')
    node(
        "DepthRead",
        "MeshInstance3D",
        props=f'transform = Transform3D(2, 0, 0, 0, 2, 0, 0, 0, 2, -5, 1.2, 3)\nmesh = SubResource("{quad}")\nmaterial_override = SubResource("{depth_mat}")',
    )
    faded = sub_res("StandardMaterial3D", "albedo_color = Color(0.8, 0.3, 0.2, 1)")
    for name, x_pos, extra in [("Solid", 4.0, ""), ("Faded", 5.4, "\ntransparency = 0.5")]:
        node(
            name,
            "MeshInstance3D",
            props=f'transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, {x_pos}, 0.5, 3)\nmesh = SubResource("{sphere}")\nmaterial_override = SubResource("{faded}"){extra}',
        )
if os.environ.get("MOVING_LIGHT") == "1":
    # An omni light without a shadow sweeps along a row of objects that share three materials: each object goes in and
    # out of its range (board task 847).
    stage3d("MovingLight")
    mats = [
        sub_res(
            "StandardMaterial3D", f"albedo_color = Color(0.5, {0.3 + 0.2 * i}, 0.9, 1)\nroughness = {0.3 + 0.2 * i}"
        )
        for i in range(3)
    ]
    for i in range(9):
        mesh = sub_res("SphereMesh", "radius = 0.35\nheight = 0.7")
        node(
            f"M{i}",
            "MeshInstance3D",
            "MovingLight",
            f'transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, {-4 + i}, 0.5, 3)\nmesh = SubResource("{mesh}")\nmaterial_override = SubResource("{mats[i % 3]}")',
        )
    sweep = sub_res(
        "GDScript",
        'script/source = "extends OmniLight3D\\nvar t := 0\\nfunc _process(_delta):\\n\\tif is_visible_in_tree():\\n\\t\\tt += 1\\n\\t\\tposition.x = -5.0 + fmod(t * 0.1, 10.0)\\n"',
    )
    node(
        "L",
        "OmniLight3D",
        "MovingLight",
        f'transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, -5, 1.0, 3)\nomni_range = 1.2\nlight_energy = 3.0\nscript = SubResource("{sweep}")',
    )

tscn = f"[gd_scene load_steps={len(ext) + len(sub) + 1} format=3]\n\n"
tscn += "\n".join(ext) + "\n\n" + "\n\n".join(sub) + "\n\n" + "\n\n".join(nodes) + "\n"
open(out + "/main.tscn", "w").write(tscn)

open(out + "/project.godot", "w").write("""config_version=5

[application]
config/name="Shader warm-up fixture"
run/main_scene="res://main.tscn"
run/max_fps=0

[display]
window/size/viewport_width=960
window/size/viewport_height=540
window/vsync/vsync_mode=0

[rendering]
renderer/rendering_method="gl_compatibility"
renderer/rendering_method.mobile="gl_compatibility"
renderer/rendering_method.web="gl_compatibility"
shader_compiler/shader_cache/enabled=false
textures/vram_compression/import_s3tc_bptc=true
textures/vram_compression/import_etc2_astc=true
""")

main_gd = (
    """extends Node3D
## Shows one stage every STEP frames and times every frame. The last stage changes the Environment from code, which no
## scene file declares.

const STEP := 8
const STAGES := __STAGES__
const TAIL := 40
const STEADY := 300
const MENU := __MENU__

const LATE_SHADER := __LATE_SHADER__
const LATE_WAIT := 12
const SSAO_PIXELS := __SSAO_PIXELS__
var _late: MeshInstance3D
var _frame := 0
var _last := 0
var _times: Array[float] = []
var _stage_frames: Array[int] = []
var _reported := false
var _steady: Array[float] = []

func _ready() -> void:
	_stage_frames.resize(STAGES.size() + 1)

func _now() -> float:
	return Time.get_ticks_usec() / 1000.0

func _process(_delta: float) -> void:
	var now := _now()
	if _frame == 0:
		var js := ""
		if OS.has_feature("web"):
			js = str(JavaScriptBridge.eval("performance.now()"))
		print("FIRSTFRAME engine_ms=", now, " page_ms=", js)
	else:
		_times.append(now - _last)
	_last = now
	_hud(now)
	var played := _frame - MENU
	var step_index := played / STEP
	if played == 0:
		print("STAGES")
	if played >= 0 and played % STEP == 0 and step_index < STAGES.size():
		var s: Node = get_node_or_null(STAGES[step_index])
		if s:
			s.visible = true
		_stage_frames[step_index] = _frame
	elif played == STAGES.size() * STEP:
		# Not in any scene file: only a recording of the run knows these programs.
		var env: Environment = $WorldEnvironment.environment
		if SSAO_PIXELS:
			env.ssao_enabled = false
			_compare_ssao_off()
		else:
			env.fog_enabled = true
			env.fog_density = 0.02
			env.ssao_enabled = false
		_stage_frames[STAGES.size()] = _frame
	if SSAO_PIXELS and played == STAGES.size() * STEP - 6:
		# Nothing moves from here on, so that two frames can be compared.
		Engine.time_scale = 0.0
		$Hud.visible = false
	elif SSAO_PIXELS and played == STAGES.size() * STEP - 1:
		_capture_ssao_on()
	if LATE_SHADER and played == STAGES.size() * STEP + 4:
		var shader := Shader.new()
		shader.code = "shader_type spatial;\\nuniform float late_shader_mark = 0.5;\\nvoid fragment() { ALBEDO = vec3(late_shader_mark, fract(UV.x * 7.0), 0.2); }"
		var material := ShaderMaterial.new()
		material.shader = shader
		_late = MeshInstance3D.new()
		_late.mesh = SphereMesh.new()
		_late.material_override = material
		_late.position = Vector3(0, 3, 2)
		_late.visible = false
		add_child(_late)
	elif LATE_SHADER and played == STAGES.size() * STEP + 4 + LATE_WAIT:
		_late.visible = true
	_frame += 1
	if played > STAGES.size() * STEP + TAIL and not _reported and not (SSAO_PIXELS and not _compared):
		_reported = true
		_report()
	elif _reported and _times.size() > 0:
		_steady.append(_times[_times.size() - 1])
		if _steady.size() >= STEADY:
			_steady_report()

var _picture_on: Image
var _compared := false

func _picture() -> Image:
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()

func _capture_ssao_on() -> void:
	_picture_on = await _picture()

func _compare_ssao_off() -> void:
	var first := await _picture() # The frame that turned it off: drawn with the stand-in.
	var first_frame := _frame
	await get_tree().create_timer(5.0, true, false, true).timeout
	var late := await _picture()
	print("SSAOPIXELS ", JSON.stringify({
		"on_vs_late": _differing(_picture_on, late), "off_vs_late": _differing(first, late),
		"size": [late.get_width(), late.get_height()], "frames_between": _frame - first_frame,
	}))
	_compared = true

# Pixels with a channel more than 2/255 apart.
func _differing(a: Image, b: Image) -> int:
	var x := a.get_data()
	var y := b.get_data()
	var channels := x.size() / (a.get_width() * a.get_height())
	var count := 0
	for i in range(0, x.size(), channels):
		if absi(x[i] - y[i]) > 2 or absi(x[i + 1] - y[i + 1]) > 2 or absi(x[i + 2] - y[i + 2]) > 2:
			count += 1
	return count

var _hud_worst := 0.0
func _hud(now: float) -> void:
	var dt := 0.0 if _times.is_empty() else _times[_times.size() - 1]
	_hud_worst = maxf(_hud_worst, dt) if _frame > 2 else 0.0
	var label: Label = get_node_or_null("Hud/Readout")
	if label:
		label.text = "frame %d   dt %.0f ms   worst %.0f ms   stage %s" % [_frame, dt, _hud_worst, STAGES[mini(_frame / STEP, STAGES.size() - 1)]]
		label.modulate = Color(1, 0.3, 0.3) if dt > 30.0 else Color.WHITE
	var bar: Control = get_node_or_null("Hud/Bar")
	if bar:
		bar.position.x = fmod(_frame * 6.0, 900.0)

func _steady_report() -> void:
	var s := _steady.duplicate()
	s.sort()
	print("STEADY ", JSON.stringify({"frames": s.size(), "median_ms": s[s.size() / 2], "mean_ms": _mean(s), "p95_ms": s[int(s.size() * 0.95)]}))
	_steady = []
	_steady.resize(0)
	set_process(false)
	if not OS.has_feature("web"):
		get_tree().quit()

func _mean(a: Array) -> float:
	var t := 0.0
	for x in a:
		t += x
	return t / a.size()

func _report() -> void:
	var sorted := _times.duplicate()
	sorted.sort()
	var median: float = sorted[sorted.size() / 2]
	var hitches := 0
	var worst := 0.0
	var first_hitch := 0.0
	for t in _times:
		if t > maxf(median * 2.5, 30.0):
			hitches += 1
			first_hitch += t - median
		worst = maxf(worst, t)
	print("RESULT ", JSON.stringify({
		"frames": _times.size(), "median_ms": median, "worst_ms": worst, "hitches": hitches, "hitch_excess_ms": first_hitch,
		"times": _times, "stage_frames": _stage_frames, "stages": STAGES,
	}))
"""
    .replace("__MENU__", str(int(os.environ.get("MENU_FRAMES", "0"))))
    .replace("__SSAO_PIXELS__", "true" if SSAO == "pixels" else "false")
    .replace("__LATE_SHADER__", "true" if os.environ.get("LATE_SHADER") == "1" else "false")
    .replace("__STAGES__", "[" + ", ".join(f'"{s}"' for s in stages) + "]")
)
open(out + "/main.gd", "w").write(main_gd)
print("wrote", out, "with", len(stages), "stages")
