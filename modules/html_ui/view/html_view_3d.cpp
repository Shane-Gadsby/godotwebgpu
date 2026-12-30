/**************************************************************************/
/*  html_view_3d.cpp                                                      */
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

#ifndef _3D_DISABLED // a world panel is a 3D node: a build without 3D has none

#include "html_view_3d.h"

#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/3d/camera_3d.h"
#include "scene/gui/color_rect.h"
#include "scene/main/window.h"
#include "scene/resources/3d/world_3d.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"
#ifndef PHYSICS_3D_DISABLED
#include "servers/physics_3d/physics_server_3d.h"
#endif

LocalVector<HtmlView3D *> HtmlView3D::instances;
HashMap<int, Ref<Shader>> HtmlView3D::shared_shaders;

namespace {

const int MAX_RESOLUTION = 8192;
const int MIN_RESOLUTION = 16;
const float MIN_CURVE_DEGREES = 0.5f;
const uint64_t DOUBLE_CLICK_MSEC = 400;
const float DOUBLE_CLICK_DISTANCE = 8.0f;
const double HDR_POLL_SECONDS = 0.25;

// The page is premultiplied (a canvas draws into a transparent viewport as src * alpha), so a transparent surface blends
// premultiplied; an opaque one ignores alpha. The sampler hint asks for the viewport's anisotropic level, and the mipmapped
// copy gives it levels to filter between, which is what keeps small text readable at a slant.
// A transparent surface also scales SPECULAR by the page's alpha: the premultiplied blend adds the surface's lighting as it is, so the
// default specular term (the sky reflected in the quad) would show as a faint lighter rectangle wherever the page is empty (task 770).
const char *const SHADER_TEMPLATE = R"(shader_type spatial;
render_mode %CULL%, %BLEND%;
uniform sampler2D page : source_color, filter_linear_mipmap_anisotropic, repeat_disable;
uniform float brightness = 1.0;
uniform float emission_amount = 1.0;
uniform float albedo_amount = 0.0;
uniform float lod_bias = 0.0;
void fragment() {
	vec4 c = texture(page, UV, lod_bias);
	ALBEDO = c.rgb * albedo_amount;
	EMISSION = c.rgb * (emission_amount * brightness);
	ROUGHNESS = 0.6;
	%ALPHA%
}
)";

// The copy of the viewport into the mipmapped texture. The engine's default blit blends (blend_mix: src.rgb * src.a + dst * (1 - src.a)), which is
// wrong twice for this copy: the page is already premultiplied, so its soft edges (text, shadows, translucent boxes) were multiplied by their
// alpha a second time, and the old contents of the texture showed through wherever the page is empty, so whatever a new texture's memory held
// (or a blit that ran before the viewport drew) stayed on the panel for good, as scrambled glyphs (task 770). This one replaces.
const char *const BLIT_SHADER_CODE = R"(shader_type texture_blit;
render_mode blend_disabled;
uniform sampler2D source_texture0 : hint_blit_source0;
void blit() {
	COLOR0 = texture(source_texture0, UV) * MODULATE;
}
)";

// False for the display servers that draw nothing (headless, and the unit tests' mock): no culling happens there, no mipmapped copy
// can be made, and nothing tells a visibility notifier anything.
bool has_visual_renderer() {
	DisplayServer *ds = DisplayServer::get_singleton();
	if (!ds || !RenderingServer::get_singleton()) {
		return false;
	}
	const String name = ds->get_name();
	if (name == "headless" || name == "mock") {
		return false;
	}
	const String method = RenderingServer::get_singleton()->get_current_rendering_method();
	return method != "dummy";
}

} //namespace

// ---------------------------------------------------------------------------------------------------------------------
// Construction

HtmlView3D::HtmlView3D() {
	viewport = memnew(SubViewport);
	viewport->set_name("PageViewport");
	viewport->set_size(resolution);
	viewport->set_transparent_background(true);
	viewport->set_disable_3d(true);
	viewport->set_update_mode(SubViewport::UPDATE_DISABLED);
	viewport->set_clear_mode(SubViewport::CLEAR_MODE_ALWAYS);
	add_child(viewport, false, INTERNAL_MODE_FRONT);

	backdrop = memnew(ColorRect);
	backdrop->set_name("Backdrop");
	backdrop->set_color(background_color);
	backdrop->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	backdrop->set_position(Point2());
	backdrop->set_size(Size2(resolution));
	backdrop->hide();
	viewport->add_child(backdrop);

	view = memnew(HtmlView);
	view->set_name("Page");
	view->set_position(Point2());
	view->set_size(Size2(resolution));
	view->set_content_minimum_size(false);
	viewport->add_child(view);
	view->connect("painted", callable_mp(this, &HtmlView3D::_on_view_painted));
	_watch(view);

	mesh_instance = memnew(MeshInstance3D);
	mesh_instance->set_name("Surface");
	mesh_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(mesh_instance, false, INTERNAL_MODE_FRONT);

	notifier = memnew(VisibleOnScreenNotifier3D);
	notifier->set_name("OnScreen");
	notifier->connect("screen_entered", callable_mp(this, &HtmlView3D::_on_screen_entered));
	notifier->connect("screen_exited", callable_mp(this, &HtmlView3D::_on_screen_exited));
	add_child(notifier, false, INTERNAL_MODE_FRONT);

	// A renderer that culls tells the notifier when a camera sees the panel; one that does not (headless) never says, so the
	// panel counts as seen there.
	on_screen = !has_visual_renderer();

	set_process_internal(true);
	set_process_input(true);
	instances.push_back(this);

	_rebuild_mesh();
	_rebuild_material();
	_rebuild_drawable();
}

HtmlView3D::~HtmlView3D() {
	const int64_t at = instances.find(this);
	if (at >= 0) {
		instances.remove_at_unordered(at);
	}
	if (focused) {
		focused = false;
	}
}

void HtmlView3D::free_shared_shaders() {
	shared_shaders.clear();
	blit_material.unref();
}

// ---------------------------------------------------------------------------------------------------------------------
// Properties that pass through to the page

void HtmlView3D::set_document(const Ref<HtmlDocument> &p_document) {
	document = p_document;
	view->set_document(p_document);
}

void HtmlView3D::set_stylesheets(const TypedArray<CssStyleSheet> &p_sheets) {
	stylesheets.clear();
	for (int i = 0; i < p_sheets.size(); i++) {
		Ref<CssStyleSheet> s = p_sheets[i];
		if (s.is_valid()) {
			stylesheets.push_back(s);
		}
	}
	view->set_stylesheets(p_sheets);
}

TypedArray<CssStyleSheet> HtmlView3D::get_stylesheets() const {
	TypedArray<CssStyleSheet> out;
	for (const Ref<CssStyleSheet> &s : stylesheets) {
		out.push_back(s);
	}
	return out;
}

void HtmlView3D::load_html_string(const String &p_html, const String &p_base_path) {
	view->load_html_string(p_html, p_base_path);
}

// ---------------------------------------------------------------------------------------------------------------------
// Surface: mesh, picking surface, material

float HtmlView3D::_curve_radians() const {
	return Math::deg_to_rad(Math::abs(curve_angle));
}

// A point of the page (uv, 0 to 1, v down) on the surface in local space. False for a custom surface that has no UV there.
bool HtmlView3D::_uv_to_local(const Vector2 &p_uv, Vector3 &r_point, Vector3 *r_normal) const {
	const float y = (0.5f - p_uv.y) * size.y;
	switch (shape) {
		case SHAPE_QUAD: {
			r_point = Vector3((p_uv.x - 0.5f) * size.x, y, 0.0f);
			if (r_normal) {
				*r_normal = Vector3(0, 0, 1);
			}
			return true;
		}
		case SHAPE_CURVED: {
			if (Math::abs(curve_angle) < MIN_CURVE_DEGREES) {
				r_point = Vector3((p_uv.x - 0.5f) * size.x, y, 0.0f);
				if (r_normal) {
					*r_normal = Vector3(0, 0, 1);
				}
				return true;
			}
			const float a = _curve_radians();
			const float radius = size.x / a;
			const float s = curve_angle > 0.0f ? 1.0f : -1.0f;
			const float theta = (p_uv.x - 0.5f) * a;
			r_point = Vector3(radius * Math::sin(theta), y, s * radius * (1.0f - Math::cos(theta)));
			if (r_normal) {
				*r_normal = Vector3(-s * Math::sin(theta), 0.0f, Math::cos(theta));
			}
			return true;
		}
		case SHAPE_CUSTOM: {
			// The triangle whose UVs contain the point.
			for (const Tri &t : tris) {
				const Vector2 v0 = t.ub - t.ua, v1 = t.uc - t.ua, v2 = p_uv - t.ua;
				const float den = v0.x * v1.y - v1.x * v0.y;
				if (Math::is_zero_approx(den)) {
					continue;
				}
				const float u = (v2.x * v1.y - v1.x * v2.y) / den;
				const float v = (v0.x * v2.y - v2.x * v0.y) / den;
				if (u >= -1e-4f && v >= -1e-4f && u + v <= 1.0001f) {
					r_point = t.a + (t.b - t.a) * u + (t.c - t.a) * v;
					if (r_normal) {
						*r_normal = t.normal;
					}
					return true;
				}
			}
			return false;
		}
	}
	return false;
}

HtmlView3D::Hit HtmlView3D::_raycast_local(const Vector3 &p_origin, const Vector3 &p_direction, bool p_extended, int p_tri_hint) const {
	ray_tests++;
	Hit best;
	const bool any_side = double_sided || p_extended;
	switch (shape) {
		case SHAPE_QUAD: {
			if (Math::is_zero_approx(p_direction.z)) {
				return best;
			}
			const float t = -p_origin.z / p_direction.z;
			if (t <= 0.0f || (p_direction.z > 0.0f && !any_side)) {
				return best;
			}
			const Vector3 p = p_origin + p_direction * t;
			if (!p_extended && (Math::abs(p.x) > size.x * 0.5f || Math::abs(p.y) > size.y * 0.5f)) {
				return best;
			}
			best.hit = true;
			best.t = t;
			best.local_point = p;
			best.local_normal = Vector3(0, 0, 1);
			best.uv = Vector2(p.x / size.x + 0.5f, 0.5f - p.y / size.y);
			return best;
		}
		case SHAPE_CURVED: {
			if (Math::abs(curve_angle) < MIN_CURVE_DEGREES) {
				// Practically flat: the same as a quad.
				if (Math::is_zero_approx(p_direction.z)) {
					return best;
				}
				const float t = -p_origin.z / p_direction.z;
				if (t <= 0.0f || (p_direction.z > 0.0f && !any_side)) {
					return best;
				}
				const Vector3 p = p_origin + p_direction * t;
				if (!p_extended && (Math::abs(p.x) > size.x * 0.5f || Math::abs(p.y) > size.y * 0.5f)) {
					return best;
				}
				best.hit = true;
				best.t = t;
				best.local_point = p;
				best.local_normal = Vector3(0, 0, 1);
				best.uv = Vector2(p.x / size.x + 0.5f, 0.5f - p.y / size.y);
				return best;
			}
			// A cylinder of radius R around the axis (0, y, s R): the section in x and z is a circle.
			const float a = _curve_radians();
			const float radius = size.x / a;
			const float s = curve_angle > 0.0f ? 1.0f : -1.0f;
			const float cz = s * radius;
			const float ox = p_origin.x, oz = p_origin.z - cz;
			const float dx = p_direction.x, dz = p_direction.z;
			const float qa = dx * dx + dz * dz;
			if (qa < 1e-12f) {
				return best;
			}
			const float qb = 2.0f * (ox * dx + oz * dz);
			const float qc = ox * ox + oz * oz - radius * radius;
			const float disc = qb * qb - 4.0f * qa * qc;
			if (disc < 0.0f) {
				return best;
			}
			const float root = Math::sqrt(disc);
			const float ts[2] = { (-qb - root) / (2.0f * qa), (-qb + root) / (2.0f * qa) };
			for (int i = 0; i < 2; i++) {
				const float t = ts[i];
				if (t <= 0.0f) {
					continue;
				}
				const Vector3 p = p_origin + p_direction * t;
				const float theta = Math::atan2(p.x, -s * (p.z - cz));
				if (!p_extended && (Math::abs(theta) > a * 0.5f || Math::abs(p.y) > size.y * 0.5f)) {
					continue;
				}
				const Vector3 n = Vector3(-s * Math::sin(theta), 0.0f, Math::cos(theta));
				if (n.dot(p_direction) > 0.0f && !any_side) {
					continue; // seen from behind
				}
				best.hit = true;
				best.t = t;
				best.local_point = p;
				best.local_normal = n;
				best.uv = Vector2(theta / a + 0.5f, 0.5f - p.y / size.y);
				return best;
			}
			return best;
		}
		case SHAPE_CUSTOM: {
			if (p_extended) {
				// Past the edge of an arbitrary mesh: the plane of the triangle the pointer was last over, and its UV mapping carried on
				// linearly, so a drag that leaves a custom surface keeps moving the way it was going instead of freezing at the edge.
				if (p_tri_hint < 0 || p_tri_hint >= (int)tris.size()) {
					return best;
				}
				const Tri &tri = tris[p_tri_hint];
				const Vector3 e1 = tri.b - tri.a, e2 = tri.c - tri.a;
				const Vector3 n = e1.cross(e2);
				const float denom = n.dot(p_direction);
				if (n.length_squared() < 1e-18f || Math::abs(denom) < 1e-12f) {
					return best;
				}
				const float t = n.dot(tri.a - p_origin) / denom;
				if (t <= 0.0f) {
					return best;
				}
				const Vector3 p = p_origin + p_direction * t;
				const Vector3 w = p - tri.a;
				const float d00 = e1.dot(e1), d01 = e1.dot(e2), d11 = e2.dot(e2), d20 = w.dot(e1), d21 = w.dot(e2);
				const float det = d00 * d11 - d01 * d01;
				if (Math::abs(det) < 1e-18f) {
					return best;
				}
				const float u = (d11 * d20 - d01 * d21) / det;
				const float v = (d00 * d21 - d01 * d20) / det;
				best.hit = true;
				best.t = t;
				best.local_point = p;
				best.local_normal = tri.normal != Vector3() ? tri.normal : n.normalized();
				best.uv = tri.ua + (tri.ub - tri.ua) * u + (tri.uc - tri.ua) * v;
				best.tri = p_tri_hint;
				return best;
			}
			float best_t = Math::INF;
			int tri_index = -1;
			for (const Tri &tri : tris) {
				tri_index++;
				const Vector3 e1 = tri.b - tri.a, e2 = tri.c - tri.a;
				const Vector3 pv = p_direction.cross(e2);
				const float det = e1.dot(pv);
				if (Math::abs(det) < 1e-12f) {
					continue;
				}
				const float inv = 1.0f / det;
				const Vector3 tv = p_origin - tri.a;
				const float u = tv.dot(pv) * inv;
				if (u < 0.0f || u > 1.0f) {
					continue;
				}
				const Vector3 qv = tv.cross(e1);
				const float v = p_direction.dot(qv) * inv;
				if (v < 0.0f || u + v > 1.0f) {
					continue;
				}
				const float t = e2.dot(qv) * inv;
				if (t <= 0.0f || t >= best_t) {
					continue;
				}
				if (!double_sided && tri.normal != Vector3() && tri.normal.dot(p_direction) >= 0.0f) {
					continue;
				}
				best_t = t;
				best.hit = true;
				best.t = t;
				best.local_point = p_origin + p_direction * t;
				best.local_normal = tri.normal;
				best.uv = tri.ua + (tri.ub - tri.ua) * u + (tri.uc - tri.ua) * v;
				best.tri = tri_index;
			}
			return best;
		}
	}
	return best;
}

void HtmlView3D::_rebuild_picking() {
	tris.clear();
	mesh_serial++;
	if (shape != SHAPE_CUSTOM || custom_mesh.is_null()) {
		return;
	}
	for (int s = 0; s < custom_mesh->get_surface_count(); s++) {
		if (custom_mesh->surface_get_primitive_type(s) != Mesh::PRIMITIVE_TRIANGLES) {
			continue;
		}
		const Array arrays = custom_mesh->surface_get_arrays(s);
		if (arrays.size() <= Mesh::ARRAY_TEX_UV) {
			continue;
		}
		const Vector<Vector3> verts = arrays[Mesh::ARRAY_VERTEX];
		const Vector<Vector2> uvs = arrays[Mesh::ARRAY_TEX_UV];
		const Vector<Vector3> normals = arrays[Mesh::ARRAY_NORMAL];
		const Vector<int> indices = arrays[Mesh::ARRAY_INDEX];
		if (verts.is_empty() || uvs.size() != verts.size()) {
			WARN_PRINT_ONCE("HtmlView3D: the custom mesh has no UVs, so a pointer cannot be mapped onto the page.");
			continue;
		}
		const int count = indices.is_empty() ? verts.size() : indices.size();
		for (int i = 0; i + 2 < count; i += 3) {
			const int ia = indices.is_empty() ? i : indices[i];
			const int ib = indices.is_empty() ? i + 1 : indices[i + 1];
			const int ic = indices.is_empty() ? i + 2 : indices[i + 2];
			if (ia >= verts.size() || ib >= verts.size() || ic >= verts.size()) {
				continue;
			}
			Tri t;
			t.a = verts[ia];
			t.b = verts[ib];
			t.c = verts[ic];
			t.ua = uvs[ia];
			t.ub = uvs[ib];
			t.uc = uvs[ic];
			if (normals.size() == verts.size()) {
				t.normal = (normals[ia] + normals[ib] + normals[ic]).normalized();
			} else {
				// Godot's front faces wind clockwise: the geometric normal of the winding points away from the front.
				t.normal = -(t.b - t.a).cross(t.c - t.a).normalized();
			}
			tris.push_back(t);
		}
	}
}

void HtmlView3D::_rebuild_mesh() {
	if (shape == SHAPE_CUSTOM) {
		mesh_instance->set_mesh(custom_mesh);
		notifier->set_aabb(custom_mesh.is_valid() ? custom_mesh->get_aabb().grow(0.01) : AABB(Vector3(-0.5, -0.5, -0.5), Vector3(1, 1, 1)));
		_rebuild_picking();
		return;
	}
	tris.clear();
	mesh_serial++;
	const int columns = (shape == SHAPE_CURVED && Math::abs(curve_angle) >= MIN_CURVE_DEGREES) ? CLAMP(curve_segments, 1, 256) : 1;
	Vector<Vector3> vertices;
	Vector<Vector3> normals;
	Vector<Vector2> uvs;
	Vector<int> indices;
	for (int j = 0; j <= columns; j++) {
		const float u = float(j) / columns;
		for (int r = 0; r < 2; r++) {
			Vector3 p, n;
			_uv_to_local(Vector2(u, float(r)), p, &n);
			vertices.push_back(p);
			normals.push_back(n);
			uvs.push_back(Vector2(u, float(r)));
		}
	}
	for (int j = 0; j < columns; j++) {
		const int tl = j * 2, bl = j * 2 + 1, tr = j * 2 + 2, br = j * 2 + 3;
		// Clockwise seen from the front.
		indices.push_back(tl);
		indices.push_back(tr);
		indices.push_back(br);
		indices.push_back(tl);
		indices.push_back(br);
		indices.push_back(bl);
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;
	if (built_mesh.is_null()) {
		built_mesh.instantiate();
	}
	built_mesh->clear_surfaces();
	built_mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	mesh_instance->set_mesh(built_mesh);
	notifier->set_aabb(built_mesh->get_aabb().grow(0.01));
}

String HtmlView3D::_shader_code(bool p_double_sided, bool p_transparent) {
	String code = SHADER_TEMPLATE;
	code = code.replace("%CULL%", p_double_sided ? "cull_disabled" : "cull_back");
	code = code.replace("%BLEND%", p_transparent ? "blend_premul_alpha" : "blend_mix");
	code = code.replace("%ALPHA%", p_transparent ? "ALPHA = c.a;\n\tSPECULAR = 0.5 * c.a;" : "");
	return code;
}

void HtmlView3D::get_shader_codes(Vector<Pair<String, String>> &r_codes) {
	for (int key = 0; key < 4; key++) {
		r_codes.push_back(Pair<String, String>(vformat("html_view_3d_%d", key), _shader_code((key & 1) != 0, (key & 2) != 0)));
	}
	r_codes.push_back(Pair<String, String>("html_view_3d_blit", BLIT_SHADER_CODE));
	get_drag_shader_codes(r_codes);
}

void HtmlView3D::_rebuild_material() {
	const int key = (double_sided ? 1 : 0) | (transparent ? 2 : 0);
	Ref<Shader> shader;
	HashMap<int, Ref<Shader>>::Iterator it = shared_shaders.find(key);
	if (it) {
		shader = it->value;
	} else {
		shader.instantiate();
		shader->set_code(_shader_code(double_sided, transparent));
		shared_shaders[key] = shader;
	}
	builtin_material.instantiate();
	builtin_material->set_shader(shader);
	mesh_instance->set_material_override(custom_material.is_valid() ? custom_material : Ref<Material>(builtin_material));
	_apply_brightness();
	_apply_texture();
}

void HtmlView3D::_apply_brightness() {
	if (builtin_material.is_null()) {
		return;
	}
	builtin_material->set_shader_parameter("brightness", brightness * hdr_multiplier);
	builtin_material->set_shader_parameter("emission_amount", shading == SHADING_EMISSIVE ? 1.0f : 0.0f);
	builtin_material->set_shader_parameter("albedo_amount", shading == SHADING_LIT ? 1.0f : 0.0f);
	builtin_material->set_shader_parameter("lod_bias", lod_bias);
	ShaderMaterial *custom = Object::cast_to<ShaderMaterial>(custom_material.ptr());
	if (custom) {
		custom->set_shader_parameter("brightness", brightness * hdr_multiplier);
	}
}

Ref<Texture2D> HtmlView3D::get_texture() const {
	if (drawable_ready && drawable.is_valid()) {
		return drawable;
	}
	return viewport->get_texture();
}

void HtmlView3D::_apply_texture() {
	const Ref<Texture2D> tex = get_texture();
	if (builtin_material.is_valid()) {
		builtin_material->set_shader_parameter("page", tex);
	}
	ShaderMaterial *custom = Object::cast_to<ShaderMaterial>(custom_material.ptr());
	if (custom) {
		custom->set_shader_parameter(texture_parameter, tex);
	}
}

bool HtmlView3D::_mipmaps_available() const {
	if (!mipmaps || !has_visual_renderer()) {
		return false;
	}
	return RenderingServer::get_singleton()->get_current_rendering_method() != "gl_compatibility";
}

void HtmlView3D::_rebuild_drawable() {
	drawable_ready = false;
	blit_pending = false;
	if (!_mipmaps_available()) {
		drawable.unref();
		_apply_texture();
		return;
	}
	drawable.instantiate();
	drawable->setup(resolution.x, resolution.y, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8, Color(0, 0, 0, 0), true);
	_apply_texture();
	dirty = true;
}

void HtmlView3D::_sync_size() {
	viewport->set_size(resolution);
	view->set_position(Point2());
	view->set_size(Size2(resolution));
	backdrop->set_size(Size2(resolution));
}

void HtmlView3D::_validate_property(PropertyInfo &p_property) const {
	if ((p_property.name == "curve_angle" || p_property.name == "curve_segments") && shape != SHAPE_CURVED) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	} else if (p_property.name == "custom_mesh" && shape != SHAPE_CUSTOM) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	} else if (p_property.name == "background_color" && transparent) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	} else if (p_property.name == "texture_parameter" && custom_material.is_null()) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

void HtmlView3D::set_size(const Vector2 &p_size) {
	size = Vector2(MAX(0.001f, p_size.x), MAX(0.001f, p_size.y));
	_rebuild_mesh();
	update_gizmos();
}

void HtmlView3D::set_resolution(const Vector2i &p_resolution) {
	const Vector2i r(CLAMP(p_resolution.x, MIN_RESOLUTION, MAX_RESOLUTION), CLAMP(p_resolution.y, MIN_RESOLUTION, MAX_RESOLUTION));
	if (r == resolution) {
		return;
	}
	resolution = r;
	_sync_size();
	_rebuild_drawable();
	request_redraw();
}

void HtmlView3D::set_shape(Shape p_shape) {
	ERR_FAIL_INDEX((int)p_shape, 3);
	shape = p_shape;
	_rebuild_mesh();
	notify_property_list_changed();
}

void HtmlView3D::set_curve_angle(float p_degrees) {
	curve_angle = CLAMP(p_degrees, -350.0f, 350.0f);
	_rebuild_mesh();
}

void HtmlView3D::set_curve_segments(int p_segments) {
	curve_segments = CLAMP(p_segments, 1, 256);
	_rebuild_mesh();
}

void HtmlView3D::set_custom_mesh(const Ref<Mesh> &p_mesh) {
	custom_mesh = p_mesh;
	_rebuild_mesh();
}

void HtmlView3D::set_double_sided(bool p_enabled) {
	double_sided = p_enabled;
	_rebuild_material();
}

void HtmlView3D::set_transparent(bool p_enabled) {
	transparent = p_enabled;
	viewport->set_transparent_background(p_enabled);
	if (p_enabled) {
		backdrop->hide();
	} else {
		backdrop->show();
	}
	_rebuild_material();
	request_redraw();
	notify_property_list_changed();
}

void HtmlView3D::set_background_color(const Color &p_color) {
	background_color = p_color;
	backdrop->set_color(p_color);
	request_redraw();
}

void HtmlView3D::set_shading(Shading p_shading) {
	ERR_FAIL_INDEX((int)p_shading, 2);
	shading = p_shading;
	_apply_brightness();
}

void HtmlView3D::set_brightness(float p_brightness) {
	brightness = MAX(0.0f, p_brightness);
	_apply_brightness();
}

void HtmlView3D::set_paper_white(float p_nits) {
	paper_white = MAX(0.0f, p_nits);
	hdr_poll_time = 1e9;
	_hdr_poll(0.0);
}

void HtmlView3D::set_hdr_test_environment(bool p_active, bool p_enabled, float p_reference_nits) {
	hdr_test.active = p_active;
	hdr_test.enabled = p_enabled;
	hdr_test.reference_nits = p_reference_nits;
	hdr_poll_time = 1e9;
	_hdr_poll(0.0);
}

void HtmlView3D::_hdr_poll(double p_delta) {
	hdr_poll_time += p_delta;
	if (hdr_poll_time < HDR_POLL_SECONDS) {
		return;
	}
	hdr_poll_time = 0.0;
	bool hdr_output = false;
	float reference = 0.0f;
	if (hdr_test.active) {
		hdr_output = hdr_test.enabled;
		reference = hdr_test.reference_nits;
	} else if (is_inside_tree()) {
		Window *window = get_window();
		DisplayServer *ds = DisplayServer::get_singleton();
		if (window && ds && ds->window_is_hdr_output_enabled(window->get_window_id())) {
			hdr_output = true;
			reference = ds->window_get_hdr_output_current_reference_luminance(window->get_window_id());
		}
	}
	const float m = HtmlView::compute_hdr_multiplier(paper_white, reference, hdr_output);
	if (m != hdr_multiplier) {
		hdr_multiplier = m;
		_apply_brightness();
	}
}

void HtmlView3D::set_custom_material(const Ref<Material> &p_material) {
	custom_material = p_material;
	mesh_instance->set_material_override(custom_material.is_valid() ? custom_material : Ref<Material>(builtin_material));
	_apply_brightness();
	_apply_texture();
	notify_property_list_changed();
}

void HtmlView3D::set_texture_parameter(const StringName &p_name) {
	texture_parameter = p_name;
	_apply_texture();
}

void HtmlView3D::set_mipmaps(bool p_enabled) {
	if (mipmaps == p_enabled) {
		return;
	}
	mipmaps = p_enabled;
	_rebuild_drawable();
	request_redraw();
}

void HtmlView3D::set_anisotropy(Anisotropy p_level) {
	ERR_FAIL_INDEX((int)p_level, 5);
	anisotropy = p_level;
	if (is_inside_tree() && anisotropy != ANISOTROPY_DEFAULT) {
		Viewport *vp = get_viewport();
		if (vp && (int)vp->get_anisotropic_filtering_level() < (int)anisotropy) {
			vp->set_anisotropic_filtering_level((Viewport::AnisotropicFiltering)(int)anisotropy);
		}
	}
}

void HtmlView3D::set_lod_bias(float p_bias) {
	lod_bias = CLAMP(p_bias, -4.0f, 4.0f);
	_apply_brightness();
}

// ---------------------------------------------------------------------------------------------------------------------
// Redraw: the viewport renders once when the page changed, and the mipmapped copy follows it

void HtmlView3D::_mark_dirty() {
	if (redraw_mode == REDRAW_MANUAL) {
		return;
	}
	dirty = true;
}

void HtmlView3D::_on_view_painted() {
	_mark_dirty();
	if (dirty && redraw_mode == REDRAW_ON_CHANGE) {
		_try_redraw(); // in this frame, before the renderer draws it, so the page is not a frame late
	}
}

void HtmlView3D::_on_screen_entered() {
	on_screen = true;
	_update_always_mode();
	if (dirty && redraw_mode != REDRAW_ALWAYS) {
		_try_redraw();
	}
}

void HtmlView3D::_on_screen_exited() {
	on_screen = false;
	_update_always_mode();
}

void HtmlView3D::set_on_screen_for_test(bool p_on_screen) {
	if (p_on_screen) {
		_on_screen_entered();
	} else {
		_on_screen_exited();
	}
}

// A page nobody sees does not run: its animations, bindings and layout wait (the DOM and state are kept) and carry on when it
// is shown or comes into view. redraw_when_offscreen keeps it running.
void HtmlView3D::_update_page_processing() {
	const bool seen = is_visible_in_tree() && (on_screen || redraw_when_offscreen);
	view->set_process_mode(seen ? Node::PROCESS_MODE_INHERIT : Node::PROCESS_MODE_DISABLED);
}

void HtmlView3D::_update_always_mode() {
	_update_page_processing();
	if (redraw_mode == REDRAW_ALWAYS) {
		viewport->set_update_mode((on_screen || redraw_when_offscreen) ? SubViewport::UPDATE_ALWAYS : SubViewport::UPDATE_DISABLED);
	}
}

void HtmlView3D::set_redraw_when_offscreen(bool p_enabled) {
	redraw_when_offscreen = p_enabled;
	_update_always_mode();
	if (p_enabled && dirty) {
		_try_redraw();
	}
}

void HtmlView3D::_on_watched_changed() {
	_mark_dirty();
	if (dirty && redraw_mode == REDRAW_ON_CHANGE) {
		_try_redraw();
	}
}

void HtmlView3D::_on_watched_child_entered(Node *p_child) {
	_watch(p_child);
	_on_watched_changed();
}

// A Control a script put in a slot of the page draws by itself: its own draw, its visibility and its size are changes too.
void HtmlView3D::_watch(Node *p_node) {
	if (CanvasItem *item = Object::cast_to<CanvasItem>(p_node)) {
		if (p_node != view) {
			if (!item->is_connected("draw", callable_mp(this, &HtmlView3D::_on_watched_changed))) {
				item->connect("draw", callable_mp(this, &HtmlView3D::_on_watched_changed));
				item->connect("visibility_changed", callable_mp(this, &HtmlView3D::_on_watched_changed));
				item->connect("item_rect_changed", callable_mp(this, &HtmlView3D::_on_watched_changed));
			}
		}
	}
	if (!p_node->is_connected("child_entered_tree", callable_mp(this, &HtmlView3D::_on_watched_child_entered))) {
		p_node->connect("child_entered_tree", callable_mp(this, &HtmlView3D::_on_watched_child_entered));
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_watch(p_node->get_child(i));
	}
}

bool HtmlView3D::_try_redraw() {
	if (!is_inside_tree() || !is_visible_in_tree() || (!on_screen && !redraw_when_offscreen)) {
		return false; // stays dirty: it draws when the panel is shown or comes into view
	}
	if (max_redraw_rate > 0.0f && since_redraw < 1.0 / max_redraw_rate) {
		return false;
	}
	dirty = false;
	since_redraw = 0.0;
	if (redraw_mode != REDRAW_ALWAYS) {
		viewport->set_update_mode(SubViewport::UPDATE_ONCE);
	}
	redraw_count++;
	_request_blit();
	return true;
}

void HtmlView3D::_request_blit() {
	if (drawable.is_null()) {
		return;
	}
	blit_pending = true;
	if (!blit_requested && RenderingServer::get_singleton()) {
		blit_requested = true;
		RenderingServer::get_singleton()->request_frame_drawn_callback(callable_mp_static(&HtmlView3D::_frame_drawn).bind((uint64_t)get_instance_id()));
	}
}

void HtmlView3D::_frame_drawn(uint64_t p_id) {
	HtmlView3D *self = Object::cast_to<HtmlView3D>(ObjectDB::get_instance(ObjectID(p_id)));
	if (self) {
		self->_do_blit();
	}
}

// Runs once the frame that drew the viewport is over: copies the render target into a texture with a mip chain and builds the
// chain. The surface shows it from the next frame on (until then, the viewport's own texture).
void HtmlView3D::_do_blit() {
	blit_requested = false;
	if (!blit_pending || drawable.is_null()) {
		return;
	}
	blit_pending = false;
	if (blit_material.is_null()) {
		Ref<Shader> blit_shader;
		blit_shader.instantiate();
		blit_shader->set_code(BLIT_SHADER_CODE);
		blit_material.instantiate();
		blit_material->set_shader(blit_shader);
	}
	drawable->blit_rect(Rect2i(Vector2i(), resolution), viewport->get_texture(), Color(1, 1, 1, 1), 0, blit_material);
	drawable->generate_mipmaps();
	blit_count++;
	if (!drawable_ready) {
		drawable_ready = true;
		_apply_texture();
	}
}

void HtmlView3D::complete_redraw_for_test() {
	_do_blit();
}

void HtmlView3D::set_redraw_mode(RedrawMode p_mode) {
	ERR_FAIL_INDEX((int)p_mode, 3);
	redraw_mode = p_mode;
	if (p_mode == REDRAW_ALWAYS) {
		_update_always_mode();
	} else {
		viewport->set_update_mode(SubViewport::UPDATE_DISABLED);
		request_redraw();
	}
}

void HtmlView3D::set_max_redraw_rate(float p_rate) {
	max_redraw_rate = MAX(0.0f, p_rate);
}

void HtmlView3D::request_redraw() {
	dirty = true;
	if (redraw_mode != REDRAW_ALWAYS) {
		_try_redraw();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Rays

HtmlView3D::Hit HtmlView3D::_cached_local_hit(const Vector3 &p_origin, const Vector3 &p_direction) const {
	const Transform3D xform = get_global_transform();
	RayCache &c = ray_cache;
	if (!c.valid || c.origin != p_origin || c.direction != p_direction || c.xform != xform || c.size != size || c.shape != (int)shape || c.curve_angle != curve_angle || c.double_sided != double_sided || c.mesh_serial != mesh_serial) {
		const Transform3D inverse = xform.affine_inverse();
		c.hit = _raycast_local(inverse.xform(p_origin), inverse.basis.xform(p_direction), false);
		c.valid = true;
		c.origin = p_origin;
		c.direction = p_direction;
		c.xform = xform;
		c.size = size;
		c.shape = (int)shape;
		c.curve_angle = curve_angle;
		c.double_sided = double_sided;
		c.mesh_serial = mesh_serial;
	}
	return c.hit;
}

HtmlView3D::Hit HtmlView3D::raycast_hit(const Vector3 &p_origin, const Vector3 &p_direction, float p_max_distance) const {
	Hit hit = _cached_local_hit(p_origin, p_direction);
	if (hit.hit && p_max_distance > 0.0f && hit.t * p_direction.length() > p_max_distance) {
		hit.hit = false;
	}
	return hit;
}

Dictionary HtmlView3D::_hit_to_dictionary(const Hit &p_hit, const Vector3 &p_world_direction) const {
	Dictionary d;
	d["hit"] = p_hit.hit;
	if (!p_hit.hit) {
		return d;
	}
	const Transform3D gt = get_global_transform();
	d["point"] = gt.xform(p_hit.local_point);
	d["normal"] = gt.basis.inverse().transposed().xform(p_hit.local_normal).normalized();
	d["uv"] = p_hit.uv;
	d["page_position"] = p_hit.uv * Vector2(resolution);
	d["distance"] = p_hit.t * p_world_direction.length();
	return d;
}

Dictionary HtmlView3D::raycast(const Vector3 &p_origin, const Vector3 &p_direction, float p_max_distance) const {
	return _hit_to_dictionary(raycast_hit(p_origin, p_direction, p_max_distance), p_direction);
}

Vector3 HtmlView3D::page_to_world(const Vector2 &p_page) const {
	Vector3 local;
	_uv_to_local(p_page / Vector2(resolution), local);
	return get_global_transform().xform(local);
}

Vector2 HtmlView3D::world_to_page(const Vector3 &p_world) const {
	const Vector3 local = get_global_transform().affine_inverse().xform(p_world);
	switch (shape) {
		case SHAPE_QUAD:
			return Vector2(local.x / size.x + 0.5f, 0.5f - local.y / size.y) * Vector2(resolution);
		case SHAPE_CURVED: {
			if (Math::abs(curve_angle) < MIN_CURVE_DEGREES) {
				return Vector2(local.x / size.x + 0.5f, 0.5f - local.y / size.y) * Vector2(resolution);
			}
			const float a = _curve_radians();
			const float s = curve_angle > 0.0f ? 1.0f : -1.0f;
			const float cz = s * size.x / a;
			const float theta = Math::atan2(local.x, -s * (local.z - cz));
			return Vector2(theta / a + 0.5f, 0.5f - local.y / size.y) * Vector2(resolution);
		}
		case SHAPE_CUSTOM: {
			// The nearest triangle's UV at the point's projection.
			float best = Math::INF;
			Vector2 uv;
			for (const Tri &t : tris) {
				const Vector3 n = (t.b - t.a).cross(t.c - t.a);
				const float len2 = n.length_squared();
				if (len2 < 1e-16f) {
					continue;
				}
				const Vector3 q = local - t.a;
				const float dist = Math::abs(q.dot(n)) / Math::sqrt(len2);
				const Vector3 p = local - n * (q.dot(n) / len2);
				const Vector3 v0 = t.b - t.a, v1 = t.c - t.a, v2 = p - t.a;
				const float d00 = v0.dot(v0), d01 = v0.dot(v1), d11 = v1.dot(v1), d20 = v2.dot(v0), d21 = v2.dot(v1);
				const float den = d00 * d11 - d01 * d01;
				if (Math::is_zero_approx(den)) {
					continue;
				}
				const float bv = (d11 * d20 - d01 * d21) / den;
				const float bw = (d00 * d21 - d01 * d20) / den;
				if (bv < -0.01f || bw < -0.01f || bv + bw > 1.01f) {
					continue;
				}
				if (dist < best) {
					best = dist;
					uv = t.ua + (t.ub - t.ua) * bv + (t.uc - t.ua) * bw;
				}
			}
			return uv * Vector2(resolution);
		}
	}
	return Vector2();
}

Camera3D *HtmlView3D::_get_camera() const {
	if (!camera_path.is_empty()) {
		return Object::cast_to<Camera3D>(get_node_or_null(camera_path));
	}
	Viewport *vp = get_viewport();
	return vp ? vp->get_camera_3d() : nullptr;
}

// Another visible panel on the same ray that is nearer takes it.
bool HtmlView3D::_is_nearest(const Vector3 &p_origin, const Vector3 &p_direction, float p_t) const {
	for (const HtmlView3D *other : instances) {
		if (other == this || !other->mouse_input || !other->is_inside_tree() || !other->is_visible_in_tree() || other->get_viewport() != get_viewport()) {
			continue;
		}
		const Hit h = other->raycast_hit(p_origin, p_direction, other->max_pointer_distance);
		if (h.hit && h.t < p_t - 1e-5f) {
			return false;
		}
	}
	return true;
}

bool HtmlView3D::_occluded(const Vector3 &p_origin, const Vector3 &p_direction, float p_t) const {
#ifndef PHYSICS_3D_DISABLED
	if (occlusion_mask == 0 || !is_inside_tree()) {
		return false;
	}
	Ref<World3D> world = get_world_3d();
	if (world.is_null() || !world->get_direct_space_state()) {
		return false;
	}
	PhysicsServer3DTypes::RayParameters params;
	params.from = p_origin;
	params.to = p_origin + p_direction * (p_t * 0.999f);
	params.collision_mask = occlusion_mask;
	PhysicsServer3DTypes::RayResult result;
	return world->get_direct_space_state()->intersect_ray(params, result);
#else
	return false;
#endif
}

// ---------------------------------------------------------------------------------------------------------------------
// Pointers

void HtmlView3D::_enter_viewport() {
	if (!mouse_in_viewport) {
		mouse_in_viewport = true;
		viewport->notify_mouse_entered();
	}
}

void HtmlView3D::_leave_viewport() {
	if (mouse_in_viewport) {
		mouse_in_viewport = false;
		viewport->notify_mouse_exited();
	}
}

static void copy_modifiers(const Ref<InputEventWithModifiers> &p_from, const Ref<InputEventWithModifiers> &p_to) {
	if (p_from.is_valid()) {
		p_to->set_shift_pressed(p_from->is_shift_pressed());
		p_to->set_ctrl_pressed(p_from->is_ctrl_pressed());
		p_to->set_alt_pressed(p_from->is_alt_pressed());
		p_to->set_meta_pressed(p_from->is_meta_pressed());
	}
}

void HtmlView3D::_deliver_motion(int p_id, Pointer &p_pointer, const Vector2 &p_pos, const Ref<InputEventWithModifiers> &p_modifiers) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	mm->set_relative(p_pointer.has_pos ? p_pos - p_pointer.pos : Vector2());
	mm->set_button_mask(BitField<MouseButtonMask>(p_pointer.buttons));
	mm->set_pressure(p_pointer.buttons != 0 ? 1.0f : 0.0f);
	mm->set_device(p_id);
	copy_modifiers(p_modifiers, mm);
	p_pointer.pos = p_pos;
	p_pointer.has_pos = true;
	viewport->push_input(mm, true);
}

void HtmlView3D::_deliver_button(int p_id, Pointer &p_pointer, MouseButton p_button, bool p_pressed, bool p_double, const Ref<InputEventWithModifiers> &p_modifiers) {
	const bool wheel = p_button == MouseButton::WHEEL_UP || p_button == MouseButton::WHEEL_DOWN || p_button == MouseButton::WHEEL_LEFT || p_button == MouseButton::WHEEL_RIGHT;
	if (!wheel) {
		const uint32_t bit = (uint32_t)mouse_button_to_mask(p_button);
		if (p_pressed) {
			p_pointer.buttons |= bit;
		} else {
			p_pointer.buttons &= ~bit;
		}
	}
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pointer.pos);
	mb->set_global_position(p_pointer.pos);
	mb->set_button_index(p_button);
	mb->set_pressed(p_pressed);
	mb->set_double_click(p_double);
	mb->set_button_mask(BitField<MouseButtonMask>(p_pointer.buttons));
	mb->set_device(p_id);
	mb->set_factor(1.0f);
	copy_modifiers(p_modifiers, mb);
	viewport->push_input(mb, true);
}

// A pointer that is not the owner of the page cannot press while the owner holds a button down.
bool HtmlView3D::_pointer_blocked(int p_id) const {
	if (owner == -1 || owner == p_id) {
		return false;
	}
	const Pointer *o = pointers.getptr(owner);
	return o && o->buttons != 0;
}

HtmlView3D::Hit HtmlView3D::_pointer_hit(int p_id, const Vector3 &p_origin, const Vector3 &p_direction, bool p_drag) const {
	Hit hit = raycast_hit(p_origin, p_direction, max_pointer_distance);
	if (hit.hit && !p_drag) {
		if (!_is_nearest(p_origin, p_direction, hit.t) || _occluded(p_origin, p_direction, hit.t)) {
			hit.hit = false;
		}
	}
	return hit;
}

bool HtmlView3D::pointer_move(int p_id, const Vector3 &p_origin, const Vector3 &p_direction) {
	return _pointer_move(p_id, p_origin, p_direction, Ref<InputEventWithModifiers>());
}

bool HtmlView3D::_pointer_move(int p_id, const Vector3 &p_origin, const Vector3 &p_direction, const Ref<InputEventWithModifiers> &p_modifiers) {
	if (!is_inside_tree() || !is_visible_in_tree()) {
		pointer_exit(p_id);
		return false;
	}
	if (_held_elsewhere(p_id)) {
		// The same pointer holds a button on another panel (a drag that left it): that panel has it, and carries what it holds over
		// this one (view/html_view_3d_drag.cpp), so this page sees no hover and does not take the event.
		return false;
	}
	Pointer &p = pointers[p_id];
	const bool holding = p.inside && p.buttons != 0;
	Hit hit = _pointer_hit(p_id, p_origin, p_direction, holding);
	bool off_surface = false;
	Vector2 page = p.pos;
	if (hit.hit) {
		page = hit.uv * Vector2(resolution);
		p.last_tri = hit.tri;
	} else if (holding) {
		// A drag carries on past the edge: the same ray against the surface's own plane or cylinder, unbounded.
		const Transform3D inverse = get_global_transform().affine_inverse();
		const Hit beyond = _raycast_local(inverse.xform(p_origin), inverse.basis.xform(p_direction), true, p.last_tri);
		if (beyond.hit) {
			page = beyond.uv * Vector2(resolution);
		}
		off_surface = true;
	} else {
		if (p.inside) {
			p.inside = false;
			p.on_surface = false;
			p.has_pos = false;
			if (owner == p_id) {
				owner = -1;
				_leave_viewport();
			}
			emit_signal(SNAME("pointer_exited"), p_id);
		}
		return false;
	}
	p.on_surface = !off_surface;
	if (_pointer_blocked(p_id)) {
		return hit.hit;
	}
	if (!p.inside) {
		p.inside = true;
		p.has_pos = false;
		emit_signal(SNAME("pointer_entered"), p_id);
	}
	owner = p_id;
	_enter_viewport();
	if (!p.has_pos || page != p.pos) {
		_deliver_motion(p_id, p, page, p_modifiers);
	}
	_drag_update(p_id, p_origin, p_direction);
	return true;
}

bool HtmlView3D::pointer_button(int p_id, MouseButton p_button, bool p_pressed) {
	return _pointer_button(p_id, p_button, p_pressed, false, Ref<InputEventWithModifiers>());
}

bool HtmlView3D::_pointer_button(int p_id, MouseButton p_button, bool p_pressed, bool p_double_from_event, const Ref<InputEventWithModifiers> &p_modifiers) {
	Pointer *p = pointers.getptr(p_id);
	if (!p || !p->inside || _pointer_blocked(p_id)) {
		return false;
	}
	owner = p_id;
	bool dbl = p_double_from_event;
	if (p_pressed) {
		// The view's interaction clock, as the 2D view's click counts use: the wall clock, or the view's own when it is stepped by hand.
		const uint64_t now = view->interaction_msec();
		if (!dbl && p_button == p->last_press_button && now - p->last_press_msec < DOUBLE_CLICK_MSEC && p->last_press_pos.distance_to(p->pos) < DOUBLE_CLICK_DISTANCE) {
			dbl = true;
		}
		p->last_press_msec = now;
		p->last_press_pos = p->pos;
		p->last_press_button = dbl ? MouseButton::NONE : p_button; // a third press is a new click
	}
	if (!p_pressed && p_button == MouseButton::LEFT) {
		_drag_release(p_id); // a drag that left the page ends where the ray is
	}
	_deliver_button(p_id, *p, p_button, p_pressed, dbl, p_modifiers);
	if (p_pressed && focus_on_click) {
		grab_focus();
	}
	if (!p_pressed && p->buttons == 0 && !p->on_surface) {
		// Let go off the page: the pointer is no longer over it.
		pointer_exit(p_id);
	}
	return true;
}

bool HtmlView3D::pointer_scroll(int p_id, const Vector2 &p_notches) {
	Pointer *p = pointers.getptr(p_id);
	if (!p || !p->inside || _pointer_blocked(p_id)) {
		return false;
	}
	owner = p_id;
	const MouseButton buttons[2] = { p_notches.y < 0.0f ? MouseButton::WHEEL_UP : MouseButton::WHEEL_DOWN, p_notches.x < 0.0f ? MouseButton::WHEEL_LEFT : MouseButton::WHEEL_RIGHT };
	const float amounts[2] = { (float)Math::abs(p_notches.y), (float)Math::abs(p_notches.x) };
	for (int i = 0; i < 2; i++) {
		if (amounts[i] <= 0.0f) {
			continue;
		}
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_position(p->pos);
		mb->set_global_position(p->pos);
		mb->set_button_index(buttons[i]);
		mb->set_pressed(true);
		mb->set_button_mask(BitField<MouseButtonMask>(p->buttons));
		mb->set_factor(amounts[i]);
		mb->set_device(p_id);
		viewport->push_input(mb, true);
		mb = mb->duplicate();
		mb->set_pressed(false);
		viewport->push_input(mb, true);
	}
	return true;
}

void HtmlView3D::pointer_exit(int p_id) {
	Pointer *p = pointers.getptr(p_id);
	if (!p) {
		return;
	}
	const bool was_inside = p->inside;
	_drag_abort(p_id);
	p->inside = false;
	p->on_surface = false;
	p->has_pos = false;
	// A button still down is let go of, as the pointer left.
	if (p->buttons != 0) {
		for (int b = 1; b <= 9; b++) {
			if (p->buttons & (1u << (b - 1))) {
				_deliver_button(p_id, *p, (MouseButton)b, false, false, Ref<InputEventWithModifiers>());
			}
		}
		p->buttons = 0;
	}
	if (owner == p_id) {
		owner = -1;
		_leave_viewport();
	}
	if (was_inside) {
		emit_signal(SNAME("pointer_exited"), p_id);
	}
}

bool HtmlView3D::is_pointer_inside(int p_id) const {
	const Pointer *p = pointers.getptr(p_id);
	return p && p->inside;
}

Vector2 HtmlView3D::get_pointer_position(int p_id) const {
	const Pointer *p = pointers.getptr(p_id);
	return p ? p->pos : Vector2();
}

// ---------------------------------------------------------------------------------------------------------------------
// Input

void HtmlView3D::_mouse_event(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_null() || !mouse_input || !is_visible_in_tree()) {
		return;
	}
	Camera3D *camera = _get_camera();
	Viewport *vp = get_viewport();
	if (!camera || !vp) {
		return;
	}
	Vector2 pos = mouse->get_position();
	if (Input::get_singleton() && Input::get_singleton()->get_mouse_mode() == Input::MouseMode::MOUSE_MODE_CAPTURED) {
		pos = vp->get_visible_rect().size * 0.5f; // a captured mouse points through the middle of the screen
	}
	const Vector3 origin = camera->project_ray_origin(pos);
	const Vector3 direction = camera->project_ray_normal(pos);
	Ref<InputEventWithModifiers> mods = p_event;
	Ref<InputEventMouseButton> mb = p_event;
	const bool inside = _pointer_move(0, origin, direction, mods);
	if (mb.is_valid()) {
		const MouseButton button = mb->get_button_index();
		bool handled = false;
		if (button == MouseButton::WHEEL_UP || button == MouseButton::WHEEL_DOWN || button == MouseButton::WHEEL_LEFT || button == MouseButton::WHEEL_RIGHT) {
			if (mb->is_pressed() && inside) {
				const float f = mb->get_factor() > 0.0f ? mb->get_factor() : 1.0f;
				Vector2 notches;
				notches.y = button == MouseButton::WHEEL_UP ? -f : (button == MouseButton::WHEEL_DOWN ? f : 0.0f);
				notches.x = button == MouseButton::WHEEL_LEFT ? -f : (button == MouseButton::WHEEL_RIGHT ? f : 0.0f);
				handled = pointer_scroll(0, notches);
			} else {
				handled = inside;
			}
		} else {
			handled = _pointer_button(0, button, mb->is_pressed(), mb->is_double_click(), mods);
			if (!inside && !handled && mb->is_pressed() && focused && focus_on_click) {
				release_focus(); // a click on anything else
			}
		}
		if (handled && consume_input) {
			vp->set_input_as_handled();
		}
	} else if (inside && consume_input && Object::cast_to<InputEventMouseMotion>(p_event.ptr())) {
		vp->set_input_as_handled();
	}
}

void HtmlView3D::input(const Ref<InputEvent> &p_event) {
	if (p_event.is_null()) {
		return;
	}
	if (Object::cast_to<InputEventMouse>(p_event.ptr())) {
		_mouse_event(p_event);
		return;
	}
	if (!focused || !gamepad_input || !is_visible_in_tree()) {
		return;
	}
	const bool routed = Object::cast_to<InputEventKey>(p_event.ptr()) || Object::cast_to<InputEventJoypadButton>(p_event.ptr()) || Object::cast_to<InputEventJoypadMotion>(p_event.ptr()) || Object::cast_to<InputEventAction>(p_event.ptr());
	if (!routed) {
		return;
	}
	viewport->push_input(p_event, true);
	if (consume_input && viewport->is_input_handled()) {
		get_viewport()->set_input_as_handled();
	}
}

void HtmlView3D::grab_focus() {
	if (focused) {
		return;
	}
	for (HtmlView3D *other : instances) {
		if (other != this && other->focused) {
			other->release_focus();
		}
	}
	focused = true;
	if (is_inside_tree() && view->is_inside_tree()) {
		view->grab_focus();
		view->focus_first(true);
	}
}

void HtmlView3D::release_focus() {
	if (!focused) {
		return;
	}
	focused = false;
	if (view->is_inside_tree() && view->has_focus()) {
		view->release_focus();
	}
}

void HtmlView3D::set_mouse_input(bool p_enabled) {
	mouse_input = p_enabled;
	if (!p_enabled) {
		pointer_exit(0);
	}
}

// ---------------------------------------------------------------------------------------------------------------------

void HtmlView3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (anisotropy != ANISOTROPY_DEFAULT) {
				set_anisotropy(anisotropy);
			}
			hdr_poll_time = 1e9;
			_hdr_poll(0.0);
			_update_page_processing();
			request_redraw();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (focused) {
				release_focus();
			}
			Vector<int> routed_ids;
			for (const KeyValue<int, DragRoute> &kv : drag_routes) {
				routed_ids.push_back(kv.key);
			}
			for (int id : routed_ids) {
				_drag_abort(id, true); // leaving the tree: the ghost and the anchor go at the end of the frame
			}
			for (KeyValue<int, Pointer> &kv : pointers) {
				kv.value.inside = false;
				kv.value.buttons = 0;
			}
			owner = -1;
			mouse_in_viewport = false;
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			_update_page_processing();
			if (is_visible_in_tree()) {
				request_redraw();
			} else {
				for (const KeyValue<int, Pointer> &kv : pointers) {
					if (kv.value.inside) {
						Vector<int> ids;
						for (const KeyValue<int, Pointer> &k2 : pointers) {
							ids.push_back(k2.key);
						}
						for (int id : ids) {
							pointer_exit(id);
						}
						break;
					}
				}
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (!drag_routes.is_empty()) {
				_drag_tick();
			}
			since_redraw += get_process_delta_time();
			_hdr_poll(get_process_delta_time());
			if (redraw_mode == REDRAW_ALWAYS) {
				if (on_screen || redraw_when_offscreen) {
					_request_blit();
				}
			} else {
				if (redraw_mode == REDRAW_ON_CHANGE && view->display_list_uses_time()) {
					_mark_dirty(); // a shader draws TIME: nothing in the page changes, and the picture does
				}
				if (dirty) {
					_try_redraw();
				}
			}
		} break;
	}
}

void HtmlView3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_view"), &HtmlView3D::get_view);
	ClassDB::bind_method(D_METHOD("get_sub_viewport"), &HtmlView3D::get_sub_viewport);
	ClassDB::bind_method(D_METHOD("get_mesh_instance"), &HtmlView3D::get_mesh_instance);
	ClassDB::bind_method(D_METHOD("get_texture"), &HtmlView3D::get_texture);

	ClassDB::bind_method(D_METHOD("set_document", "document"), &HtmlView3D::set_document);
	ClassDB::bind_method(D_METHOD("get_document"), &HtmlView3D::get_document);
	ClassDB::bind_method(D_METHOD("set_stylesheets", "stylesheets"), &HtmlView3D::set_stylesheets);
	ClassDB::bind_method(D_METHOD("get_stylesheets"), &HtmlView3D::get_stylesheets);
	ClassDB::bind_method(D_METHOD("load_html_string", "html", "base_path"), &HtmlView3D::load_html_string, DEFVAL(""));

	ClassDB::bind_method(D_METHOD("set_size", "size"), &HtmlView3D::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &HtmlView3D::get_size);
	ClassDB::bind_method(D_METHOD("set_resolution", "resolution"), &HtmlView3D::set_resolution);
	ClassDB::bind_method(D_METHOD("get_resolution"), &HtmlView3D::get_resolution);
	ClassDB::bind_method(D_METHOD("set_shape", "shape"), &HtmlView3D::set_shape);
	ClassDB::bind_method(D_METHOD("get_shape"), &HtmlView3D::get_shape);
	ClassDB::bind_method(D_METHOD("set_curve_angle", "degrees"), &HtmlView3D::set_curve_angle);
	ClassDB::bind_method(D_METHOD("get_curve_angle"), &HtmlView3D::get_curve_angle);
	ClassDB::bind_method(D_METHOD("set_curve_segments", "segments"), &HtmlView3D::set_curve_segments);
	ClassDB::bind_method(D_METHOD("get_curve_segments"), &HtmlView3D::get_curve_segments);
	ClassDB::bind_method(D_METHOD("set_custom_mesh", "mesh"), &HtmlView3D::set_custom_mesh);
	ClassDB::bind_method(D_METHOD("get_custom_mesh"), &HtmlView3D::get_custom_mesh);
	ClassDB::bind_method(D_METHOD("set_double_sided", "enabled"), &HtmlView3D::set_double_sided);
	ClassDB::bind_method(D_METHOD("is_double_sided"), &HtmlView3D::is_double_sided);
	ClassDB::bind_method(D_METHOD("set_transparent", "enabled"), &HtmlView3D::set_transparent);
	ClassDB::bind_method(D_METHOD("is_transparent"), &HtmlView3D::is_transparent);
	ClassDB::bind_method(D_METHOD("set_background_color", "color"), &HtmlView3D::set_background_color);
	ClassDB::bind_method(D_METHOD("get_background_color"), &HtmlView3D::get_background_color);
	ClassDB::bind_method(D_METHOD("set_shading", "shading"), &HtmlView3D::set_shading);
	ClassDB::bind_method(D_METHOD("get_shading"), &HtmlView3D::get_shading);
	ClassDB::bind_method(D_METHOD("set_brightness", "brightness"), &HtmlView3D::set_brightness);
	ClassDB::bind_method(D_METHOD("get_brightness"), &HtmlView3D::get_brightness);
	ClassDB::bind_method(D_METHOD("set_paper_white", "nits"), &HtmlView3D::set_paper_white);
	ClassDB::bind_method(D_METHOD("get_paper_white"), &HtmlView3D::get_paper_white);
	ClassDB::bind_method(D_METHOD("get_hdr_multiplier"), &HtmlView3D::get_hdr_multiplier);
	ClassDB::bind_method(D_METHOD("set_hdr_test_environment", "active", "enabled", "reference_nits"), &HtmlView3D::set_hdr_test_environment, DEFVAL(false), DEFVAL(0.0f));
	ClassDB::bind_method(D_METHOD("set_custom_material", "material"), &HtmlView3D::set_custom_material);
	ClassDB::bind_method(D_METHOD("get_custom_material"), &HtmlView3D::get_custom_material);
	ClassDB::bind_method(D_METHOD("set_texture_parameter", "name"), &HtmlView3D::set_texture_parameter);
	ClassDB::bind_method(D_METHOD("get_texture_parameter"), &HtmlView3D::get_texture_parameter);
	ClassDB::bind_method(D_METHOD("set_mipmaps", "enabled"), &HtmlView3D::set_mipmaps);
	ClassDB::bind_method(D_METHOD("is_mipmaps"), &HtmlView3D::has_mipmaps);
	ClassDB::bind_method(D_METHOD("set_anisotropy", "level"), &HtmlView3D::set_anisotropy);
	ClassDB::bind_method(D_METHOD("get_anisotropy"), &HtmlView3D::get_anisotropy);
	ClassDB::bind_method(D_METHOD("set_lod_bias", "bias"), &HtmlView3D::set_lod_bias);
	ClassDB::bind_method(D_METHOD("get_lod_bias"), &HtmlView3D::get_lod_bias);

	ClassDB::bind_method(D_METHOD("set_redraw_mode", "mode"), &HtmlView3D::set_redraw_mode);
	ClassDB::bind_method(D_METHOD("get_redraw_mode"), &HtmlView3D::get_redraw_mode);
	ClassDB::bind_method(D_METHOD("set_max_redraw_rate", "rate"), &HtmlView3D::set_max_redraw_rate);
	ClassDB::bind_method(D_METHOD("get_max_redraw_rate"), &HtmlView3D::get_max_redraw_rate);
	ClassDB::bind_method(D_METHOD("request_redraw"), &HtmlView3D::request_redraw);
	ClassDB::bind_method(D_METHOD("get_redraw_count"), &HtmlView3D::get_redraw_count);
	ClassDB::bind_method(D_METHOD("set_redraw_when_offscreen", "enabled"), &HtmlView3D::set_redraw_when_offscreen);
	ClassDB::bind_method(D_METHOD("get_redraw_when_offscreen"), &HtmlView3D::get_redraw_when_offscreen);
	ClassDB::bind_method(D_METHOD("is_on_screen"), &HtmlView3D::is_on_screen);
	ClassDB::bind_method(D_METHOD("get_blit_count"), &HtmlView3D::get_blit_count);

	ClassDB::bind_method(D_METHOD("set_mouse_input", "enabled"), &HtmlView3D::set_mouse_input);
	ClassDB::bind_method(D_METHOD("is_mouse_input"), &HtmlView3D::has_mouse_input);
	ClassDB::bind_method(D_METHOD("set_camera_path", "path"), &HtmlView3D::set_camera_path);
	ClassDB::bind_method(D_METHOD("get_camera_path"), &HtmlView3D::get_camera_path);
	ClassDB::bind_method(D_METHOD("set_occlusion_mask", "mask"), &HtmlView3D::set_occlusion_mask);
	ClassDB::bind_method(D_METHOD("get_occlusion_mask"), &HtmlView3D::get_occlusion_mask);
	ClassDB::bind_method(D_METHOD("set_max_pointer_distance", "distance"), &HtmlView3D::set_max_pointer_distance);
	ClassDB::bind_method(D_METHOD("get_max_pointer_distance"), &HtmlView3D::get_max_pointer_distance);
	ClassDB::bind_method(D_METHOD("set_consume_input", "enabled"), &HtmlView3D::set_consume_input);
	ClassDB::bind_method(D_METHOD("get_consume_input"), &HtmlView3D::get_consume_input);
	ClassDB::bind_method(D_METHOD("set_focus_on_click", "enabled"), &HtmlView3D::set_focus_on_click);
	ClassDB::bind_method(D_METHOD("get_focus_on_click"), &HtmlView3D::get_focus_on_click);
	ClassDB::bind_method(D_METHOD("set_gamepad_input", "enabled"), &HtmlView3D::set_gamepad_input);
	ClassDB::bind_method(D_METHOD("is_gamepad_input"), &HtmlView3D::has_gamepad_input);

	ClassDB::bind_method(D_METHOD("raycast", "origin", "direction", "max_distance"), &HtmlView3D::raycast, DEFVAL(0.0f));
	ClassDB::bind_method(D_METHOD("page_to_world", "page_position"), &HtmlView3D::page_to_world);
	ClassDB::bind_method(D_METHOD("world_to_page", "world_position"), &HtmlView3D::world_to_page);
	ClassDB::bind_method(D_METHOD("pointer_move", "pointer_id", "origin", "direction"), &HtmlView3D::pointer_move);
	ClassDB::bind_method(D_METHOD("pointer_button", "pointer_id", "button", "pressed"), &HtmlView3D::pointer_button);
	ClassDB::bind_method(D_METHOD("pointer_scroll", "pointer_id", "notches"), &HtmlView3D::pointer_scroll);
	ClassDB::bind_method(D_METHOD("pointer_exit", "pointer_id"), &HtmlView3D::pointer_exit);
	ClassDB::bind_method(D_METHOD("is_pointer_inside", "pointer_id"), &HtmlView3D::is_pointer_inside);
	ClassDB::bind_method(D_METHOD("get_pointer_position", "pointer_id"), &HtmlView3D::get_pointer_position);
	ClassDB::bind_method(D_METHOD("get_pointer_owner"), &HtmlView3D::get_pointer_owner);
	ClassDB::bind_method(D_METHOD("get_drag_route", "pointer_id"), &HtmlView3D::get_drag_route, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("grab_focus"), &HtmlView3D::grab_focus);
	ClassDB::bind_method(D_METHOD("release_focus"), &HtmlView3D::release_focus);
	ClassDB::bind_method(D_METHOD("has_focus"), &HtmlView3D::has_focus);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "document", PROPERTY_HINT_RESOURCE_TYPE, "HtmlDocument"), "set_document", "get_document");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "stylesheets", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("CssStyleSheet")), "set_stylesheets", "get_stylesheets");
	ADD_GROUP("Surface", "");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "size", PROPERTY_HINT_NONE, "suffix:m"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "resolution", PROPERTY_HINT_NONE, "suffix:px"), "set_resolution", "get_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shape", PROPERTY_HINT_ENUM, "Quad,Curved,Custom Mesh"), "set_shape", "get_shape");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "curve_angle", PROPERTY_HINT_RANGE, "-350,350,0.5,suffix:deg"), "set_curve_angle", "get_curve_angle");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "curve_segments", PROPERTY_HINT_RANGE, "1,256,1"), "set_curve_segments", "get_curve_segments");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "custom_mesh", PROPERTY_HINT_RESOURCE_TYPE, "Mesh"), "set_custom_mesh", "get_custom_mesh");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "double_sided"), "set_double_sided", "is_double_sided");
	ADD_GROUP("Look", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "transparent"), "set_transparent", "is_transparent");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "background_color"), "set_background_color", "get_background_color");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shading", PROPERTY_HINT_ENUM, "Emissive,Lit"), "set_shading", "get_shading");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "brightness", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_brightness", "get_brightness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "paper_white", PROPERTY_HINT_RANGE, "0,10000,1,or_greater,suffix:nits"), "set_paper_white", "get_paper_white");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "custom_material", PROPERTY_HINT_RESOURCE_TYPE, "ShaderMaterial"), "set_custom_material", "get_custom_material");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "texture_parameter"), "set_texture_parameter", "get_texture_parameter");
	ADD_GROUP("Filtering", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "mipmaps"), "set_mipmaps", "is_mipmaps");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "anisotropy", PROPERTY_HINT_ENUM, "Default,2x,4x,8x,16x"), "set_anisotropy", "get_anisotropy");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lod_bias", PROPERTY_HINT_RANGE, "-4,4,0.05"), "set_lod_bias", "get_lod_bias");
	ADD_GROUP("Redraw", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "redraw_mode", PROPERTY_HINT_ENUM, "On Change,Always,Manual"), "set_redraw_mode", "get_redraw_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "redraw_when_offscreen"), "set_redraw_when_offscreen", "get_redraw_when_offscreen");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_redraw_rate", PROPERTY_HINT_RANGE, "0,240,1,or_greater,suffix:Hz"), "set_max_redraw_rate", "get_max_redraw_rate");
	ADD_GROUP("Input", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "mouse_input"), "set_mouse_input", "is_mouse_input");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "camera_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Camera3D"), "set_camera_path", "get_camera_path");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "occlusion_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_occlusion_mask", "get_occlusion_mask");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_pointer_distance", PROPERTY_HINT_RANGE, "0,1000,0.1,or_greater,suffix:m"), "set_max_pointer_distance", "get_max_pointer_distance");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "consume_input"), "set_consume_input", "get_consume_input");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "focus_on_click"), "set_focus_on_click", "get_focus_on_click");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "gamepad_input"), "set_gamepad_input", "is_gamepad_input");

	ADD_SIGNAL(MethodInfo("pointer_entered", PropertyInfo(Variant::INT, "pointer_id")));
	ADD_SIGNAL(MethodInfo("pointer_exited", PropertyInfo(Variant::INT, "pointer_id")));

	BIND_ENUM_CONSTANT(SHAPE_QUAD);
	BIND_ENUM_CONSTANT(SHAPE_CURVED);
	BIND_ENUM_CONSTANT(SHAPE_CUSTOM);
	BIND_ENUM_CONSTANT(REDRAW_ON_CHANGE);
	BIND_ENUM_CONSTANT(REDRAW_ALWAYS);
	BIND_ENUM_CONSTANT(REDRAW_MANUAL);
	BIND_ENUM_CONSTANT(SHADING_EMISSIVE);
	BIND_ENUM_CONSTANT(SHADING_LIT);
	BIND_ENUM_CONSTANT(ANISOTROPY_DEFAULT);
	BIND_ENUM_CONSTANT(ANISOTROPY_2X);
	BIND_ENUM_CONSTANT(ANISOTROPY_4X);
	BIND_ENUM_CONSTANT(ANISOTROPY_8X);
	BIND_ENUM_CONSTANT(ANISOTROPY_16X);

	// Deprecated names (html_deprecation.h).
	ClassDB::bind_method(D_METHOD("has_mipmaps"), &HtmlView3D::_deprecated_has_mipmaps);
	ClassDB::bind_method(D_METHOD("has_mouse_input"), &HtmlView3D::_deprecated_has_mouse_input);
	ClassDB::bind_method(D_METHOD("has_gamepad_input"), &HtmlView3D::_deprecated_has_gamepad_input);
}

#endif // _3D_DISABLED
