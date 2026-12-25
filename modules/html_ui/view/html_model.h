/**************************************************************************/
/*  html_model.h                                                          */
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
#include "core/string/string_name.h"

#include "modules/html_ui/view/html_deprecation.h"

// A model that tells the page when one of its properties changes (task 654). A script that extends it marks its variables
// `@observable` (or the whole script, `@observable` before `extends`): the compiler then gives each of them a setter that calls
// notify_property(), so `gold += 10` updates the bindings that read `gold` and nothing else, with no notify_changed().
class HtmlModel : public RefCounted {
	GDCLASS(HtmlModel, RefCounted);

protected:
	static void _bind_methods();

public:
	// Tells every page that reads this model that p_name changed: the bindings that read it are evaluated again.
	void notify_property(const StringName &p_name);

public:
	// Deprecated names (html_deprecation.h).
	void _deprecated_notify_property(const StringName &p_name) {
		HtmlUI::warn_deprecated("HtmlModel.notify_property()", "notify_changed()");
		notify_property(p_name);
	}
};
