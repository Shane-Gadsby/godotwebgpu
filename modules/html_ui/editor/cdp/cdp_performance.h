/**************************************************************************/
/*  cdp_performance.h                                                     */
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

#include "core/templates/vector.h"
#include "core/variant/dictionary.h"

namespace HtmlUI {

// What one client's Performance and Tracing domains keep (DESIGN.md, "Performance"): the sums of what the view's updates cost since the client
// enabled the domain, and the events of a trace while it records. Nothing is read from the view for a client that has neither on.
struct CdpPerformanceState {
	bool metrics = false; // Performance.enable
	bool tracing = false; // Tracing.start
	bool finishing = false; // Tracing.end was answered: the events and tracingComplete go with the next poll
	bool seen = false; // last_serial was taken
	uint64_t last_serial = 0;
	uint64_t last_layouts = 0;

	// Sums since Performance.enable, in microseconds and counts (the metrics are the browser's cumulative ones).
	uint64_t sheets_us = 0, style_us = 0, layout_us = 0, display_list_us = 0, paint_us = 0;
	uint64_t updates = 0, style_recalcs = 0, layouts = 0, paints = 0, restyled_elements = 0;

	// The trace while it records.
	uint64_t trace_start_us = 0;
	Vector<Dictionary> events;
	bool data_loss = false;
	uint64_t last_event_end_us = 0;
};

} // namespace HtmlUI
