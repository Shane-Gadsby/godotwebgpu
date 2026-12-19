/**************************************************************************/
/*  cdp_css.cpp                                                           */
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

#include "cdp_domains.h"

#include "cdp_session.h"

namespace HtmlUI {

// The CSS domain is the next stage's (matched styles, computed styles and their edits). Until then the frontend may switch it on; its
// Styles and Computed panes then get "wasn't found" for every command and stay empty.

static void _css_enable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("CSS", true);
}

static void _css_disable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("CSS", false);
}

void cdp_register_css(CdpMethodTable &r_methods) {
	r_methods["CSS.enable"] = _css_enable;
	r_methods["CSS.disable"] = _css_disable;
}

} // namespace HtmlUI
