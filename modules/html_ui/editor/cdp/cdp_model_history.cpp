/**************************************************************************/
/*  cdp_model_history.cpp                                                 */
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

#include "cdp_model_history.h"

#include "../../view/html_view.h"
#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

namespace HtmlUI {

static HtmlView *_view(CdpSession &p_session, CdpResponse &r_response) {
	HtmlView *view = p_session.get_page() ? p_session.get_page()->get_view() : nullptr;
	if (!view) {
		r_response.fail(CDP_ERROR_SERVER, "The page has no view.");
	}
	return view;
}

static void _enable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view = _view(p_session, r_response);
	if (!view) {
		return;
	}
	p_session.set_domain_enabled("ModelHistory", true);
	int64_t cap = 0;
	if (cdp_get_int(p_params, "cap", cap) && cap > 0) {
		view->set_model_history_cap((int)MIN(cap, (int64_t)100000));
	}
	if (!view->is_model_history()) {
		view->set_model_history(true);
	}
	r_response.result["state"] = view->get_model_history_state();
}

static void _disable(CdpSession &p_session, const Dictionary &, CdpResponse &r_response) {
	p_session.set_domain_enabled("ModelHistory", false);
	HtmlView *view = p_session.get_page() ? p_session.get_page()->get_view() : nullptr;
	// Another client may still be looking.
	bool others = false;
	if (CdpServer *server = p_session.get_server()) {
		server->for_each_session([&](CdpSession *s) { others = others || (s != &p_session && s->is_domain_enabled("ModelHistory")); });
	}
	if (view && !others) {
		view->set_model_history(false);
	}
	(void)r_response;
}

static void _get_entries(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view = _view(p_session, r_response);
	if (!view) {
		return;
	}
	int64_t since = 0;
	cdp_get_int(p_params, "since", since);
	r_response.result["entries"] = view->get_model_history(since);
	r_response.result["state"] = view->get_model_history_state();
}

static void _get_state(CdpSession &p_session, const Dictionary &, CdpResponse &r_response) {
	if (HtmlView *view = _view(p_session, r_response)) {
		r_response.result["state"] = view->get_model_history_state();
	}
}

static void _moved(HtmlView *p_view, bool p_moved, CdpResponse &r_response) {
	r_response.result["moved"] = p_moved;
	r_response.result["state"] = p_view->get_model_history_state();
	if (p_moved) {
		p_view->update_now(); // the page shows the state it was put in before the client asks what it looks like
	}
}

static void _step_back(CdpSession &p_session, const Dictionary &, CdpResponse &r_response) {
	if (HtmlView *view = _view(p_session, r_response)) {
		_moved(view, view->model_history_step(-1), r_response);
	}
}

static void _step_forward(CdpSession &p_session, const Dictionary &, CdpResponse &r_response) {
	if (HtmlView *view = _view(p_session, r_response)) {
		_moved(view, view->model_history_step(1), r_response);
	}
}

static void _step_to(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view = _view(p_session, r_response);
	if (!view) {
		return;
	}
	int64_t seq = 0;
	if (!cdp_get_int(p_params, "seq", seq)) {
		r_response.fail_params("seq is missing");
		return;
	}
	const bool ok = view->model_history_step_to(seq);
	if (!ok) {
		r_response.fail(CDP_ERROR_SERVER, vformat("There is no entry %d in the history.", seq));
		return;
	}
	_moved(view, true, r_response);
}

static void _clear(CdpSession &p_session, const Dictionary &, CdpResponse &r_response) {
	if (HtmlView *view = _view(p_session, r_response)) {
		view->clear_model_history();
		r_response.result["state"] = view->get_model_history_state();
	}
}

void cdp_register_model_history(CdpMethodTable &r_methods) {
	r_methods["ModelHistory.enable"] = _enable;
	r_methods["ModelHistory.disable"] = _disable;
	r_methods["ModelHistory.getEntries"] = _get_entries;
	r_methods["ModelHistory.getState"] = _get_state;
	r_methods["ModelHistory.stepBack"] = _step_back;
	r_methods["ModelHistory.stepForward"] = _step_forward;
	r_methods["ModelHistory.stepTo"] = _step_to;
	r_methods["ModelHistory.clear"] = _clear;
}

} // namespace HtmlUI
