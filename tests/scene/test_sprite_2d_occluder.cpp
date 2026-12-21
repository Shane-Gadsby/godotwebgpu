/**************************************************************************/
/*  test_sprite_2d_occluder.cpp                                           */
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

TEST_FORCE_LINK(test_sprite_2d_occluder)

#include "core/io/image.h"
#include "scene/2d/light_occluder_2d.h"
#include "scene/2d/sprite_2d.h"
#include "scene/resources/image_texture.h"

namespace TestSprite2DOccluder {

// A 32 x 32 transparent image with an opaque rectangle.
static Ref<ImageTexture> make_texture(const Rect2i &p_opaque, const Vector2i &p_size = Vector2i(32, 32)) {
	Ref<Image> image = Image::create_empty(p_size.x, p_size.y, false, Image::FORMAT_RGBA8);
	image->fill(Color(0, 0, 0, 0));
	for (int y = p_opaque.position.y; y < p_opaque.position.y + p_opaque.size.y; y++) {
		for (int x = p_opaque.position.x; x < p_opaque.position.x + p_opaque.size.x; x++) {
			image->set_pixel(x, y, Color(1, 1, 1, 1));
		}
	}
	return ImageTexture::create_from_image(image);
}

static Rect2 bounds_of(const TypedArray<LightOccluder2D> &p_occluders, int p_index) {
	LightOccluder2D *occluder = Object::cast_to<LightOccluder2D>(static_cast<Object *>(p_occluders[p_index]));
	Ref<OccluderPolygon2D> polygon = occluder->get_occluder_polygon();
	const Vector<Vector2> points = polygon->get_polygon();
	Rect2 r(points[0], Vector2());
	for (const Vector2 &p : points) {
		r = r.expand(p);
	}
	return r;
}

static void free_all(TypedArray<LightOccluder2D> &p_occluders) {
	for (int i = 0; i < p_occluders.size(); i++) {
		memdelete(Object::cast_to<LightOccluder2D>(p_occluders[i]));
	}
}

TEST_CASE("[SceneTree][Sprite2D] create_light_occluder_from_alpha") {
	Sprite2D *sprite = memnew(Sprite2D);
	// Opaque pixels x 4..11, y 8..23 of a 32 x 32 image.
	sprite->set_texture(make_texture(Rect2i(4, 8, 8, 16)));
	const real_t tolerance = 3; // The outline is grown by epsilon (1) and the tracer works in pixel corners.

	SUBCASE("A rectangle gives one outline around it, in the sprite's local space") {
		TypedArray<LightOccluder2D> occluders = sprite->create_light_occluder_from_alpha(1.0, 0, 0);
		REQUIRE(occluders.size() == 1);
		const Rect2 r = bounds_of(occluders, 0);
		// Centered: pixel (4, 8) is at (-12, -8).
		CHECK(Math::abs(r.position.x - (-12)) <= tolerance);
		CHECK(Math::abs(r.position.y - (-8)) <= tolerance);
		CHECK(Math::abs(r.size.x - (8)) <= tolerance);
		CHECK(Math::abs(r.size.y - (16)) <= tolerance);
		free_all(occluders);
	}

	SUBCASE("Flip, offset and centering move the outline as the sprite draws it") {
		sprite->set_flip_h(true);
		sprite->set_centered(false);
		sprite->set_offset(Vector2(100, 50));
		TypedArray<LightOccluder2D> occluders = sprite->create_light_occluder_from_alpha(1.0, 0, 0);
		REQUIRE(occluders.size() == 1);
		const Rect2 r = bounds_of(occluders, 0);
		// Mirrored in the 32 px frame: x 4..12 becomes 20..28; plus the offset.
		CHECK(Math::abs(r.get_center().x - (124)) <= tolerance);
		CHECK(Math::abs(r.get_center().y - (50 + 16)) <= tolerance);
		free_all(occluders);
	}

	SUBCASE("Grow makes the outline larger, shrink smaller") {
		TypedArray<LightOccluder2D> plain = sprite->create_light_occluder_from_alpha(1.0, 0, 0);
		TypedArray<LightOccluder2D> grown = sprite->create_light_occluder_from_alpha(1.0, 3, 0);
		TypedArray<LightOccluder2D> shrunk = sprite->create_light_occluder_from_alpha(1.0, 0, 2);
		REQUIRE(plain.size() == 1);
		REQUIRE(grown.size() == 1);
		REQUIRE(shrunk.size() == 1);
		CHECK(bounds_of(grown, 0).size.x > bounds_of(plain, 0).size.x + 4);
		CHECK(bounds_of(shrunk, 0).size.x < bounds_of(plain, 0).size.x - 2);
		free_all(plain);
		free_all(grown);
		free_all(shrunk);
	}

	SUBCASE("Only the shown frame is traced") {
		// Two frames side by side, the shape in the second one only.
		sprite->set_texture(make_texture(Rect2i(36, 8, 8, 16), Vector2i(64, 32)));
		sprite->set_hframes(2);
		sprite->set_frame(0);
		TypedArray<LightOccluder2D> none = sprite->create_light_occluder_from_alpha(1.0, 0, 0);
		CHECK(none.size() == 0);
		sprite->set_frame(1);
		TypedArray<LightOccluder2D> occluders = sprite->create_light_occluder_from_alpha(1.0, 0, 0);
		REQUIRE(occluders.size() == 1);
		const Rect2 r = bounds_of(occluders, 0);
		// In frame 1 the shape is at x 4..12 of a 32 px frame, centered on the frame: -12..-4.
		CHECK(Math::abs(r.get_center().x - (-8)) <= tolerance);
		CHECK(r.size.x > 9); // Grown by epsilon on both sides, also for a frame that is not the first.
		free_all(occluders);
	}

	SUBCASE("Two separate shapes give two occluders") {
		Ref<Image> image = Image::create_empty(32, 32, false, Image::FORMAT_RGBA8);
		image->fill(Color(0, 0, 0, 0));
		image->fill_rect(Rect2i(2, 2, 8, 8), Color(1, 1, 1, 1));
		image->fill_rect(Rect2i(20, 20, 8, 8), Color(1, 1, 1, 1));
		sprite->set_texture(ImageTexture::create_from_image(image));
		TypedArray<LightOccluder2D> occluders = sprite->create_light_occluder_from_alpha(1.0, 0, 0);
		CHECK(occluders.size() == 2);
		free_all(occluders);
	}

	SUBCASE("No texture, or a fully transparent one, gives nothing") {
		sprite->set_texture(make_texture(Rect2i()));
		CHECK(sprite->create_light_occluder_from_alpha().size() == 0);
		ERR_PRINT_OFF;
		sprite->set_texture(Ref<Texture2D>());
		CHECK(sprite->create_light_occluder_from_alpha().size() == 0);
		ERR_PRINT_ON;
	}

	memdelete(sprite);
}

} // namespace TestSprite2DOccluder
