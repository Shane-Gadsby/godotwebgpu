/**************************************************************************/
/*  html_api_check.h                                                      */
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
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"

// Checks for the script API (task 650): a call that was given something the engine does not know says so, once, with what was
// probably meant, in the same shape as the other warnings of the module. They only read their arguments and print.

namespace HtmlUI {

// " Did you mean 'x'?" for the candidate nearest p_name, or an empty string when none is near.
String api_did_you_mean(const String &p_name, const Vector<String> &p_candidates);

// The same for a CSS property name given to set_style(): also finds a camelCase or snake_case spelling (backgroundColor, font_size).
String api_css_property_hint(const String &p_name);

// A warning for each key of p_options that is not in p_known (a misspelt option is otherwise ignored): `push(): there is no option
// "hide_bellow". The options are: ... Did you mean 'hide_below'?`. A key that is not a String is reported too.
void api_check_option_keys(const char *p_method, const Dictionary &p_options, const Vector<String> &p_known);

// True when p_type is not an event the engine fires or knows, and a name that is one is a typo away (`click`, `Click`, `mouseenterr`):
// r_nearest is that name. A name that is near nothing (`inventory-full`, `clicked`) is a custom event, and fine.
bool api_event_type_is_typo(const String &p_type, String &r_nearest);

} // namespace HtmlUI
