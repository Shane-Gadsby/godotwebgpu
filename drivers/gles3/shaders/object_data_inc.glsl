// What one draw needs of its object, sent with one glUniform4uiv(). Keep the layout in step with
// _render_list_template() in rasterizer_scene_gles3.cpp:
// rows 0 to 2: the world transform's rows; 3: compressed AABB position, model flags; 4: compressed AABB size,
// instance offset; 5: UV scale; 6: layer mask, omni, spot and area light counts; from 7: the light indices, omni
// first, then spot, then area, four to a row. Only the rows a draw reads are sent.
#define OBJECT_DATA_ROWS (7u + (3u * MAX_FORWARD_LIGHTS + 3u) / 4u)

uniform highp uvec4 object_data[OBJECT_DATA_ROWS];

#define world_transform transpose(mat4(uintBitsToFloat(object_data[0]), uintBitsToFloat(object_data[1]), uintBitsToFloat(object_data[2]), vec4(0.0, 0.0, 0.0, 1.0)))
#define compressed_aabb_position uintBitsToFloat(object_data[3].xyz)
#define model_flags object_data[3].w
#define compressed_aabb_size uintBitsToFloat(object_data[4].xyz)
#define instance_offset object_data[4].w
#define uv_scale uintBitsToFloat(object_data[5])
#define layer_mask object_data[6].x
#define omni_light_count object_data[6].y
#define spot_light_count object_data[6].z
#define area_light_count object_data[6].w

highp uint object_light_index(highp uint p_index) {
	return object_data[7u + (p_index >> 2u)][p_index & 3u];
}
