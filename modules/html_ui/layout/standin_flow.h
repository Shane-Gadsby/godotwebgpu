/**************************************************************************/
/*  standin_flow.h                                                        */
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

#include "layout_tree.h"

#include "core/templates/hash_set.h"

// STAND-IN until the flow package lands: test hooks for the leaf behaviour of standin_flow.cpp.
// DELETE this file and standin_flow.cpp at merge (the flexgrid tests then need flow's own leaf content model).

namespace HtmlUI {
namespace StandIn {

// Per leaf box: the content-box size of the box's own content comes from Box::intrinsic_size. These refine it.
extern HashMap<BoxId, float> min_content; // min-content content-box width when it differs from intrinsic_size.x
extern HashMap<BoxId, float> baseline; // first baseline, from the content box top
extern HashSet<BoxId> text_leaf; // wraps like text: height(w) = intrinsic_size.y * ceil(intrinsic_size.x / content width)
void reset();
// The view package's stand-in tree builder (view/standin_pipeline.cpp), run by LayoutEngine::layout() when installed.
extern void (*layout_hook)(const Dom &, const StyleResult &, const Vector2 &, LayoutTree &);
// Points a LayoutEngine at a hand-built LayoutTree (the engine's own layout() would need a Dom and styles).
void attach(LayoutEngine &p_engine, LayoutTree &p_tree);

} // namespace StandIn
} // namespace HtmlUI
