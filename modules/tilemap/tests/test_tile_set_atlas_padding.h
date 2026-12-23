/**************************************************************************/
/*  test_tile_set_atlas_padding.h                                         */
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

#pragma once

#include "../tile_set.h"

#include "core/object/message_queue.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/test_macros.h"

namespace TestTileSetAtlasPadding {

// An atlas source with one 16 x 16 tile over p_texture, padding on (the default), its deferred padded copy built.
static Ref<TileSetAtlasSource> make_source(const Ref<Texture2D> &p_texture) {
	Ref<TileSetAtlasSource> source;
	source.instantiate();
	source->set_texture(p_texture);
	source->set_texture_region_size(Vector2i(16, 16));
	source->create_tile(Vector2i(0, 0));
	MessageQueue::get_singleton()->flush();
	return source;
}

TEST_CASE("[TileSet][Padding] a readable atlas texture is drawn from its padded copy") {
	Ref<Image> image = Image::create_empty(16, 16, false, Image::FORMAT_RGBA8);
	image->fill(Color(0, 0, 0, 1));
	Ref<ImageTexture> texture = ImageTexture::create_from_image(image);
	Ref<TileSetAtlasSource> source = make_source(texture);

	Ref<Texture2D> runtime = source->get_runtime_texture();
	REQUIRE(runtime.is_valid());
	CHECK(runtime != texture);
	// One pixel of padding on every side.
	CHECK(runtime->get_size() == Size2(18, 18));
	CHECK(source->get_runtime_tile_texture_region(Vector2i(0, 0)) == Rect2i(1, 1, 16, 16));
}

TEST_CASE("[TileSet][Padding] an atlas texture with no readable image is drawn as it is") {
	// The web's ImageTexture made at run time has no image to read back synchronously: get_image() is null, as it is here.
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	texture->set_size(Size2(16, 16));
	REQUIRE(texture->get_image().is_null());
	Ref<TileSetAtlasSource> source = make_source(texture);

	// Not an empty padded copy (every tile would draw as the placeholder), and the region matches the unpadded texture.
	CHECK(source->get_runtime_texture() == texture);
	CHECK(source->get_runtime_tile_texture_region(Vector2i(0, 0)) == Rect2i(0, 0, 16, 16));
}

} // namespace TestTileSetAtlasPadding
