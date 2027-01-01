/**************************************************************************/
/*  cdp_model_history.h                                                   */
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

#include "cdp_protocol.h"

// The ModelHistory domain (task 664, DESIGN.md "Chrome DevTools"): the model history of the page's view (view/html_model_history.h), for a
// client that lists what each notify_changed() and property_changed() did and steps the model back and forward. It is not a domain of
// Chrome's own: the Console reaches the same through HtmlView.get_model_history(), and a script or an MCP client through this domain.
//
//   ModelHistory.enable [cap]           starts recording (the state now is the first position); answers {state}
//   ModelHistory.disable                stops, and forgets the entries
//   ModelHistory.getEntries [since]     {entries, state}: the entries with a seq above `since` (each: seq, kind, detail, time_ms, frame, current,
//                                       changes [{name, before, after}], bindings [{kind, element, expression, where, before, after, wrote}])
//   ModelHistory.stepBack / stepForward / stepTo [seq]   puts the model in the state of an earlier or later entry (seq 0: when recording began);
//                                       answers {moved, seq, state}
//   ModelHistory.clear                  forgets the entries
//   ModelHistory.getState               {enabled, count, cap, live, cursor, first, last}

namespace HtmlUI {

void cdp_register_model_history(CdpMethodTable &r_methods);

} // namespace HtmlUI
