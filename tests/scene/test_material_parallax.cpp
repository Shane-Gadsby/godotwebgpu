/**************************************************************************/
/*  test_material_parallax.cpp                                            */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_material_parallax)

#ifndef _3D_DISABLED // (without 3D nothing sets BaseMaterial3D up)

#include "scene/resources/material.h"
#include "servers/rendering/rendering_server.h"

namespace TestMaterialParallax {

static String generated_code(const Ref<StandardMaterial3D> &p_material) {
	BaseMaterial3D::flush_changes();
	return RS::get_singleton()->shader_get_code(p_material->get_shader_rid());
}

static bool has_uniform(const Ref<StandardMaterial3D> &p_material, const String &p_name) {
	List<PropertyInfo> list;
	RS::get_singleton()->get_shader_parameter_list(p_material->get_shader_rid(), &list);
	for (const PropertyInfo &info : list) {
		if (info.name == p_name) {
			return true;
		}
	}
	return false;
}

static Ref<StandardMaterial3D> parallax_material(bool p_deep) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_feature(BaseMaterial3D::FEATURE_HEIGHT_MAPPING, true);
	material->set_heightmap_deep_parallax(p_deep);
	return material;
}

// The height block as it was before the options existed, to the character.
static const char *DEEP_BLOCK = R"(		float weight = after_depth / (after_depth - before_depth);
		ofs = mix(ofs, prev_ofs, weight);
		base_uv = ofs;
	}
)";
static const char *DEEP_START = R"(		vec3 view_dir = normalize(normalize(-VERTEX + EYE_OFFSET) * mat3(TANGENT * heightmap_flip.x, -BINORMAL * heightmap_flip.y, NORMAL));

		// Height Deep Parallax: Enabled
)";
static const char *SIMPLE_BLOCK = R"(		vec3 view_dir = normalize(normalize(-VERTEX + EYE_OFFSET) * mat3(TANGENT * heightmap_flip.x, -BINORMAL * heightmap_flip.y, NORMAL));
		float depth = 1.0 - texture(texture_heightmap, base_uv).r;
		vec2 ofs = base_uv - view_dir.xy * depth * heightmap_scale * 0.01;
		base_uv = ofs;
	}
)";

TEST_CASE("[SceneTree][BaseMaterial3D] Parallax options are off by default and write nothing") {
	const Ref<StandardMaterial3D> deep = parallax_material(true);
	CHECK_FALSE(deep->is_heightmap_depth_offset_enabled());
	CHECK_FALSE(deep->is_heightmap_self_shadow_enabled());
	CHECK_FALSE(deep->is_heightmap_clip_edges_enabled());
	CHECK(deep->get_heightmap_refine_steps() == 0);
	CHECK(deep->get_heightmap_self_shadow_steps() == 16);

	const String deep_code = generated_code(deep);
	CHECK(deep_code.contains(DEEP_START));
	CHECK(deep_code.contains(DEEP_BLOCK));

	const Ref<StandardMaterial3D> simple = parallax_material(false);
	const String simple_code = generated_code(simple);
	CHECK(simple_code.contains(SIMPLE_BLOCK));

	for (const String &code : { deep_code, simple_code }) {
		for (const char *added : { "height_uv_dx", "height_hit", "MAIN_LIGHT", "DECAL_VERTEX", "LIGHT_VERTEX", "DEPTH =", "discard", "textureGrad", "heightmap_self_shadow_steps", "heightmap_refine_steps" }) {
			CHECK_FALSE_MESSAGE(code.contains(added), added);
		}
	}
}

TEST_CASE("[SceneTree][BaseMaterial3D] Each parallax option writes its code and takes it away again") {
	for (const bool deep : { true, false }) {
		CAPTURE(deep);
		const Ref<StandardMaterial3D> material = parallax_material(deep);
		const String off = generated_code(material);

		material->set_heightmap_depth_offset(true);
		String code = generated_code(material);
		CHECK(code.contains("DEPTH = displaced_clip.z / displaced_clip.w;"));
		CHECK(code.contains("DECAL_VERTEX = displaced;"));
		CHECK_FALSE(code.contains("MAIN_LIGHT_VISIBILITY"));
		// Only a shader which parses lists its uniforms, so this also covers the new built-ins.
		CHECK(has_uniform(material, "heightmap_scale"));
		material->set_heightmap_depth_offset(false);
		CHECK(generated_code(material) == off);

		material->set_heightmap_self_shadow(true);
		code = generated_code(material);
		CHECK(code.contains("MAIN_LIGHT_VISIBILITY = "));
		CHECK_FALSE(code.contains("DEPTH ="));
		CHECK(has_uniform(material, "heightmap_self_shadow_steps"));
		material->set_heightmap_self_shadow(false);
		CHECK(generated_code(material) == off);

		material->set_heightmap_clip_edges(true);
		code = generated_code(material);
		CHECK(code.contains("discard;"));
		CHECK(has_uniform(material, "heightmap_scale"));
		material->set_heightmap_clip_edges(false);
		CHECK(generated_code(material) == off);

		// Refinement narrows the deep march's last layer, so without deep parallax it has nothing to do.
		material->set_heightmap_refine_steps(5);
		code = generated_code(material);
		CHECK(code.contains("Height Refinement") == deep);
		CHECK(has_uniform(material, "heightmap_refine_steps") == deep);
		material->set_heightmap_refine_steps(0);
		CHECK(generated_code(material) == off);

		// All together.
		material->set_heightmap_depth_offset(true);
		material->set_heightmap_self_shadow(true);
		material->set_heightmap_clip_edges(true);
		material->set_heightmap_refine_steps(5);
		CHECK(has_uniform(material, "heightmap_self_shadow_steps"));
	}
}

} // namespace TestMaterialParallax

#endif // _3D_DISABLED
