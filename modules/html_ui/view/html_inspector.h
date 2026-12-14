/**************************************************************************/
/*  html_inspector.h                                                      */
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

#include "../dom/html_dom.h"

#include "core/math/vector2.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

class HtmlView;

// The live inspector's half that runs in the game: what the editor's "HTML UI" debugger tab asks for and what it gets back, as plain
// functions over the views in the scene tree, so a unit test drives them without a debugger session. view/html_debugger.cpp is the
// glue that receives the editor's messages (the "html_ui" capture of the remote debugger) and sends the replies.
//
// Messages the editor sends (after the "html_ui:" prefix) and what comes back (also "html_ui:" prefixed):
//   list_views []                                  -> views [Array of {id, name, path, size, elements, visible, focused}]
//   get_tree [view]                                -> tree [view, Array of entries] (entry: see serialize_tree())
//   get_element [view, node]                       -> element [view, Dictionary] (see serialize_element())
//   select [view, node]                            highlights the node as the selected element (-1 clears)
//   hover [view, node]                             the lighter hover highlight
//   edit [view, node, Dictionary]                  -> edit_result [view, node, ok, error], then element [...]; see apply_edit()
//   pick_mode [bool]                               the game picks an element on click: -> hover [view, node] while moving, picked [view, node]
//   pick_at [Vector2 window position]              -> picked [view, node] for the topmost view under the point
//   debug_draw [view (-1 for all), mode]           HtmlView.DebugDraw
//   profile [bool]                                 -> stats [Array of Dictionary (HtmlView.get_update_stats() plus "view")] every frame
//   get_warnings [view]                            -> warnings [view, Array (HtmlView.get_css_warnings())]

namespace HtmlUI {

class Inspector {
public:
	struct Reply {
		String message; // Without the "html_ui:" prefix.
		Array args;
	};

	static uint64_t view_id(const HtmlView *p_view);
	static HtmlView *find_view(uint64_t p_id);

	static Array list_views();
	// One entry per element in tree order: [node, generation, depth, tag, id, classes (space separated), text (the first text child,
	// shortened), element child count, has_box (false for display: none)].
	static Array serialize_tree(HtmlView *p_view, int p_limit = 20000);
	// {view, node, generation, tag, id, classes, attributes, text, source {file, line, column}, box {border_box, margin_box,
	// padding_box, content_box, margin[4], border[4], padding[4]} (view space; top, right, bottom, left), computed {property: value},
	// matched [{selector, property, value, important, overridden, kind, file, line, column, sheet_index, rule_index, declaration_index}],
	// inherited [{node, tag, id, classes, entries: [matched-style entries of the ancestor that reach this element]}] (nearest first),
	// sheets (HtmlView.get_sheet_list())}
	static Dictionary serialize_element(HtmlView *p_view, NodeId p_node);
	// An edit applied live to the running page:
	//   {kind: "style", property, value}                            the element's inline style ("" takes it away)
	//   {kind: "rule", sheet_index, rule_index, declaration_index, value}   the value of a declaration of a matched rule
	//   {kind: "sheet_text", sheet_index, text}                     the whole text of a sheet (the editor patches the file and sends its text)
	//   {kind: "class", name, on}                                   adds or removes a class
	//   {kind: "attribute", name, value | remove: true}
	//   {kind: "text", value}                                       the element's text content
	// Returns {ok, error}.
	static Dictionary apply_edit(HtmlView *p_view, NodeId p_node, const Dictionary &p_edit);
	// The element at a point of the view (its own coordinates), or INVALID_NODE.
	static NodeId pick(HtmlView *p_view, const Point2 &p_point);
	// The topmost visible view under a point of the window and the element in it; false when none.
	static bool pick_global(const Point2 &p_window_point, HtmlView *&r_view, NodeId &r_node);

	static void handle_message(const String &p_message, const Array &p_args, Vector<Reply> &r_replies);
	// One dictionary per view: get_update_stats() with the view's id.
	static Array collect_stats();

private:
	static HtmlView *_view_arg(const Array &p_args, int p_index);
	static NodeId _node_arg(HtmlView *p_view, const Array &p_args, int p_index);
};

} // namespace HtmlUI
