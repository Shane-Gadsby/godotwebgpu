/**************************************************************************/
/*  html_deprecation.h                                                    */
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

#include "core/typedefs.h"

// Old names kept as deprecated aliases until 2.0 (the manual's `tutorials/ui/html_ui/migrating.rst`): each warns once per run when it is used.
// Binding: the new name binds the C++ function, the old one a `_deprecated_*` wrapper that warns and forwards.

namespace HtmlUI {

// "<p_old> is deprecated: use <p_new> instead.", once per p_old.
void warn_deprecated(const char *p_old, const char *p_new);
// Tests: forget which names have warned.
void reset_deprecation_warnings();

// Renamed project settings: which old names are set while their new one is not (call before the new names are defined), and the
// values moved over, with a warning each. The gamepad repeat times were seconds under their old names.
uint32_t find_renamed_settings();
void apply_renamed_settings(uint32_t p_found);

} // namespace HtmlUI

#define HTML_UI_DEPRECATED_GETTER(m_type, m_old, m_call, m_class, m_new) \
	m_type _deprecated_##m_old() const { \
		HtmlUI::warn_deprecated(m_class "." #m_old "()", m_new); \
		return m_call; \
	}
