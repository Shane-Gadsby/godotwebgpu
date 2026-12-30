extends SceneTree
# WaterSurface3D.receive_fog (found by board task 1208): the same sea in thick red fog, with the property on and off.
# On, the far water is hazed red like everything else. Off, it keeps its own colour.

var sea: WaterSurface3D
var frame := 0
var shots: Array[Color] = []


func _initialize() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.1, 0.2, 0.3)
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.fog_enabled = true
	env.fog_light_color = Color(1.0, 0.0, 0.0)
	env.fog_density = 0.05
	env.fog_sky_affect = 0.0
	var world := WorldEnvironment.new()
	world.environment = env
	root.add_child(world)
	sea = WaterSurface3D.new()
	sea.time_scale = 0.0
	root.add_child(sea)
	var cam := Camera3D.new()
	cam.position = Vector3(0.0, 5.0, 0.0)
	cam.rotation_degrees = Vector3(-10.0, 0.0, 0.0)
	root.add_child(cam)


func _process(_delta: float) -> bool:
	frame += 1
	if frame != 30 and frame != 60:
		return false
	# The middle of the picture: water about 30 m away.
	var img := root.get_texture().get_image()
	img = img.get_region(Rect2i(img.get_width() / 4, img.get_height() * 9 / 20, img.get_width() / 2, img.get_height() / 5))
	img.convert(Image.FORMAT_RGBF)
	img.resize(1, 1, Image.INTERPOLATE_LANCZOS)
	shots.append(img.get_pixel(0, 0))
	sea.receive_fog = false
	if shots.size() < 2:
		return false
	var red_on := shots[0].r - shots[0].b
	var red_off := shots[1].r - shots[1].b
	var hazed := red_on > 0.3
	var clear := red_off < 0.1
	print("CHECK receive_fog on: red over blue %.3f (above 0.3) %s" % [red_on, "ok" if hazed else "FAIL"])
	print("CHECK receive_fog off: red over blue %.3f (below 0.1) %s" % [red_off, "ok" if clear else "FAIL"])
	print("RESULT water_fog %s" % ("PASS" if hazed and clear else "FAIL"))
	quit(0 if hazed and clear else 1)
	return true
