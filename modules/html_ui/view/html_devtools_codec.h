/**************************************************************************/
/*  html_devtools_codec.h                                                 */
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
#include "core/variant/array.h"

// What a message of the device link looks like on the wire (view/html_devtools_link.h, editor/cdp/html_ui_cdp_link.h): the "cdp_" messages
// the debugger's connection carries (game_devtools.h lists them), as one WebSocket text message each,
//
//   {"m": "cdp_in", "a": [4, "{\"id\":1,\"method\":\"DOM.getDocument\"}"]}
//
// JSON, because the other end is written by someone else and what arrives from it is data, never code: nothing here makes an object. A JSON
// number is a float to Godot, and the messages carry connection numbers and flags that are integers, so a whole number comes back as an integer.
// Only the messages of the pairing and of DevTools are let through ("cdp_*", and "views" from the game): the link is no general channel.

namespace HtmlUI {

class DevToolsCodec {
public:
	static constexpr int MAX_DEPTH = 8;
	static constexpr int MAX_ARGUMENTS = 64;

	static String encode(const String &p_message, const Array &p_args);
	// False when p_text is not a message of the link; r_message and r_args are then empty.
	static bool decode(const String &p_text, String &r_message, Array &r_args);
	// Whether a message of this name may travel the link, from the game and from the editor.
	static bool is_allowed(const String &p_message);
};

} // namespace HtmlUI
