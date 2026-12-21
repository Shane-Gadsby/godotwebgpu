/**************************************************************************/
/*  filter_effects.h                                                      */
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

#include "display_list.h"

namespace HtmlUI {

// filter / backdrop-filter -> FilterSpec (Filter Effects 1). Colour functions become stages (4x4 matrix and offset each), blur
// and drop-shadow the blur and shadows of the shader; see FilterSpec for what the shader evaluates.
//
// The list is evaluated in order as far as one shader pass allows: colour functions before the first blur or shadow run on each
// sample, the ones after it on the result, blurs add up (standard deviations in quadrature), a blur before a drop-shadow widens
// its shadow and a blur after one blurs both. A third convolution (more than two drop shadows) is left out, and a second
// drop-shadow is cast by the element alone, not by the first one's shadow too.
//
// url() functions are skipped here (the builder turns a lone one into a material layer). Returns false when the list changes nothing
// (blur(0), brightness(1), ...). r_margin is how far the result reaches past the input: left, top, right and bottom, px.
bool html_ui_compile_filters(const Vector<FilterFunction> &p_list, FilterSpec &r_spec, float r_margin[4]);

// The shader (Godot shading language) the filter groups use, and the one backdrop filters use (it writes the filtered picture over
// the render target instead of blending it, masked by the rounded box).
String html_ui_filter_shader_code(bool p_backdrop);

// The 4x4 colour matrix and offset of one colour function (not blur, drop-shadow or url): rows of the matrix then the offset, 20 floats.
bool html_ui_filter_color_matrix(const FilterFunction &p_function, float r_stage[20]);

uint64_t html_ui_hash_filter_spec(const FilterSpec &p_spec);
// What two filter groups must share for one material to serve both: the uniforms _apply_filter() sets (the hash less the rect's position).
uint64_t html_ui_filter_material_key(const FilterSpec &p_spec);
uint64_t html_ui_hash_viewport_spec(const ViewportSpec &p_spec);

// The shader that composites a viewport layer's picture onto the render target behind it (the blend modes of Compositing 1).
String html_ui_blend_shader_code();
// The blend functions of that shader alone (blend(mode, backdrop, source) of a mix-blend-mode, mode as BlendMode), for a shader that blends as part of its own work.
String html_ui_blend_functions_code();
String html_ui_picture_shader_code();

} // namespace HtmlUI
