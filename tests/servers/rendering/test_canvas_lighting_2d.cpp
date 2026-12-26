/**************************************************************************/
/*  test_canvas_lighting_2d.cpp                                           */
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

TEST_FORCE_LINK(test_canvas_lighting_2d)

#include "servers/rendering/canvas_lighting_2d.h"

namespace TestCanvasLighting2D {

typedef RendererCanvasRender::Item Item;
typedef RendererCanvasRender::Light Light;

// A list of lights in the order given (the order of the canvas's light list), all reaching a 100 x 100 item.
struct Fixture {
	Item item;
	LocalVector<Light *> lights;
	Light *head = nullptr;

	Fixture() {
		item.global_rect_cache = Rect2(0, 0, 100, 100);
		item.z_final = 0;
	}
	~Fixture() {
		for (Light *light : lights) {
			memdelete(light);
		}
	}
	Light *add(float p_energy, Vector2 p_position = Vector2(50, 50), int p_item_mask = 1) {
		Light *light = memnew(Light);
		light->render_index_cache = lights.size();
		light->energy = p_energy;
		light->item_mask = p_item_mask;
		light->xform_cache = Transform2D(0, p_position);
		light->rect_cache = Rect2(p_position - Vector2(64, 64), Vector2(128, 128));
		if (!lights.is_empty()) {
			lights[lights.size() - 1]->next_ptr = light;
		} else {
			head = light;
		}
		lights.push_back(light);
		return light;
	}
	LocalVector<int> select(CanvasLighting2D::LightSelection p_selection, uint32_t &r_candidates, uint16_t *r_shadow_mask = nullptr) {
		uint8_t index[CanvasLighting2D::MAX_ITEM_LIGHTS];
		uint16_t shadow_mask = 0;
		uint32_t count = CanvasLighting2D::select_item_lights(&item, head, p_selection, CanvasLighting2D::MAX_ITEM_LIGHTS, index, shadow_mask, r_candidates);
		if (r_shadow_mask) {
			*r_shadow_mask = shadow_mask;
		}
		LocalVector<int> result;
		for (uint32_t i = 0; i < count; i++) {
			result.push_back(index[i]);
		}
		return result;
	}
};

TEST_CASE("[CanvasLighting2D] Lights up to the limit are all used, in list order, whatever the selection") {
	Fixture f;
	for (int i = 0; i < 15; i++) {
		f.add(1.0f + i);
	}
	for (CanvasLighting2D::LightSelection selection : { CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, CanvasLighting2D::LIGHT_SELECTION_LIST_ORDER }) {
		uint32_t candidates = 0;
		LocalVector<int> used = f.select(selection, candidates);
		CHECK(candidates == 15);
		REQUIRE(used.size() == 15);
		for (int i = 0; i < 15; i++) {
			CHECK(used[i] == i);
		}
	}
}

TEST_CASE("[CanvasLighting2D] List order keeps the first 15 lights and counts the rest") {
	Fixture f;
	for (int i = 0; i < 24; i++) {
		f.add(0.1f + i);
	}
	uint32_t candidates = 0;
	LocalVector<int> used = f.select(CanvasLighting2D::LIGHT_SELECTION_LIST_ORDER, candidates);
	CHECK(candidates == 24);
	REQUIRE(used.size() == 15);
	for (int i = 0; i < 15; i++) {
		CHECK(used[i] == i);
	}
}

TEST_CASE("[CanvasLighting2D] Importance keeps the 15 strongest lights, still in list order") {
	Fixture f;
	for (int i = 0; i < 24; i++) {
		f.add(0.1f + i); // energy grows along the list: the first nine are the weakest
	}
	uint32_t candidates = 0;
	LocalVector<int> used = f.select(CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, candidates);
	CHECK(candidates == 24);
	REQUIRE(used.size() == 15);
	for (int i = 0; i < 15; i++) {
		CHECK(used[i] == 9 + i);
	}
}

TEST_CASE("[CanvasLighting2D] Importance weighs brightness, distance and color, and ties go to the earlier light") {
	Fixture f;
	// 16 lights of the same strength, but the first one is far from the item: it is the one left out.
	f.add(1.0f, Vector2(50, 50 + 60));
	for (int i = 0; i < 15; i++) {
		f.add(1.0f, Vector2(50, 50));
	}
	uint32_t candidates = 0;
	LocalVector<int> used = f.select(CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, candidates);
	CHECK(candidates == 16);
	REQUIRE(used.size() == 15);
	CHECK(used[0] == 1);

	// Equal lights: the first 15 stay, so the choice does not flicker from frame to frame.
	Fixture g;
	for (int i = 0; i < 20; i++) {
		g.add(1.0f);
	}
	used = g.select(CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, candidates);
	REQUIRE(used.size() == 15);
	for (int i = 0; i < 15; i++) {
		CHECK(used[i] == i);
	}

	// A dim color is a weak light however high its energy field reads.
	Fixture h;
	for (int i = 0; i < 16; i++) {
		Light *light = h.add(1.0f);
		light->color = i == 3 ? Color(0.05, 0.05, 0.05) : Color(1, 1, 1);
	}
	used = h.select(CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, candidates);
	REQUIRE(used.size() == 15);
	CHECK(!used.has(3));
}

TEST_CASE("[CanvasLighting2D] Lights that do not reach the item are not candidates") {
	Fixture f;
	f.add(1.0f);
	Light *masked = f.add(1.0f, Vector2(50, 50), 2); // another light layer
	Light *far_away = f.add(1.0f, Vector2(1000, 1000));
	Light *off = f.add(1.0f);
	off->render_index_cache = -1; // over the render's limit
	Light *z_out = f.add(1.0f);
	z_out->z_min = 5;
	z_out->z_max = 10;
	CHECK(masked != nullptr);
	CHECK(far_away != nullptr);
	uint32_t candidates = 0;
	LocalVector<int> used = f.select(CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, candidates);
	CHECK(candidates == 1);
	REQUIRE(used.size() == 1);
	CHECK(used[0] == 0);
}

TEST_CASE("[CanvasLighting2D] The shadow mask follows the chosen lights") {
	Fixture f;
	for (int i = 0; i < 17; i++) {
		Light *light = f.add(i < 2 ? 0.1f : 1.0f);
		light->item_shadow_mask = i == 4 ? 1 : 2; // only the fifth light's shadows reach the item
	}
	uint32_t candidates = 0;
	uint16_t shadow_mask = 0;
	LocalVector<int> used = f.select(CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, candidates, &shadow_mask);
	REQUIRE(used.size() == 15);
	CHECK(!used.has(0));
	CHECK(!used.has(1));
	// Lights 0 and 1 are left out, so light 4 is the third used.
	CHECK(used[2] == 4);
	CHECK(shadow_mask == (1 << 2));
}

TEST_CASE("[CanvasLighting2D] A directional light is excluded from items that do not answer to it") {
	Fixture f;
	Light *sun_a = f.add(1.0f, Vector2(), 1);
	Light *sun_b = f.add(1.0f, Vector2(), 2);
	sun_a->render_index_cache = 0;
	sun_b->render_index_cache = 1;

	CanvasLighting2D::FrameState state;
	state.begin();
	// The setting is off: no item is excluded from anything.
	state.settings.directional_item_mask = false;
	state.set_directional_lights(f.head);
	CHECK(state.directional_exclude_bits(&f.item) == 0);

	state.settings.directional_item_mask = true;
	state.set_directional_lights(f.head);
	f.item.light_mask = 1;
	CHECK(state.directional_exclude_bits(&f.item) == (2u << CanvasLighting2D::DIRECTIONAL_EXCLUDE_SHIFT));
	f.item.light_mask = 2;
	CHECK(state.directional_exclude_bits(&f.item) == (1u << CanvasLighting2D::DIRECTIONAL_EXCLUDE_SHIFT));
	f.item.light_mask = 3;
	CHECK(state.directional_exclude_bits(&f.item) == 0);
	f.item.light_mask = 4;
	CHECK(state.directional_exclude_bits(&f.item) == (3u << CanvasLighting2D::DIRECTIONAL_EXCLUDE_SHIFT));
}

TEST_CASE("[CanvasLighting2D] Dropped lights are counted into the viewport's render info") {
	Fixture f;
	CanvasLighting2D::FrameState state;
	state.begin();
	ERR_PRINT_OFF;
	state.note_dropped(&f.item, 24, 15);
	state.note_dropped(&f.item, 17, 15);
	state.note_render_limit(3);
	ERR_PRINT_ON;
	RenderingServerTypes::RenderInfo info;
	state.end(&info);
	CHECK(info.info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_LIGHTS_DROPPED_IN_FRAME] == 9 + 2 + 3);
	// A new frame starts from zero.
	state.begin();
	RenderingServerTypes::RenderInfo next;
	state.end(&next);
	CHECK(next.info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_LIGHTS_DROPPED_IN_FRAME] == 0);
}

TEST_CASE("[CanvasLighting2D] The light grid chooses the same lights as testing every light, with far fewer tests") {
	Math::seed(904);
	for (int lights : { 3, 9, 40, 200 }) {
		Fixture f;
		for (int i = 0; i < lights; i++) {
			Light *light = f.add(0.5f + Math::randf(), Vector2(Math::randf() * 1280, Math::randf() * 720), 1 + Math::rand() % 3);
			light->item_shadow_mask = Math::rand() % 4;
			if (i % 13 == 7) {
				light->render_index_cache = -1; // over the render's limit
			}
		}
		CanvasLighting2D::LightGrid grid;
		grid.build(f.head);
		uint32_t differences = 0;
		uint32_t found = 0;
		const int items = 500;
		for (int i = 0; i < items; i++) {
			// Mostly small items, some larger than the screen, some outside every light.
			const real_t size = i % 50 == 0 ? 3000 : 4 + Math::randf() * 60;
			f.item.global_rect_cache = Rect2(Math::randf() * 1600 - 160, Math::randf() * 900 - 90, size, size);
			f.item.light_mask = 1 + Math::rand() % 3;
			uint8_t index[2][CanvasLighting2D::MAX_ITEM_LIGHTS] = {};
			uint16_t shadows[2] = {};
			uint32_t candidates[2] = {};
			uint32_t count[2];
			for (int g = 0; g < 2; g++) {
				count[g] = CanvasLighting2D::select_item_lights(&f.item, f.head, CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, CanvasLighting2D::MAX_ITEM_LIGHTS, index[g], shadows[g], candidates[g], g ? &grid : nullptr);
			}
			found += candidates[0];
			if (CanvasLighting2D::item_has_light(&f.item, f.head, &grid) != (candidates[0] > 0)) {
				differences++;
			}
			if (count[0] != count[1] || candidates[0] != candidates[1] || shadows[0] != shadows[1] || memcmp(index[0], index[1], sizeof(index[0])) != 0) {
				differences++;
			}
		}
		CHECK(differences == 0);
		if (lights >= 40) {
			CHECK(found > 0);
			CHECK_MESSAGE(grid.tests < uint32_t(items * lights) / 4, vformat("%d lights: %d tests", lights, grid.tests));
		}
	}
}

} // namespace TestCanvasLighting2D
