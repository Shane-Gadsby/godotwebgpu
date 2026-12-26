/**************************************************************************/
/*  canvas_gi.cpp                                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "canvas_gi.h"

#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"

using namespace RendererRD;

CanvasGI::CanvasGI() {
	// The shaders are made at startup, so the export-time shader bake sees them; the pipelines wait for the first use, so a project
	// with GI off pays no pipeline creation (and the web no compile).
	{
		Vector<String> modes;
		modes.push_back("");
		jfa_shader.initialize(modes);
		jfa_shader_version = jfa_shader.version_create();
	}
	{
		Vector<String> modes;
		modes.push_back("");
		cascade_shader.initialize(modes);
		cascade_shader_version = cascade_shader.version_create();
	}
	{
		Vector<String> modes;
		modes.push_back("");
		occluder_shader.initialize(modes);
		occluder_shader_version = occluder_shader.version_create();
	}
}

CanvasGI::~CanvasGI() {
	for (KeyValue<RID, Targets> &kv : targets) {
		_free_targets(kv.value);
	}
	targets.clear();
	jfa_shader.version_free(jfa_shader_version);
	cascade_shader.version_free(cascade_shader_version);
	occluder_pipeline.clear();
	occluder_shader.version_free(occluder_shader_version);
}

void CanvasGI::_ensure_pipelines() {
	if (jfa_pipeline.is_null()) {
		jfa_pipeline = RD::get_singleton()->compute_pipeline_create(jfa_shader.version_get_shader(jfa_shader_version, 0));
	}
	if (cascade_pipeline.is_null()) {
		cascade_pipeline = RD::get_singleton()->compute_pipeline_create(cascade_shader.version_get_shader(cascade_shader_version, 0));
	}
}

RID CanvasGI::_create_texture(const Size2i &p_size) const {
	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	tf.width = p_size.x;
	tf.height = p_size.y;
	tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
	return RD::get_singleton()->texture_create(tf, RD::TextureView());
}

void CanvasGI::_free_occluder_buffers(Targets &r_targets) {
	// The arrays go first: freeing a buffer frees the arrays made from it.
	RID *rids[4] = { &r_targets.occluder_vertex_array, &r_targets.occluder_vertex_buffer, &r_targets.occluder_index_array, &r_targets.occluder_index_buffer };
	for (RID *rid : rids) {
		if (rid->is_valid()) {
			RD::get_singleton()->free_rid(*rid);
			*rid = RID();
		}
	}
	r_targets.occluder_state.clear();
	r_targets.occluder_indices.clear();
	r_targets.occluder_vertex_count = 0;
}

void CanvasGI::_free_targets(Targets &r_targets) {
	_free_occluder_buffers(r_targets);
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	if (r_targets.capture_render_target.is_valid()) {
		texture_storage->render_target_free(r_targets.capture_render_target);
		r_targets.capture_render_target = RID();
	}
	for (int i = 0; i < 2; i++) {
		if (r_targets.jfa[i].is_valid()) {
			RD::get_singleton()->free_rid(r_targets.jfa[i]);
			r_targets.jfa[i] = RID();
		}
		if (r_targets.cascades[i].is_valid()) {
			RD::get_singleton()->free_rid(r_targets.cascades[i]);
			r_targets.cascades[i] = RID();
		}
	}
}

bool CanvasGI::prepare(RID p_render_target, const Size2i &p_viewport_size, const CanvasGI2D::Settings &p_settings, Capture &r_capture) {
	ERR_FAIL_COND_V(p_viewport_size.x <= 0 || p_viewport_size.y <= 0, false);
	TextureStorage *texture_storage = TextureStorage::get_singleton();

	const CanvasGI2D::Layout layout = CanvasGI2D::compute_layout(p_viewport_size, p_settings);
	// A texture past what the device can bind is the one thing that makes this fail: a viewport far larger than any display.
	ERR_FAIL_COND_V(layout.size.x > 16384 || layout.size.y > 16384, false);

	Targets &t = targets[p_render_target];
	const bool same = t.capture_render_target.is_valid() && t.layout.size == layout.size && t.layout.content == layout.content && t.layout.cascades == layout.cascades;
	if (!same) {
		_free_targets(t);
		t.capture_render_target = texture_storage->render_target_create();
		texture_storage->render_target_set_use_hdr(t.capture_render_target, true);
		texture_storage->render_target_set_transparent(t.capture_render_target, true);
		texture_storage->render_target_set_size(t.capture_render_target, layout.size.x, layout.size.y, 1);
		for (int i = 0; i < 2; i++) {
			t.jfa[i] = _create_texture(layout.size);
			t.cascades[i] = _create_texture(layout.size);
		}
		ERR_FAIL_COND_V(t.jfa[0].is_null() || t.jfa[1].is_null() || t.cascades[0].is_null() || t.cascades[1].is_null(), false);
		RD::get_singleton()->set_resource_name(t.jfa[0], "Canvas GI jump flood 0");
		RD::get_singleton()->set_resource_name(t.jfa[1], "Canvas GI jump flood 1");
		RD::get_singleton()->set_resource_name(t.cascades[0], "Canvas GI cascades 0");
		RD::get_singleton()->set_resource_name(t.cascades[1], "Canvas GI cascades 1");
	}
	t.layout = layout;
	t.settings = p_settings;
	t.ran = false;
	t.passes = 0;
	t.occluder_draws = 0;
	if (!same) {
		t.occluder_uploads = 0;
	}

	// The capture starts empty every frame: nothing sends light and nothing blocks it.
	texture_storage->render_target_request_clear(t.capture_render_target, Color(0, 0, 0, 0));

	r_capture.render_target = t.capture_render_target;
	r_capture.scale = 1.0f / float(p_settings.divisor());
	return true;
}

void CanvasGI::_update_occluders(Targets &r_targets, const LocalVector<Occluder> &p_occluders, float p_bounce) {
	bool same = r_targets.occluder_bounce == p_bounce && r_targets.occluder_state.size() == p_occluders.size();
	for (uint32_t i = 0; same && i < p_occluders.size(); i++) {
		const OccluderState &state = r_targets.occluder_state[i];
		const Occluder &occluder = p_occluders[i];
		same = state.shape_version == occluder.shape_version && state.transform == occluder.transform && state.gi_color == occluder.gi_color;
	}
	if (same) {
		return;
	}
	r_targets.occluder_bounce = p_bounce;
	r_targets.occluder_state.resize(p_occluders.size());

	LocalVector<OccluderVertex> vertices;
	LocalVector<uint32_t> indices;
	for (uint32_t i = 0; i < p_occluders.size(); i++) {
		const Occluder &occluder = p_occluders[i];
		r_targets.occluder_state[i] = { occluder.shape_version, occluder.transform, occluder.gi_color };

		// Premultiplied, in the capture's linear color, sending back the same share of its color as an occluding item does.
		const float alpha = MIN(occluder.gi_color.a, 1.0f);
		const Color linear = occluder.gi_color.srgb_to_linear();
		const float back = p_bounce * alpha;
		OccluderVertex vertex = { {}, {}, { linear.r * back, linear.g * back, linear.b * back, alpha }, -1.0f };

		// Occluders are appended in order, so where two overlap the later one covers as it did in a draw of its own.
		if (!occluder.segments->is_empty()) {
			const Vector2 *ends = occluder.segments->ptr();
			for (int j = 0; j + 1 < occluder.segments->size(); j += 2) {
				const Vector2 a = occluder.transform.xform(ends[j]);
				const Vector2 b = occluder.transform.xform(ends[j + 1]);
				const uint32_t base = vertices.size();
				vertex.position[0] = a.x;
				vertex.position[1] = a.y;
				vertex.other[0] = b.x;
				vertex.other[1] = b.y;
				for (int corner = 0; corner < 4; corner++) {
					vertex.corner = corner;
					vertices.push_back(vertex);
				}
				for (uint32_t corner : { 0, 1, 2, 2, 1, 3 }) {
					indices.push_back(base + corner);
				}
			}
		} else {
			const uint32_t base = vertices.size();
			for (const Vector2 &point : *occluder.points) {
				const Vector2 position = occluder.transform.xform(point);
				vertex.position[0] = position.x;
				vertex.position[1] = position.y;
				vertices.push_back(vertex);
			}
			for (int index : *occluder.triangles) {
				indices.push_back(base + index);
			}
		}
	}

	if (indices.is_empty()) {
		// Nothing with a shape: no draw, and no buffers to keep.
		LocalVector<OccluderState> state = std::move(r_targets.occluder_state);
		_free_occluder_buffers(r_targets);
		r_targets.occluder_state = std::move(state);
		return;
	}
	r_targets.occluder_uploads++;

	const uint32_t vertex_bytes = vertices.size() * sizeof(OccluderVertex);
	const Span<uint8_t> vertex_data = vertices.span().reinterpret<uint8_t>();
	if (r_targets.occluder_vertex_buffer.is_valid() && r_targets.occluder_vertex_count == vertices.size()) {
		// The usual change, occluders that moved: the same buffers, new positions.
		RD::get_singleton()->buffer_update(r_targets.occluder_vertex_buffer, 0, vertex_bytes, vertex_data.ptr());
	} else {
		if (r_targets.occluder_vertex_buffer.is_valid()) {
			RD::get_singleton()->free_rid(r_targets.occluder_vertex_array);
			RD::get_singleton()->free_rid(r_targets.occluder_vertex_buffer);
		}
		r_targets.occluder_vertex_count = vertices.size();
		r_targets.occluder_vertex_buffer = RD::get_singleton()->vertex_buffer_create(vertex_bytes, vertex_data);
		Vector<RID> buffers;
		buffers.push_back(r_targets.occluder_vertex_buffer);
		r_targets.occluder_vertex_array = RD::get_singleton()->vertex_array_create(vertices.size(), occluder_vertex_format, buffers);
	}

	// The indices only change with the set of shapes. A new buffer then, never an update: RenderingDevice reads the largest
	// index, which it checks a draw against, when the buffer is made.
	bool same_indices = r_targets.occluder_index_buffer.is_valid() && r_targets.occluder_indices.size() == indices.size();
	same_indices = same_indices && memcmp(r_targets.occluder_indices.ptr(), indices.ptr(), indices.size() * sizeof(uint32_t)) == 0;
	if (!same_indices) {
		if (r_targets.occluder_index_buffer.is_valid()) {
			RD::get_singleton()->free_rid(r_targets.occluder_index_array);
			RD::get_singleton()->free_rid(r_targets.occluder_index_buffer);
		}
		r_targets.occluder_index_buffer = RD::get_singleton()->index_buffer_create(indices.size(), RD::INDEX_BUFFER_FORMAT_UINT32, indices.span().reinterpret<uint8_t>());
		r_targets.occluder_index_array = RD::get_singleton()->index_array_create(r_targets.occluder_index_buffer, 0, indices.size());
		r_targets.occluder_indices = std::move(indices);
	}
}

void CanvasGI::draw_occluders(RID p_render_target, const LocalVector<Occluder> &p_occluders, const Transform2D &p_canvas_transform, float p_bounce) {
	Targets *t = targets.getptr(p_render_target);
	ERR_FAIL_NULL(t);
	if (p_occluders.is_empty()) {
		return;
	}
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	RID fb = texture_storage->render_target_get_rd_framebuffer(t->capture_render_target);
	ERR_FAIL_COND(fb.is_null());
	const RD::FramebufferFormatID fb_format = RD::get_singleton()->framebuffer_get_format(fb);

	if (occluder_vertex_format == RD::INVALID_ID) {
		const RD::DataFormat formats[4] = { RD::DATA_FORMAT_R32G32_SFLOAT, RD::DATA_FORMAT_R32G32_SFLOAT, RD::DATA_FORMAT_R32G32B32A32_SFLOAT, RD::DATA_FORMAT_R32_SFLOAT };
		const uint32_t offsets[4] = { offsetof(OccluderVertex, position), offsetof(OccluderVertex, other), offsetof(OccluderVertex, color), offsetof(OccluderVertex, corner) };
		Vector<RD::VertexAttribute> attributes;
		for (uint32_t i = 0; i < 4; i++) {
			RD::VertexAttribute attribute;
			attribute.binding = 0;
			attribute.location = i;
			attribute.offset = offsets[i];
			attribute.format = formats[i];
			attribute.stride = sizeof(OccluderVertex);
			attributes.push_back(attribute);
		}
		occluder_vertex_format = RD::get_singleton()->vertex_format_create(attributes);

		RD::PipelineColorBlendState blend;
		RD::PipelineColorBlendState::Attachment attachment;
		attachment.enable_blend = true;
		attachment.src_color_blend_factor = RD::BLEND_FACTOR_ONE;
		attachment.dst_color_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		attachment.src_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
		attachment.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		blend.attachments.push_back(attachment);
		occluder_pipeline.setup(occluder_shader.version_get_shader(occluder_shader_version, 0), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), blend, 0);
	}

	// Before the draw list: it may upload.
	_update_occluders(*t, p_occluders, p_bounce);

	// The capture is empty until something is drawn into it: the first draw of the frame clears it.
	const bool clear = texture_storage->render_target_is_clear_requested(t->capture_render_target);
	if (t->occluder_index_array.is_null()) {
		return;
	}
	Vector<Color> clear_colors;
	clear_colors.push_back(Color(0, 0, 0, 0));
	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(fb, clear ? RD::DRAW_CLEAR_COLOR_0 : RD::DRAW_DEFAULT_ALL, clear_colors);
	texture_storage->render_target_disable_clear_request(t->capture_render_target);

	// Viewport pixels to clip space of the capture (which maps the padded GI size times the divisor, as the items' capture does).
	const Vector2 size = Vector2(t->layout.size) * float(t->settings.divisor());
	Transform2D to_clip;
	to_clip.columns[0] = Vector2(2.0f / size.x, 0);
	to_clip.columns[1] = Vector2(0, 2.0f / size.y);
	to_clip.columns[2] = Vector2(-1, -1);

	const Transform2D xform = to_clip * p_canvas_transform;
	OccluderPushConstant pc;
	memset(&pc, 0, sizeof(OccluderPushConstant));
	pc.modelview[0] = xform.columns[0][0];
	pc.modelview[1] = xform.columns[1][0];
	pc.modelview[3] = xform.columns[2][0];
	pc.modelview[4] = xform.columns[0][1];
	pc.modelview[5] = xform.columns[1][1];
	pc.modelview[7] = xform.columns[2][1];
	// Half a line quad's width is one GI pixel: two clip units cover size / divisor GI pixels.
	pc.width[0] = 2.0f / t->layout.size.x;
	pc.width[1] = 2.0f / t->layout.size.y;

	RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, occluder_pipeline.get_render_pipeline(occluder_vertex_format, fb_format));
	RD::get_singleton()->draw_list_bind_vertex_array(draw_list, t->occluder_vertex_array);
	RD::get_singleton()->draw_list_bind_index_array(draw_list, t->occluder_index_array);
	RD::get_singleton()->draw_list_set_push_constant(draw_list, &pc, sizeof(OccluderPushConstant));
	RD::get_singleton()->draw_list_draw(draw_list, true);
	t->occluder_draws++;
	RD::get_singleton()->draw_list_end();
}

void CanvasGI::trace(RID p_render_target, uint64_t p_frame) {
	Targets *t = targets.getptr(p_render_target);
	ERR_FAIL_NULL(t);
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);

	// No item was drawn into the capture (all of them off screen, say): the target still holds last frame's picture, clear it.
	if (texture_storage->render_target_is_clear_requested(t->capture_render_target)) {
		texture_storage->render_target_do_clear_request(t->capture_render_target);
	}
	RID capture = texture_storage->render_target_get_rd_texture(t->capture_render_target);
	ERR_FAIL_COND(capture.is_null());

	_ensure_pipelines();

	RID linear = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RID jfa_rid = jfa_shader.version_get_shader(jfa_shader_version, 0);
	RID cascade_rid = cascade_shader.version_get_shader(cascade_shader_version, 0);

	PushConstant pc;
	memset(&pc, 0, sizeof(PushConstant));
	pc.size[0] = t->layout.size.x;
	pc.size[1] = t->layout.size.y;
	pc.content[0] = t->layout.content.x;
	pc.content[1] = t->layout.content.y;
	pc.num_cascades = t->layout.cascades;
	pc.l0 = float(CanvasGI2D::INTERVAL_LENGTH_0);
	pc.steps = t->settings.trace_iterations();
	pc.bilinear_fix = t->settings.bilinear_fix() ? 1 : 0;

	RD::get_singleton()->draw_command_begin_label("Canvas GI");
	RD::ComputeListID cl = RD::get_singleton()->compute_list_begin();
	uint32_t passes = 0;

	// Jump flood: seed from the capture into jfa[0], then each jump reads one and writes the other.
	RID field = t->jfa[0];
	{
		pc.mode = 0;
		RD::Uniform u_src(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ linear, capture }));
		RD::Uniform u_dst(RD::UNIFORM_TYPE_IMAGE, 1, Vector<RID>({ t->jfa[0] }));
		RD::get_singleton()->compute_list_bind_compute_pipeline(cl, jfa_pipeline);
		RD::get_singleton()->compute_list_bind_uniform_set(cl, uniform_set_cache->get_cache(jfa_rid, 0, u_src, u_dst), 0);
		RD::get_singleton()->compute_list_set_push_constant(cl, &pc, sizeof(PushConstant));
		RD::get_singleton()->compute_list_dispatch_threads(cl, t->layout.size.x, t->layout.size.y, 1);
		RD::get_singleton()->compute_list_add_barrier(cl);
		passes++;
	}
	for (int k = 0; k < t->layout.jumps.size(); k++) {
		pc.mode = 1;
		pc.cascade = t->layout.jumps[k];
		RID from = t->jfa[k % 2];
		RID to = t->jfa[(k + 1) % 2];
		RD::Uniform u_src(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ linear, from }));
		RD::Uniform u_dst(RD::UNIFORM_TYPE_IMAGE, 1, Vector<RID>({ to }));
		RD::get_singleton()->compute_list_bind_uniform_set(cl, uniform_set_cache->get_cache(jfa_rid, 0, u_src, u_dst), 0);
		RD::get_singleton()->compute_list_set_push_constant(cl, &pc, sizeof(PushConstant));
		RD::get_singleton()->compute_list_dispatch_threads(cl, t->layout.size.x, t->layout.size.y, 1);
		RD::get_singleton()->compute_list_add_barrier(cl);
		field = to;
		passes++;
	}

	// Cascades, top down: cascade c writes cascades[c % 2] and reads the one above it in the other, so cascade 0 ends in cascades[0].
	RD::get_singleton()->compute_list_bind_compute_pipeline(cl, cascade_pipeline);
	for (int c = t->layout.cascades - 1; c >= 0; c--) {
		pc.cascade = c;
		RD::Uniform u_cap(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ linear, capture }));
		RD::Uniform u_up(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ linear, t->cascades[(c + 1) % 2] }));
		RD::Uniform u_out(RD::UNIFORM_TYPE_IMAGE, 2, Vector<RID>({ t->cascades[c % 2] }));
		RD::Uniform u_jfa(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ linear, field }));
		RD::get_singleton()->compute_list_bind_uniform_set(cl, uniform_set_cache->get_cache(cascade_rid, 0, u_cap, u_up, u_out, u_jfa), 0);
		RD::get_singleton()->compute_list_set_push_constant(cl, &pc, sizeof(PushConstant));
		RD::get_singleton()->compute_list_dispatch_threads(cl, t->layout.size.x, t->layout.size.y, 1);
		if (c > 0) {
			RD::get_singleton()->compute_list_add_barrier(cl);
		}
		passes++;
	}
	RD::get_singleton()->compute_list_end();
	RD::get_singleton()->draw_command_end_label();

	t->ran = true;
	t->passes = passes;
	t->frame = p_frame;
}

void CanvasGI::mark_empty(RID p_render_target, uint64_t p_frame) {
	Targets *t = targets.getptr(p_render_target);
	if (t && t->frame != p_frame) {
		t->ran = false;
		t->passes = 0;
	}
}

void CanvasGI::release(RID p_render_target) {
	Targets *t = targets.getptr(p_render_target);
	if (t) {
		_free_targets(*t);
		targets.erase(p_render_target);
	}
}

RID CanvasGI::get_texture(RID p_render_target) const {
	const Targets *t = targets.getptr(p_render_target);
	if (!t || !t->ran) {
		return RID();
	}
	return t->cascades[0];
}

int CanvasGI::get_divisor(RID p_render_target) const {
	const Targets *t = targets.getptr(p_render_target);
	return t ? t->settings.divisor() : 1;
}

void CanvasGI::free_stale() {
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	LocalVector<RID> stale;
	for (const KeyValue<RID, Targets> &kv : targets) {
		if (!texture_storage->owns_render_target(kv.key)) {
			stale.push_back(kv.key);
		}
	}
	for (const RID &rid : stale) {
		release(rid);
	}
}

Dictionary CanvasGI::get_info(RID p_render_target) const {
	Dictionary info;
	const Targets *t = targets.getptr(p_render_target);
	if (!t) {
		return info;
	}
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	info["ran"] = t->ran;
	info["texture"] = t->ran ? t->cascades[0] : RID();
	info["jump_flood_texture"] = t->ran ? t->jfa[t->layout.jumps.size() % 2] : RID();
	info["capture_texture"] = texture_storage->render_target_get_rd_texture(t->capture_render_target);
	info["size"] = Vector2i(t->layout.size);
	info["content"] = Vector2i(t->layout.content);
	info["cascades"] = t->layout.cascades;
	info["resolution_divisor"] = t->settings.divisor();
	info["trace_iterations"] = t->settings.trace_iterations();
	info["bilinear_fix"] = t->settings.bilinear_fix();
	info["interval_length"] = int(CanvasGI2D::INTERVAL_LENGTH_0);
	info["passes"] = int(t->passes);
	info["occluder_draws"] = int(t->occluder_draws);
	info["occluder_uploads"] = int(t->occluder_uploads);
	return info;
}
