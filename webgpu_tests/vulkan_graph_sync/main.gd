extends Node
# Two readers of one written buffer. The first recorded one also waits for a transfer chain, so the graph puts the
# second one in an earlier level, where nothing made the write visible to it.
var rd: RenderingDevice

func make(src: String) -> Array:
	var s := RDShaderSource.new()
	s.source_compute = src
	var shader := rd.shader_create_from_spirv(rd.shader_compile_spirv_from_source(s))
	return [shader, rd.compute_pipeline_create(shader)]

func uset(shader: RID, buffers: Array) -> RID:
	var u := []
	for i in buffers.size():
		var x := RDUniform.new()
		x.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
		x.binding = i
		x.add_id(buffers[i])
		u.append(x)
	return rd.uniform_set_create(u, shader, 0)

func dispatch(p: Array, buffers: Array) -> void:
	var l := rd.compute_list_begin()
	rd.compute_list_bind_compute_pipeline(l, p[1])
	rd.compute_list_bind_uniform_set(l, uset(p[0], buffers), 0)
	rd.compute_list_dispatch(l, 1, 1, 1)
	rd.compute_list_end()

func _ready() -> void:
	rd = RenderingServer.create_local_rendering_device()
	var head := "#version 450\nlayout(local_size_x = 64) in;\n"
	var write := make(head + "layout(set=0,binding=0,std430) restrict writeonly buffer A { uint a[]; };\nvoid main() { a[gl_GlobalInvocationID.x] = 7u; }")
	var read1 := make(head + "layout(set=0,binding=0,std430) restrict readonly buffer A { uint a[]; };\nlayout(set=0,binding=1,std430) restrict readonly buffer C { uint c[]; };\nlayout(set=0,binding=2,std430) restrict writeonly buffer D { uint d[]; };\nvoid main() { uint i = gl_GlobalInvocationID.x; d[i] = a[i] + c[i]; }")
	var read2 := make(head + "layout(set=0,binding=0,std430) restrict readonly buffer A { uint a[]; };\nlayout(set=0,binding=1,std430) restrict writeonly buffer D { uint d[]; };\nvoid main() { uint i = gl_GlobalInvocationID.x; d[i] = a[i]; }")
	var a := rd.storage_buffer_create(256)
	var b := rd.storage_buffer_create(256)
	var c := rd.storage_buffer_create(256)
	var d1 := rd.storage_buffer_create(256)
	var d2 := rd.storage_buffer_create(256)
	for frame in 3:
		dispatch(write, [a])
		rd.buffer_clear(b, 0, 256)
		rd.buffer_copy(b, c, 0, 0, 256)
		dispatch(read1, [a, c, d1])
		dispatch(read2, [a, d2])
		rd.submit()
		rd.sync()
	print("SYNC done ", rd.buffer_get_data(d2).decode_u32(0))
	rd.free()
	get_tree().quit()
