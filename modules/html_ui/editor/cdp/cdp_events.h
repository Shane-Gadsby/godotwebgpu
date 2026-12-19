/**************************************************************************/
/*  cdp_events.h                                                          */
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

#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "core/variant/variant.h"

namespace HtmlUI {

// What one client's Debugger and DOMDebugger domains and its Properties lists keep (DESIGN.md, "Events, data and the pointer"): the
// scripts it was told of (a handler's file, the page itself), the functions it was given as objects, and the values its Runtime.getProperties
// can list. All of it is bounded, the oldest is forgotten first, and it goes away with the session.
struct CdpEventsState {
	HashMap<String, String> script_ids; // file or url -> scriptId
	HashMap<String, String> script_files; // scriptId -> file (the page's own file is "")
	int next_script = 1;

	struct Function {
		String script_id;
		int line = 0; // zero based
	};
	HashMap<String, Function> functions; // "fn:N"
	HashMap<String, Variant> values; // "val:N"
	Vector<String> order; // the ids of both, oldest first
	int next_object = 1;
};

} // namespace HtmlUI
