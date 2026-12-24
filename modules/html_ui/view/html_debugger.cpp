/**************************************************************************/
/*  html_debugger.cpp                                                     */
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

#include "html_debugger.h"

#ifdef DEBUG_ENABLED

#include "html_devtools_pairing.h"
#include "html_document.h"
#include "html_inspector.h"
#include "html_view.h"
#ifndef HTML_UI_TESTER_DISABLED
#include "html_ui_recorder.h"
#endif

// The game's half of Chrome DevTools (editor/cdp/game_devtools.h): in the binary Run Project starts, and in a debug export template built with
// html_ui_device_devtools (SCsub; the default). A release template has neither the debugger nor this.
#if defined(TOOLS_ENABLED) || defined(HTML_UI_DEVICE_DEVTOOLS)
#define HTML_UI_GAME_DEVTOOLS
#include "../editor/cdp/cdp_output.h"
#include "../editor/cdp/game_devtools.h"
#endif

#include "core/debugger/engine_debugger.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"

namespace {

using HtmlUI::Inspector;
using HtmlUI::INVALID_NODE;
using HtmlUI::NodeId;

void send(const String &p_message, const Array &p_args) {
	if (EngineDebugger::get_singleton()) {
		EngineDebugger::get_singleton()->send_message("html_ui:" + p_message, p_args);
	}
}

} // namespace

// Lives in the root window while the editor is looking: picks with the mouse and, while profiling, sends the stats of every view each
// frame.
class HtmlUIDebugHelper : public ::Node {
	GDCLASS(HtmlUIDebugHelper, ::Node);

	bool pick_mode = false;
	bool profiling = false;
	int64_t hover_view = 0;
	int64_t hover_node = -2;
	uint64_t views_signature = 0;
	bool signature_sent = false;

	uint64_t _signature() const {
		uint64_t h = 1469598103934665603ULL;
		for (HtmlView *v : HtmlView::get_live_views()) {
			h = (h ^ (uint64_t)v->get_instance_id()) * 1099511628211ULL;
			h = (h ^ (uint64_t)v->get_epoch()) * 1099511628211ULL; // Another page in it.
		}
		return h;
	}

	void _send_pick(const char *p_message, HtmlView *p_view, NodeId p_node) {
		Array a;
		a.push_back((int64_t)Inspector::view_id(p_view));
		a.push_back(p_node == INVALID_NODE ? (int64_t)-1 : (int64_t)p_node);
		send(p_message, a);
	}

protected:
	void _notification(int p_what) {
		switch (p_what) {
			case NOTIFICATION_READY: {
				set_process(true);
				set_process_input(true);
				set_process_mode(PROCESS_MODE_ALWAYS);
			} break;
			case NOTIFICATION_PROCESS: {
				const uint64_t sig = _signature();
				if (!signature_sent || sig != views_signature) {
					views_signature = sig;
					signature_sent = true;
					Array a;
					a.push_back(Inspector::list_views());
					send("views", a);
				}
				if (profiling) {
					Array a;
					a.push_back(Inspector::collect_stats());
					send("stats", a);
				}
			} break;
		}
	}

public:
	void set_pick_mode(bool p_on) {
		pick_mode = p_on;
		hover_view = 0;
		hover_node = -2;
		if (!p_on) {
			for (HtmlView *v : HtmlView::get_live_views()) {
				v->highlight_node(INVALID_NODE, true);
			}
		}
	}
	void set_profiling(bool p_on) { profiling = p_on; }
	void resend_views() { signature_sent = false; }

	virtual void input(const Ref<InputEvent> &p_event) override {
		if (!pick_mode) {
			return;
		}
		Ref<InputEventMouse> mouse = p_event;
		Ref<InputEventKey> key = p_event;
		if (key.is_valid() && key->is_pressed() && key->get_keycode() == Key::ESCAPE) {
			set_pick_mode(false);
			send("pick_cancelled", Array());
			get_viewport()->set_input_as_handled();
			return;
		}
		if (mouse.is_null()) {
			return;
		}
		HtmlView *view = nullptr;
		NodeId node = INVALID_NODE;
		const bool found = Inspector::pick_global(mouse->get_position(), view, node);
		Ref<InputEventMouseButton> button = p_event;
		if (button.is_valid()) {
			if (button->is_pressed()) {
				if (button->get_button_index() == MouseButton::LEFT && found && node != INVALID_NODE) {
					set_pick_mode(false);
					_send_pick("picked", view, node);
				} else if (button->get_button_index() == MouseButton::RIGHT) {
					set_pick_mode(false);
					send("pick_cancelled", Array());
				}
			}
			get_viewport()->set_input_as_handled(); // The game does not see the clicks while the editor is picking.
			return;
		}
		if (Object::cast_to<InputEventMouseMotion>(*p_event)) {
			const int64_t vid = found ? (int64_t)Inspector::view_id(view) : 0;
			const int64_t nid = found && node != INVALID_NODE ? (int64_t)node : -1;
			if (vid != hover_view || nid != hover_node) {
				hover_view = vid;
				hover_node = nid;
				for (HtmlView *v : HtmlView::get_live_views()) {
					v->highlight_node(v == view ? node : INVALID_NODE, true);
				}
				_send_pick("hover", view, node);
			}
			get_viewport()->set_input_as_handled();
		}
	}
};

namespace {

ObjectID helper_id;

HtmlUIDebugHelper *ensure_helper() {
	HtmlUIDebugHelper *h = Object::cast_to<HtmlUIDebugHelper>(ObjectDB::get_instance(helper_id));
	if (h) {
		return h;
	}
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree || !tree->get_root()) {
		return nullptr;
	}
	h = memnew(HtmlUIDebugHelper);
	h->set_name("HtmlUIDebugHelper");
	helper_id = h->get_instance_id();
	// The message arrives while the main loop polls the debugger: the tree is changed afterwards.
	callable_mp((::Node *)tree->get_root(), &::Node::add_child).call_deferred(h, false, ::Node::INTERNAL_MODE_FRONT);
	return h;
}

#ifndef HTML_UI_TESTER_DISABLED
// The recording the editor started (the Record button of the HTML UI tab): a script of what the player did to a view.
Ref<HtmlUIRecorder> recorder;

void record_start(int64_t p_view_id) {
	HtmlView *view = Inspector::find_view((uint64_t)p_view_id);
	if (!view && !HtmlView::get_live_views().is_empty()) {
		view = HtmlView::get_live_views()[0];
	}
	if (recorder.is_valid()) {
		[[maybe_unused]] const String ignored = recorder->stop();
		recorder.unref();
	}
	Array reply;
	if (view) {
		recorder = HtmlUIRecorder::create(view);
	}
	const bool ok = recorder.is_valid() && recorder->start();
	reply.push_back(ok);
	if (!ok) {
		reply.push_back("no view");
		recorder.unref();
	}
	send("recording", reply);
}

void record_stop() {
	Array reply;
	if (recorder.is_valid()) {
		const String script = recorder->stop();
		reply.push_back(script);
		reply.push_back(recorder->get_steps().size());
		::Node *target = Object::cast_to<::Node>(ObjectDB::get_instance(recorder->get_target_id()));
		// A view the scene made in code is named "@HtmlView@2": name the script after its page then.
		String name = target ? String(target->get_name()) : String("recording");
		if (name.begins_with("@")) {
			HtmlView *view = Object::cast_to<HtmlView>(target);
			const Ref<HtmlDocument> doc = view ? view->get_document() : Ref<HtmlDocument>();
			const String page = doc.is_valid() ? doc->get_path().get_file().get_basename() : String();
			name = page.is_empty() ? String("recording") : page;
		}
		reply.push_back(name);
		Array warnings;
		for (const String &w : recorder->get_warnings()) {
			warnings.push_back(w);
		}
		reply.push_back(warnings);
		recorder.unref();
	} else {
		reply.push_back(String());
		reply.push_back(0);
		reply.push_back(String());
	}
	send("recorded", reply);
}
#endif

Error capture(void *p_user, const String &p_message, const Array &p_args, bool &r_captured) {
	r_captured = true;
#ifdef HTML_UI_GAME_DEVTOOLS
	if (p_message.begins_with("cdp_")) {
		HtmlUI::GameDevTools::capture(p_message, p_args); // Chrome DevTools, carried here by the editor.
		return OK;
	}
#endif
	HtmlUIDebugHelper *helper = ensure_helper();
	if (p_message == "pick_mode") {
		if (helper) {
			helper->set_pick_mode(p_args.size() > 0 && bool(p_args[0]));
		}
		return OK;
	}
	if (p_message == "profile") {
		if (helper) {
			helper->set_profiling(p_args.size() > 0 && bool(p_args[0]));
		}
		return OK;
	}
#ifndef HTML_UI_TESTER_DISABLED
	if (p_message == "record_start") {
		record_start(p_args.size() > 0 ? int64_t(p_args[0]) : 0);
		return OK;
	}
	if (p_message == "record_stop") {
		record_stop();
		return OK;
	}
#endif
	if (p_message == "list_views" && helper) {
		helper->resend_views();
	}
	Vector<Inspector::Reply> replies;
	Inspector::handle_message(p_message, p_args, replies);
	for (const Inspector::Reply &r : replies) {
		send(r.message, r.args);
	}
	return OK;
}

} // namespace

namespace HtmlUI {

void html_debugger_initialize() {
	GDREGISTER_INTERNAL_CLASS(HtmlUIDebugHelper);
#ifdef HTML_UI_GAME_DEVTOOLS
	GDREGISTER_INTERNAL_CLASS(GameDevTools);
#endif
	EngineDebugger::register_message_capture("html_ui", EngineDebugger::Capture(nullptr, &capture));
#ifdef HTML_UI_GAME_DEVTOOLS
	if (EngineDebugger::is_active()) {
		// The token the editor that runs the game put in its environment, or the one an export carries (view/html_devtools_pairing.h).
		DevToolsPairing::get_singleton().load();
#ifdef TOOLS_ENABLED
		cdp_output_install(); // A game run from the editor keeps what it prints, for DevTools' console to show.
#else
		if (DevToolsPairing::get_singleton().is_enabled()) {
			cdp_output_install(); // An export keeps it when DevTools was turned on for it, and only then.
		}
#endif
	}
#endif
}

void html_debugger_deinitialize() {
#ifndef HTML_UI_TESTER_DISABLED
	recorder.unref();
#endif
#ifdef HTML_UI_GAME_DEVTOOLS
	cdp_output_uninstall();
#endif
	EngineDebugger::unregister_message_capture("html_ui");
}

} // namespace HtmlUI

#else

namespace HtmlUI {

void html_debugger_initialize() {}
void html_debugger_deinitialize() {}

} // namespace HtmlUI

#endif // DEBUG_ENABLED
