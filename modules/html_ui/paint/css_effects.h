/**************************************************************************/
/*  css_effects.h                                                         */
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

#include "core/string/ustring.h"
#include "core/templates/pair.h"
#include "core/templates/vector.h"

// The shaders behind `-godot-effect` (task 661): glow, dissolve, shine, colorize and crt. A `-godot-effect` declaration is a shorthand that sets
// `-godot-material: url(html-effect:<name>)`, the uniforms in `-godot-shader-params` and the room the effect needs in `-godot-material-margin`
// (style/style_shorthand.cpp), so the element takes the material layer a `-godot-material` takes, and the uniforms animate and transition as
// those do. `html-effect:` is not a file: css_shader.cpp builds the shader from this code, and a sandboxed page may use it (it is the
// engine's code, not the page's).

namespace HtmlUI {

// The canvas_item shader of the effect (`glow`, `dissolve`, `shine`, `colorize`, `crt`), or an empty string for any other name.
String html_ui_effect_shader_code(const String &p_name);

// Every effect's name (`html_ui_effect_<name>`) and code, for the web export's shader bake (editor/html_ui_export_plugin.cpp): they are
// made from code, so the baker's scan of the project's resources never meets them.
void html_ui_effect_shader_codes(Vector<Pair<String, String>> &r_codes);

} // namespace HtmlUI
