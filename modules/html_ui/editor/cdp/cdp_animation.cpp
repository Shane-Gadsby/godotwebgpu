/**************************************************************************/
/*  cdp_animation.cpp                                                     */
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

#include "cdp_animation.h"

#include "../../view/html_view.h"
#include "../keyframes_source.h"
#include "cdp_domains.h"
#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "core/os/os.h"

// The Animation domain on the UI main screen's preview: the animations of the page (CSS animations and transitions) for Chrome's
// Animations panel, the panel's play, pause, seek and speed controls, and its timing edits, which are patches of the style sheet.

namespace HtmlUI {

static const char *ID_PREFIX = "anim:";
static constexpr uint64_t POLL_MSEC = 50; // how often a client that enabled the domain is told what the page's animations did
static constexpr double MAX_RATE = 100.0;

static String _id_of(uint32_t p_uid) {
	return ID_PREFIX + itos(p_uid);
}

static bool _uid_of(const Variant &p_id, uint32_t &r_uid) {
	if (p_id.get_type() != Variant::STRING) {
		return false;
	}
	const String id = p_id;
	if (!id.begins_with(ID_PREFIX)) {
		return false;
	}
	const String number = id.substr(String(ID_PREFIX).length());
	if (!number.is_valid_int()) {
		return false;
	}
	r_uid = (uint32_t)number.to_int();
	return true;
}

static const char *_type_of(AnimationHandle::Kind p_kind) {
	switch (p_kind) {
		case AnimationHandle::CSS_ANIMATION:
			return "CSSAnimation";
		case AnimationHandle::CSS_TRANSITION:
			return "CSSTransition";
		default:
			return "WebAnimation";
	}
}

// Times are in milliseconds with the engine's float noise taken off.
static double _ms_round(double p_value) {
	return Math::round(p_value * 1000.0) / 1000.0;
}

// What makes an animation a different one to the panel: its timing and its keyframes (not its play state or the time it is at).
static uint32_t _signature(const AnimationSnapshot &p_snapshot) {
	const AnimationTimingSpec &t = p_snapshot.info.timing;
	uint32_t h = hash_murmur3_one_double(_ms_round(t.delay));
	h = hash_murmur3_one_double(_ms_round(t.end_delay), h);
	h = hash_murmur3_one_double(_ms_round(t.duration), h);
	h = hash_murmur3_one_double(Math::is_inf(t.iterations) ? -1.0 : t.iterations, h);
	h = hash_murmur3_one_double(t.iteration_start, h);
	h = hash_murmur3_one_32(t.direction.hash(), h);
	h = hash_murmur3_one_32(t.fill.hash(), h);
	h = hash_murmur3_one_32(t.easing.hash(), h);
	for (const AnimationKeyframeSpec &k : p_snapshot.keyframes) {
		h = hash_murmur3_one_double(_ms_round(k.computed_offset), h);
		h = hash_murmur3_one_32(k.easing.hash(), h);
	}
	return hash_fmix32(h);
}

// The Animation object of the protocol.
static Dictionary _animation_object(CdpSession &p_session, const AnimationSnapshot &p_snapshot) {
	const AnimationInfo &info = p_snapshot.info;
	const AnimationTimingSpec &t = info.timing;
	Dictionary source;
	source["delay"] = _ms_round(t.delay);
	source["endDelay"] = _ms_round(t.end_delay);
	source["iterationStart"] = t.iteration_start;
	if (!Math::is_inf(t.iterations)) {
		source["iterations"] = t.iterations; // left out when infinite, as the browser does
	}
	source["duration"] = _ms_round(t.duration >= 0.0 ? t.duration : info.active_duration);
	source["direction"] = t.direction;
	source["fill"] = t.fill == "auto" ? String("none") : t.fill;
	source["easing"] = t.easing;
	source["backendNodeId"] = (int64_t)p_session.get_page()->node_to_id(p_snapshot.node);
	Dictionary rule;
	Array frames;
	for (const AnimationKeyframeSpec &k : p_snapshot.keyframes) {
		Dictionary frame;
		frame["offset"] = KeyframesSource::format_percent((float)CLAMP(k.computed_offset >= 0.0 ? k.computed_offset : MAX(k.offset, 0.0), 0.0, 1.0));
		frame["easing"] = k.easing.is_empty() ? String("linear") : k.easing;
		frames.push_back(frame);
	}
	rule["keyframes"] = frames;
	if (p_snapshot.kind == AnimationHandle::CSS_ANIMATION) {
		rule["name"] = String(info.name);
	}
	source["keyframesRule"] = rule;
	Dictionary a;
	a["id"] = _id_of(p_snapshot.uid);
	a["name"] = !String(info.name).is_empty() ? String(info.name) : info.id;
	a["pausedState"] = info.play_state == "paused";
	a["playState"] = info.play_state;
	a["playbackRate"] = info.playback_rate;
	a["startTime"] = _ms_round(info.has_start_time ? info.start_time : 0.0);
	a["currentTime"] = _ms_round(info.has_current_time ? info.current_time : 0.0);
	a["type"] = _type_of(p_snapshot.kind);
	a["source"] = source;
	if (p_snapshot.kind != AnimationHandle::SCRIPT) {
		a["cssId"] = vformat("%d:%s", p_session.get_page()->node_to_id(p_snapshot.node), String(info.name));
	}
	return a;
}

static const AnimationSnapshot *_find(const Vector<AnimationSnapshot> &p_list, uint32_t p_uid) {
	for (const AnimationSnapshot &s : p_list) {
		if (s.uid == p_uid) {
			return &s;
		}
	}
	return nullptr;
}

// Sends what a client has not been told: animations that began, ones whose timing or keyframes changed, and ones that are gone.
void cdp_animation_deliver_session(CdpSession &p_session, uint64_t p_now) {
	HtmlView *view = p_session.get_page()->get_view();
	CdpAnimationState &state = p_session.get_animation_state();
	if (!view || !p_session.is_domain_enabled("Animation") || (state.last_poll_msec != 0 && p_now - state.last_poll_msec < POLL_MSEC)) {
		return;
	}
	state.last_poll_msec = p_now;
	const Vector<AnimationSnapshot> all = view->get_animation_snapshots(true);
	HashSet<uint32_t> current;
	for (const AnimationSnapshot &s : all) {
		current.insert(s.uid);
		const uint32_t signature = _signature(s);
		HashMap<uint32_t, CdpAnimationState::Known>::Iterator it = state.known.find(s.uid);
		if (!it) {
			Dictionary created;
			created["id"] = _id_of(s.uid);
			p_session.send_event("Animation.animationCreated", created);
			it = state.known.insert(s.uid, CdpAnimationState::Known());
			it->value.signature = signature;
		}
		if (!it->value.started) {
			if (s.info.play_state != "idle") {
				Dictionary started;
				started["animation"] = _animation_object(p_session, s);
				p_session.send_event("Animation.animationStarted", started);
				it->value.started = true;
				it->value.signature = signature;
			}
		} else if (it->value.signature != signature) {
			// Edited in the style sheet: the page read it again and the animation is the same one with other timing.
			Dictionary updated;
			updated["animation"] = _animation_object(p_session, s);
			p_session.send_event("Animation.animationUpdated", updated);
			it->value.signature = signature;
		}
	}
	Vector<uint32_t> gone;
	for (const KeyValue<uint32_t, CdpAnimationState::Known> &kv : state.known) {
		if (!current.has(kv.key)) {
			gone.push_back(kv.key);
		}
	}
	for (uint32_t uid : gone) {
		Dictionary canceled;
		canceled["id"] = _id_of(uid);
		p_session.send_event("Animation.animationCanceled", canceled);
		state.known.erase(uid);
	}
}

void cdp_animation_deliver(CdpServer &p_server, CdpPage &p_page) {
	bool any = false;
	p_server.for_each_session([&any](CdpSession *p_session) { any = any || p_session->is_domain_enabled("Animation"); });
	if (!any) {
		return; // the cost of a page nobody looks at the animations of: this one loop over the sessions
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	p_server.for_each_session([now](CdpSession *p_session) { cdp_animation_deliver_session(*p_session, now); });
}

void cdp_animation_reset(CdpPage &p_page) {
	HtmlView *view = p_page.get_view();
	if (view) {
		view->set_animation_time_scale(1.0);
	}
}

// ---- Commands ----

static void _enable(CdpSession &p_session, const Dictionary &, CdpResponse &) {
	p_session.set_domain_enabled("Animation", true);
	// The animations there are now are announced by the next poll, after the answer.
	CdpAnimationState &state = p_session.get_animation_state();
	state.known.clear();
	state.last_poll_msec = 0;
}

static void _disable(CdpSession &p_session, const Dictionary &, CdpResponse &) {
	p_session.set_domain_enabled("Animation", false);
	p_session.get_animation_state().known.clear();
	cdp_animation_reset(*p_session.get_page());
}

static void _get_playback_rate(CdpSession &p_session, const Dictionary &, CdpResponse &r_response) {
	HtmlView *view = p_session.get_page()->get_view();
	r_response.result["playbackRate"] = view ? view->get_animation_time_scale() : 1.0;
}

static void _set_playback_rate(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *v = p_params.getptr("playbackRate");
	if (!v || (v->get_type() != Variant::FLOAT && v->get_type() != Variant::INT)) {
		r_response.fail_params("playbackRate must be a number");
		return;
	}
	const double rate = *v;
	if (!(rate >= 0.0) || rate > MAX_RATE) {
		r_response.fail_params(vformat("playbackRate must be from 0 to %d", (int)MAX_RATE));
		return;
	}
	HtmlView *view = p_session.get_page()->get_view();
	if (view) {
		view->set_animation_time_scale(rate);
	}
}

// The animations a command names, as the snapshots they are now; fails the command for one the page no longer has.
static bool _named_animations(CdpSession &p_session, const Variant &p_ids, Vector<AnimationSnapshot> &r_found, CdpResponse &r_response) {
	if (p_ids.get_type() != Variant::ARRAY) {
		r_response.fail_params("animations must be an array");
		return false;
	}
	HtmlView *view = p_session.get_page()->get_view();
	if (!view) {
		r_response.fail(CDP_ERROR_SERVER, "The page has no document.");
		return false;
	}
	const Vector<AnimationSnapshot> all = view->get_animation_snapshots(false);
	for (const Variant &id : Array(p_ids)) {
		uint32_t uid = 0;
		const AnimationSnapshot *s = _uid_of(id, uid) ? _find(all, uid) : nullptr;
		if (!s) {
			r_response.fail(CDP_ERROR_SERVER, "Could not find an animation with the given id: it has ended.");
			return false;
		}
		r_found.push_back(*s);
	}
	return true;
}

static void _set_paused(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Vector<AnimationSnapshot> found;
	if (!_named_animations(p_session, p_params.getptr("animations") ? *p_params.getptr("animations") : Variant(), found, r_response)) {
		return;
	}
	const bool paused = cdp_get_bool(p_params, "paused", false);
	HtmlView *view = p_session.get_page()->get_view();
	for (const AnimationSnapshot &s : found) {
		const String error = view->control_animation(s.node, s.uid, paused ? ANIM_PAUSE : ANIM_PLAY);
		if (!error.is_empty()) {
			r_response.fail(CDP_ERROR_SERVER, error);
			return;
		}
	}
}

static void _seek_animations(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Vector<AnimationSnapshot> found;
	if (!_named_animations(p_session, p_params.getptr("animations") ? *p_params.getptr("animations") : Variant(), found, r_response)) {
		return;
	}
	const Variant *v = p_params.getptr("currentTime");
	if (!v || (v->get_type() != Variant::FLOAT && v->get_type() != Variant::INT) || !Math::is_finite((double)*v)) {
		r_response.fail_params("currentTime must be a number");
		return;
	}
	HtmlView *view = p_session.get_page()->get_view();
	for (const AnimationSnapshot &s : found) {
		const String error = view->control_animation(s.node, s.uid, ANIM_SET_CURRENT_TIME, (double)*v);
		if (!error.is_empty()) {
			r_response.fail(CDP_ERROR_SERVER, error);
			return;
		}
	}
}

static void _get_current_time(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Array ids;
	ids.push_back(p_params.getptr("id") ? *p_params.getptr("id") : Variant());
	Vector<AnimationSnapshot> found;
	if (!_named_animations(p_session, ids, found, r_response)) {
		return;
	}
	r_response.result["currentTime"] = found[0].info.has_current_time ? found[0].info.current_time : 0.0;
}

static void _release_animations(CdpSession &, const Dictionary &, CdpResponse &) {
	// The page keeps no handle of an animation for a client: nothing to let go of.
}

static void _resolve_animation(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	r_response.fail(CDP_ERROR_SERVER, "There is no JavaScript in a page of this screen, so an animation has no object to show in the console.");
}

// Whole milliseconds: the panel's bar moves by pixels, and a source with 2748.139ms in it is not one a person wrote.
static String _ms(double p_value) {
	return itos((int64_t)Math::round(p_value)) + "ms";
}

// A change of the duration or the delay is a change of the page's source: the declaration the cascade takes the property from, as the
// Styles pane would write it, so the animation follows once the preview has read the page again.
static void _set_timing(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Vector<AnimationSnapshot> found;
	Array ids;
	ids.push_back(p_params.getptr("animationId") ? *p_params.getptr("animationId") : Variant());
	if (!_named_animations(p_session, ids, found, r_response)) {
		return;
	}
	const AnimationSnapshot &target = found[0];
	const Variant *duration = p_params.getptr("duration");
	const Variant *delay = p_params.getptr("delay");
	for (const Variant *v : { duration, delay }) {
		if (!v || (v->get_type() != Variant::FLOAT && v->get_type() != Variant::INT) || !Math::is_finite((double)*v) || (double)*v < -3600000.0 || (double)*v > 3600000.0) {
			r_response.fail_params("duration and delay must be numbers of milliseconds");
			return;
		}
	}
	if (target.kind == AnimationHandle::SCRIPT) {
		r_response.fail(CDP_ERROR_SERVER, "An animation made by a script has no style rule to write its timing to.");
		return;
	}
	if ((double)*duration < 0.0) {
		r_response.fail_params("duration cannot be negative");
		return;
	}
	HtmlView *view = p_session.get_page()->get_view();
	if (target.kind == AnimationHandle::CSS_ANIMATION) {
		int on_node = 0;
		for (const AnimationSnapshot &s : view->get_animation_snapshots(false)) {
			if (s.node == target.node && s.kind == AnimationHandle::CSS_ANIMATION) {
				on_node++;
			}
		}
		if (on_node > 1) {
			r_response.fail(CDP_ERROR_SERVER, vformat("The element has %d animations, and animation-duration and animation-delay are lists with one value for each: edit them in the Styles pane.", on_node));
			return;
		}
	}
	const String prefix = target.kind == AnimationHandle::CSS_ANIMATION ? "animation" : "transition";
	// Only what changed is written: the panel sends both values when one end of the bar moves, and a value that is already the page's
	// would add a declaration that says nothing new.
	const double old_duration = target.info.timing.duration >= 0.0 ? target.info.timing.duration : target.info.active_duration;
	Vector<Pair<String, String>> properties;
	if (Math::round((double)*duration) != Math::round(old_duration)) {
		properties.push_back(Pair<String, String>(prefix + "-duration", _ms(*duration)));
	}
	if (Math::round((double)*delay) != Math::round(target.info.timing.delay)) {
		properties.push_back(Pair<String, String>(prefix + "-delay", _ms(*delay)));
	}
	if (properties.is_empty()) {
		return;
	}
	// The origin is nobody: the Animations panel does not refresh the Styles pane itself, so the client is told of the change like another.
	const String error = p_session.get_page()->edit_node_properties(target.node, properties, "Edit animation timing in DevTools", 0);
	if (!error.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, error);
	}
}

void cdp_register_animation(CdpMethodTable &r_methods) {
	r_methods["Animation.enable"] = _enable;
	r_methods["Animation.disable"] = _disable;
	r_methods["Animation.getPlaybackRate"] = _get_playback_rate;
	r_methods["Animation.setPlaybackRate"] = _set_playback_rate;
	r_methods["Animation.setPaused"] = _set_paused;
	r_methods["Animation.seekAnimations"] = _seek_animations;
	r_methods["Animation.getCurrentTime"] = _get_current_time;
	r_methods["Animation.releaseAnimations"] = _release_animations;
	r_methods["Animation.resolveAnimation"] = _resolve_animation;
	r_methods["Animation.setTiming"] = _set_timing;
}

} // namespace HtmlUI
