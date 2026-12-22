/**************************************************************************/
/*  html_view_devtools.h                                                  */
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
#include "../style/style_engine.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/variant.h"

// What a developer tool asks of a view (DESIGN.md, "Events, data and the pointer"): which handlers an element has and where they are,
// the data bindings on it and what each reads now, and why a click at an element did or did not reach it. They are C++ only, built on
// request from state the view keeps anyway: a view that nobody asks pays nothing.

namespace HtmlUI {

struct ListenerInfo {
	enum Kind {
		KIND_CALLABLE, // add_event_listener() / HtmlElement.add_event_listener
		KIND_ATTRIBUTE, // on:click="method(args)"
		KIND_ACTION, // on:action.ui_accept="method"
	};
	Kind kind = KIND_CALLABLE;
	String type; // the event's name: click, input, action
	bool capture = false;
	String attribute; // on:click
	String text; // the attribute's value, as written
	String method; // the method it names (`buy(item)` -> buy)
	String receiver; // `gm` in `gm.load_scene("x")`
	String target_class; // the class of the object the handler is on, empty when it was not found
	String file; // the script that has the method (res:// path), empty when not known
	int line = 0; // 1-based line of the method in that script, 0 when not known
	int page_line = 0; // 1-based line of the attribute in the page, 0 when not known
	bool found = false; // the target object exists now
	bool freed = false; // a callable whose object is gone
	bool enabled = true; // the view runs handlers (HtmlView.script_handlers_enabled)
};

struct BindingInfo {
	String attribute; // bind:text, bind:class.active, bind:for
	String expression; // what the attribute says (for bind:for, the list after `in`)
	Variant value; // what it reads now (invalid when it could not be read)
	String error; // why not
	bool unavailable = false; // no model yet, or the path is not there (not an error of the page)
};

struct PointerReport {
	enum Verdict {
		VERDICT_LANDS, // the click lands on the element itself
		VERDICT_BUBBLES, // it lands on something inside the element and reaches the element by bubbling
		VERDICT_BLOCKED, // it lands elsewhere or is dropped
	};
	Verdict verdict = VERDICT_BLOCKED;
	bool rendered = false;
	Rect2 rect; // the border box in the view, where the click was tried
	Vector2 point;
	NodeId hit = INVALID_NODE; // the element the point reaches now
	NodeId covered_by = INVALID_NODE; // set when something else is on top of the element at the point
	NodeId clipped_by = INVALID_NODE; // the ancestor whose overflow hides the point
	bool pointer_events_none = false;
	bool visibility_hidden = false;
	bool inert = false;
	bool disabled = false;
	Vector<String> reasons; // each line says one thing, in words
	Vector<NodeId> handlers; // the elements on the way up from the hit that have a handler for `click`
};

// One animation of the document as the engine keeps it (CSS animations, CSS transitions, and the ones scripts made), read without
// making a handle for it: a handle keeps the animation alive after it ends, a developer tool must not change what it looks at.
struct AnimationSnapshot {
	uint32_t uid = 0;
	NodeId node = INVALID_NODE;
	AnimationHandle::Kind kind = AnimationHandle::SCRIPT;
	AnimationInfo info;
	Vector<AnimationKeyframeSpec> keyframes; // only when asked for: each is some work
	Vector<StringName> properties; // likewise: the longhands the animation changes
};

// What the last update that did work cost and did (for the Performance domain, which reads it once for each update): the microseconds of
// each stage, and which stages ran. Cheap to read: no dictionary, no scan.
struct UpdateSample {
	uint64_t serial = 0; // moves when an update did work
	uint64_t sheets = 0, style = 0, layout = 0, display_list = 0, paint = 0;
	uint64_t restyled = 0; // elements the style stage computed again
	bool laid_out = false;
	bool full_layout = false;
	bool painted = false;
	bool animating = false; // animations or transitions were running: their styles are computed on every update
	bool full_paint = false; // the whole view was recorded again
	uint32_t boxes = 0;
	uint32_t display_ops = 0;
	uint32_t layouts_total = 0; // every layout since the view was made (full, incremental)
};

// Parses the value of an on:* attribute (`method`, `receiver.method(1, "a", item.id)`); the same function the view runs the handler with.
void html_ui_parse_on_value(const String &p_text, String &r_method, String &r_receiver, Vector<Variant> &r_args, Vector<String> &r_expressions);

// The script that has the method on the object (its own, or one it extends) and the 1-based line the method starts at.
void html_ui_script_method_location(Object *p_object, const StringName &p_method, String &r_file, int &r_line);

} // namespace HtmlUI
