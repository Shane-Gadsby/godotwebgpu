extends Node3D
# Uses, one a stage, the shaders the engine only makes while a game runs (webgpu_notes/TASKS.md, task 1207): Trail3D, the
# weather's rain, lens drops and spray, the HtmlView painter, the 3D quad and its blit, the colour vision filter and camera
# local exposure, water (with and
# without fog, and from below), sand made by a script, heightmap terrain, LightBeam2D, a CSS shader and the quad of an item dragged off a 3D quad (task 1208), plus the depth writing every WebGPU game makes at startup. A shader missing from the export's bake is
# compiled from GLSL when it is first needed, and the engine's verbose log says "Shader cache miss" for it.

const PAGE := """
<style>
body { margin: 0; background: #202838; color: #fff; font: 16px sans-serif; }
.box { position: absolute; width: 180px; height: 110px; padding: 8px; box-sizing: border-box; }
#a { left: 10px; top: 10px; background: #345; }
#b { left: 210px; top: 10px; border: 3px dashed #fc0; background: #543; box-shadow: 4px 6px 8px #000; }
#c { left: 410px; top: 10px; overflow: hidden; border-radius: 24px; background: #264; }
#c div { width: 300px; height: 40px; background: #f80; }
#d { left: 610px; top: 10px; background: linear-gradient(#f0a, #0af); -webkit-mask-image: linear-gradient(#000, transparent); mask-image: linear-gradient(#000, transparent); }
#e { left: 10px; top: 150px; background: #a33; filter: blur(3px); }
#f { left: 210px; top: 150px; background: rgba(255, 255, 255, 0.2); backdrop-filter: blur(6px); }
#g { left: 410px; top: 150px; background: #3a6; mix-blend-mode: multiply; }
#h { left: 610px; top: 150px; background: #66d; transform: perspective(300px) rotateY(35deg); }
#bg { position: absolute; left: 390px; top: 130px; width: 440px; height: 140px; background: linear-gradient(90deg, #fa0, #0af); }
</style>
<div id="bg"></div>
<div class="box" id="a">plain text</div>
<div class="box" id="b">border and shadow</div>
<div class="box" id="c">rounded clip<div>child</div></div>
<div class="box" id="d">mask layer</div>
<div class="box" id="e">filter</div>
<div class="box" id="f">backdrop</div>
<div class="box" id="g">blend</div>
<div class="box" id="h">projection</div>
"""

const STAGE_FRAMES := 30
const STAGES := ["trail_billboard", "trail_billboard_additive", "trail_local", "trail_local_additive", "weather_rain", "weather_lens", "spray", "html_painter", "html_view_3d", "html_view_3d_blit", "color_vision", "local_exposure", "water", "water_no_fog", "underwater", "sand", "terrain", "light_beam", "css_shader", "drag"]

@export var attributes: CameraAttributes

var camera: Camera3D
var frame := 0
var stage := -1
var last := 0
var times := {}
var movers: Array[Node3D] = []
var html: HtmlView
var quad: HtmlView3D
var weather: Weather3D
var water: WaterSurface3D
var scratch: Node
var dragged := false

func _ready() -> void:
	camera = Camera3D.new()
	camera.position = Vector3(0, 1, 5)
	add_child(camera)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_SKY
	env.environment.sky = Sky.new()
	env.environment.sky.sky_material = ProceduralSkyMaterial.new()
	add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var cube := MeshInstance3D.new()
	cube.mesh = BoxMesh.new()
	add_child(cube)
	last = Time.get_ticks_usec()

func _trail(mode_billboard: bool, additive: bool, x: float) -> void:
	var holder := Node3D.new()
	add_child(holder)
	var t := Trail3D.new()
	t.mesh_alignment = Trail3D.MESH_ALIGNMENT_BILLBOARD if mode_billboard else Trail3D.MESH_ALIGNMENT_LOCAL
	t.material_mode = Trail3D.MATERIAL_MODE_ADD if additive else Trail3D.MATERIAL_MODE_MIX
	t.width = 0.3
	holder.position.x = x
	holder.add_child(t)
	movers.append(holder)

func _start(name: String) -> void:
	print("STAGE ", name)
	match name:
		"trail_billboard": _trail(true, false, -2.0)
		"trail_billboard_additive": _trail(true, true, -1.0)
		"trail_local": _trail(false, false, 1.0)
		"trail_local_additive": _trail(false, true, 2.0)
		"weather_rain":
			weather = Weather3D.new()
			weather.lens_drops_enabled = false
			add_child(weather)
			var p := WeatherPreset.new()
			p.rain_intensity = 1.0
			p.lens_drops = 1.0
			p.wetness = 1.0
			weather.preset = p
		"weather_lens":
			weather.lens_drops_enabled = true
		"spray":
			var spray := VehicleSpray3D.new()
			add_child(spray)
			spray.position = Vector3(-1, 0, 1)
			spray.set_vehicle_velocity(Vector3(0, 0, -30))
		"html_painter":
			html = HtmlView.new()
			html.size = Vector2(1280, 720)
			add_child(html)
			html.load_html_string(PAGE)
		"html_view_3d":
			quad = HtmlView3D.new()
			quad.mipmaps = false
			add_child(quad)
			quad.position = Vector3(0, 1.5, 1)
			quad.load_html_string("<body style='background:#832;color:#fff'>quad</body>")
		"html_view_3d_blit":
			quad.mipmaps = true
			quad.load_html_string("<body style='background:#283;color:#fff'>quad mip</body>")
		"color_vision":
			html.color_vision = HtmlView.COLOR_VISION_PROTANOPIA
		"local_exposure":
			camera.attributes = attributes
		"water":
			_clear()
			water = load("res://water.tscn").instantiate()
			water.position.y = -0.5
			add_child(water)
		"water_no_fog":
			water.receive_fog = false
		"underwater":
			camera.position.y = -2.0
		"sand":
			camera.position.y = 1.0
			water.queue_free()
			# A material made by a script: no saved resource of the project holds its shader.
			_clear()
			var plane := PlaneMesh.new()
			plane.size = Vector2(4, 4)
			plane.material = SandMaterial3D.new()
			scratch = MeshInstance3D.new()
			scratch.mesh = plane
			add_child(scratch)
		"terrain":
			_swap("res://terrain.tscn")
			scratch.position = Vector3(-64, -5, -100)
		"light_beam":
			_swap("res://beam.tscn")
		"css_shader":
			_clear()
			html = HtmlView.new()
			html.size = Vector2(640, 360)
			add_child(html)
			html.load_html_string("<div style='width:200px;height:100px;-godot-material:url(res://fx.gdshader)'>css</div>")
			scratch = html
		"drag":
			_clear()
			_drag()

# Frees what the stage before made.
func _clear() -> void:
	if scratch:
		scratch.queue_free()
		scratch = null

func _swap(path: String) -> void:
	_clear()
	scratch = load(path).instantiate()
	add_child(scratch)

# A ray straight at a position of the quad's page.
func _point_at(page: Vector2) -> void:
	quad.pointer_move(1, quad.page_to_world(page) + Vector3(0, 0, 3), Vector3(0, 0, -1))

# Picks a card up on the 3D quad and drags it off the panel, which shows it on a quad of its own in the world.
func _drag() -> void:
	quad.load_html_string("<body style='margin:0;background:#222'><div draggable='true' style='position:absolute;left:50px;top:50px;width:100px;height:60px;background:#c93'>card</div></body>")
	for i: int in 5:
		await get_tree().process_frame
	_point_at(Vector2(100, 80))
	quad.pointer_button(1, MOUSE_BUTTON_LEFT, true)
	_point_at(Vector2(100, 160))
	await get_tree().process_frame
	quad.pointer_move(1, camera.global_position, Vector3(0.6, 0.1, -1).normalized())
	for i: int in 5:
		await get_tree().process_frame
	dragged = quad.get_drag_route(1).get("ghost_quad") != null
	print("DRAG ghost ", dragged)
	quad.pointer_button(1, MOUSE_BUTTON_LEFT, false)

func _process(_delta: float) -> void:
	var now := Time.get_ticks_usec()
	var ms := snappedf((now - last) / 1000.0, 0.1)
	last = now
	for i: int in movers.size():
		movers[i].position.y = sin(frame * 0.2 + i)
	var key: String = "warmup" if stage < 0 else STAGES[stage]
	if not times.has(key):
		times[key] = []
	times[key].append(ms)
	frame += 1
	if frame % STAGE_FRAMES == 0:
		stage += 1
		if stage >= STAGES.size():
			set_process(false)
			var text := JSON.stringify({"stages": times.keys(), "dragged": dragged})
			print("BAKE_RESULT ", text)
			if OS.has_feature("web"):
				JavaScriptBridge.eval("window.BAKE_RESULT = " + JSON.stringify(text) + "; window.BAKE_DONE = true;")
			else:
				get_tree().quit()
			return
		_start(STAGES[stage])
