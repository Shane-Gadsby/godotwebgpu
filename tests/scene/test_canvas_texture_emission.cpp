/**************************************************************************/
/*  test_canvas_texture_emission.cpp                                      */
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

TEST_FORCE_LINK(test_canvas_texture_emission)

#include "scene/main/canvas_item.h"
#include "scene/resources/image_texture.h"

namespace TestCanvasTextureEmission {

// CanvasTexture.emission_texture and emission_energy (board task 542). [SceneTree] gives the test the mock render server.
TEST_CASE("[SceneTree][CanvasTexture] Emission defaults and accessors") {
	Ref<CanvasTexture> canvas_texture = memnew(CanvasTexture);
	// Defaults leave an existing CanvasTexture as it was: no map, an energy of 1.
	CHECK(canvas_texture->get_emission_texture().is_null());
	CHECK(canvas_texture->get_emission_energy() == doctest::Approx(1.0));

	Ref<Image> image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	Ref<ImageTexture> emission = ImageTexture::create_from_image(image);
	canvas_texture->set_emission_texture(emission);
	CHECK(canvas_texture->get_emission_texture() == emission);
	canvas_texture->set_emission_energy(2.5);
	CHECK(canvas_texture->get_emission_energy() == doctest::Approx(2.5));
	// An energy below zero would subtract light: it is held at 0.
	canvas_texture->set_emission_energy(-3.0);
	CHECK(canvas_texture->get_emission_energy() == doctest::Approx(0.0));

	// The property names a shader or a script uses.
	canvas_texture->set("emission_energy", 4.0);
	CHECK(double(canvas_texture->get("emission_energy")) == doctest::Approx(4.0));
	canvas_texture->set("emission_texture", Ref<Texture2D>());
	CHECK(canvas_texture->get_emission_texture().is_null());
}

TEST_CASE("[SceneTree][CanvasTexture] The emission map is a separate channel") {
	Ref<CanvasTexture> canvas_texture = memnew(CanvasTexture);
	Ref<Image> image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	Ref<ImageTexture> a = ImageTexture::create_from_image(image);
	Ref<ImageTexture> b = ImageTexture::create_from_image(image);
	canvas_texture->set_diffuse_texture(a);
	canvas_texture->set_emission_texture(b);
	CHECK(canvas_texture->get_diffuse_texture() == a);
	CHECK(canvas_texture->get_emission_texture() == b);
	CHECK(canvas_texture->get_normal_texture().is_null());
	CHECK(canvas_texture->get_specular_texture().is_null());
}

} // namespace TestCanvasTextureEmission
