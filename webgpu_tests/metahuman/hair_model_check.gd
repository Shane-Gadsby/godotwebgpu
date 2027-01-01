extends SceneTree

# The hair model (modules/metahuman/shaders/metahuman_hair_model_inc.glsl, which the ribbons, the shell and the
# strand pass all take) gives back no more light than it receives: its albedo, the light leaving one fibre over
# the whole sphere as a share of the light arriving, is integrated on the GPU for colors from black to white,
# angles from face on to grazing and hair counts from none to sixteen, with the first highlight at its strongest.
# Needs no MetaHuman.
#
#   godot --path <project> --rendering-driver vulkan -s hair_model_check.gd -- <metahuman_hair_model_inc.glsl>

const COLORS: Array[Vector3] = [Vector3(0.012, 0.009, 0.007), Vector3(0.13, 0.065, 0.03), Vector3(0.6, 0.4, 0.2), Vector3(0.95, 0.95, 0.95), Vector3(1, 1, 1)]
const ANGLES: Array[float] = [0.0, 0.4, 0.8, 1.2, 1.45]
const COUNTS: Array[float] = [0.0, 0.5, 1.0, 3.0, 8.0, 16.0]

const SOURCE := """#version 450
#define PI 3.14159265359
layout(local_size_x = 1) in;
layout(set = 0, binding = 0, std430) restrict buffer Data {
	vec4 cases[]; // xyz color in, w albedo out; then angle, count.
};
%s
void main() {
	uint i = gl_GlobalInvocationID.x;
	vec3 color = cases[i * 2u].xyz;
	float theta_i = cases[i * 2u + 1u].x;
	float n = cases[i * 2u + 1u].y;
	vec3 u = vec3(1.0, 0.0, 0.0);
	vec3 l = vec3(sin(theta_i), cos(theta_i), 0.0);
	const int LONGITUDES = 180;
	const int AZIMUTHS = 180;
	vec3 sum = vec3(0.0);
	for (int j = 0; j < LONGITUDES; j++) {
		float theta_r = (float(j) + 0.5) / float(LONGITUDES) * PI - 0.5 * PI;
		for (int k = 0; k < AZIMUTHS; k++) {
			float phi = (float(k) + 0.5) / float(AZIMUTHS) * 2.0 * PI - PI;
			vec3 v = vec3(sin(theta_r), cos(theta_r) * cos(phi), cos(theta_r) * sin(phi));
			vec3 direct_tt;
			// Times cos theta_r for the light leaving the fibre's side, and again for the solid angle.
			sum += hair_scattering(u, l, v, color, 0.4, 0.8, 0.35, n, 0.0, direct_tt) * cos(theta_r) * cos(theta_r);
		}
	}
	sum *= (PI / float(LONGITUDES)) * (2.0 * PI / float(AZIMUTHS)) / cos(theta_i);
	cases[i * 2u].w = max(sum.r, max(sum.g, sum.b));
}
"""

var failures := 0


func _report(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func _initialize() -> void:
	var rd := RenderingServer.create_local_rendering_device()
	var source := RDShaderSource.new()
	source.source_compute = SOURCE % FileAccess.get_file_as_string(OS.get_cmdline_user_args()[0])
	var spirv := rd.shader_compile_spirv_from_source(source)
	if spirv.compile_error_compute:
		_report(false, "the model compiles: " + spirv.compile_error_compute)
		quit(1)
		return
	var cases := PackedFloat32Array()
	for c in COLORS:
		for angle in ANGLES:
			for n in COUNTS:
				cases.append_array([c.x, c.y, c.z, 0.0, angle, n, 0.0, 0.0])
	var bytes := cases.to_byte_array()
	var buffer := rd.storage_buffer_create(bytes.size(), bytes)
	var uniform := RDUniform.new()
	uniform.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
	uniform.add_id(buffer)
	var shader := rd.shader_create_from_spirv(spirv)
	var pipeline := rd.compute_pipeline_create(shader)
	var uniforms := rd.uniform_set_create([uniform], shader, 0)
	var list := rd.compute_list_begin()
	rd.compute_list_bind_compute_pipeline(list, pipeline)
	rd.compute_list_bind_uniform_set(list, uniforms, 0)
	rd.compute_list_dispatch(list, cases.size() / 8, 1, 1)
	rd.compute_list_end()
	rd.submit()
	rd.sync()
	var out := rd.buffer_get_data(buffer).to_float32_array()
	var i := 0
	for c in COLORS:
		var most := 0.0
		var line := ""
		for angle in ANGLES:
			for n in COUNTS:
				var albedo := out[i * 8 + 3]
				most = maxf(most, albedo)
				if n == 0.0 or n == 1.0:
					line += " %s/%s %.3f" % [angle, n, albedo]
				i += 1
		print("INFO color %s at angle/count:%s" % [c, line])
		_report(most <= 1.0 and most > 0.0, "color %s gives back at most %.3f of the light (no more than 1)" % [c, most])
	print("DONE failures=%d" % failures)
	quit(1 if failures > 0 else 0)
