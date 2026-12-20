/**************************************************************************/
/*  particle_burst.h                                                      */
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

#include "core/math/rect2.h"
#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"
#include "scene/resources/texture.h"

class Object;
class Node2D;
class Window;

// One burst of particles out of something on the screen, drawn above everything and gone by itself: what CanvasItem.burst()
// and HtmlElement.burst() share.
class ParticleBurst {
	static HashMap<StringName, Ref<Texture2D>> textures;

	static Ref<Texture2D> _get_texture(const StringName &p_look);

public:
	static constexpr int MAX_PARTICLES = 500;

	// The area is in the window's coordinates. Null when the user wants less motion.
	static Node2D *spawn(Window *p_window, const Rect2 &p_area, const Variant &p_look, const Dictionary &p_options, bool p_reduced);
	static Node2D *spawn_from(Object *p_object, Window *p_window, const Variant &p_look, const Dictionary &p_options, bool p_reduced);
	static void finalize();
};
