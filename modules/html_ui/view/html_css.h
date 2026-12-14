/**************************************************************************/
/*  html_css.h                                                            */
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

#include "core/object/ref_counted.h"

class HtmlElement;

// `HtmlElement.css`: the CSS properties of one element as Object properties, so Godot's own animation can drive them. A Tween takes
// `tween_property(element, "css:opacity", 0.0, 0.3)`, an AnimationPlayer a property track on `HtmlView:css/#menu/opacity`. Reading a
// property gives its computed value as the type that fits it, writing one sets the element's inline style:
//
//   opacity, z-index, flex-grow and the other numbers: float
//   width, left, font-size and the other lengths: float (px; "auto" and percentages stay a String, except that width and height
//     read as the size the element has on screen when they are auto)
//   color, background-color and the other colours: Color
//   translate, scale (and transform-origin, object-position): Vector2, rotate: float (degrees)
//   everything else (transform, display, font-family ...): String
//
// A float written to a property that takes lengths is px, to a rotation degrees; a Color is rgba(); a Vector2 is a pair. Names may
// be spelled background-color, background_color or backgroundColor. A String is any CSS value, so strings still set what the types
// above do not reach.
class HtmlCss : public RefCounted {
	GDCLASS(HtmlCss, RefCounted);

	friend class HtmlElement;
	friend class HtmlView;

	Ref<HtmlElement> element;

protected:
	bool _get(const StringName &p_name, Variant &r_ret) const;
	bool _set(const StringName &p_name, const Variant &p_value);
	static void _bind_methods();

public:
	Variant get_value(const String &p_property) const;
	void set_value(const String &p_property, const Variant &p_value);
	Ref<HtmlElement> get_element() const { return element; }
};

namespace HtmlUI {

// A computed value as the type the property is read as (the list above); `p_size` is what width and height read when they are auto.
Variant html_css_typed_value(const StringName &p_property, const String &p_text, const Vector2 &p_size);

} // namespace HtmlUI
