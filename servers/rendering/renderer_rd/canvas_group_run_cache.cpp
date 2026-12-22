/**************************************************************************/
/*  canvas_group_run_cache.cpp                                            */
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

#include "core/os/os.h"
#include "servers/rendering/renderer_rd/renderer_canvas_render_rd.h"

// The plan of a canvas group run and the hoist before it (RendererCanvasRenderRD::_plan_canvas_group_run(), _hoist_canvas_group_run())
// read the same items in the same way every frame of a page that does not change: tens of microseconds a frame to arrive at the
// list and the run they found a frame ago (task 549). This keeps what they found, and reuses it while everything they read is the same.
//
// What they read is, for each item of the list from the first one of the run to the last one they looked at (and past it only
// whether there is one): the item itself and where it stands in the list, its owner, its rectangle, the transform that decides how far
// a filter reaches, the material (its own and its owner's, and what the shader of it says), what it has (a copy of the back buffer, a
// skeleton, a viewport, a repeat), and the settings of its canvas group. For an item that starts a group, the same of that group's
// owner, which the plan reads before it reaches it. That is the GroupRunKey, and nothing else of an item is read: not its commands, its
// z (the list is in its order), its clip (a run's children are drawn by _render_batch_items() with their own) or its modulate.
// The rest the result depends on is the size of the back buffer, whether groups may be drawn elsewhere in it (no lights) and the
// frame's budget of rectangle tests, which a plan only reuses if it is more than the one it used (and which the plan then spends).
//
// A plan whose list changed is not made again from the first item (task 559). Both functions go through the list in order and what they
// decide for an item depends only on the items before it, the budget they have spent and the numbers they have counted, so each keeps
// that state at every place where nothing later has been read (a checkpoint: the start of an item that opens no group, the start of a
// segment of the hoist), and the plan, the hoist and the plan after it each go on from the last checkpoint before the first item whose
// key differs. The first differing item is found by the key compare; the plan after the hoist looks at the list the hoist made, so its
// checkpoint is the last one before the first place where that list is not the one it looked at (the hoist says where each item of the list
// given stands in it, GroupRunPlan::hoist_perm) or holds a changed item. Resuming is only valid with the budget a checkpoint saw: one
// that would not have had any left there starts from the first item. The keys of the items before the checkpoints are the ones the plan has.
//
// GODOT_NO_CANVAS_GROUP_RUN_CACHE=1 plans every frame again (A/B). GODOT_CANVAS_GROUP_RUN_CACHE_VERIFY=1 makes a plan from the first
// item every frame as well and reports a reused or resumed plan that differs from it in anything it keeps (what it found, the state of
// each pass, the keys), GODOT_CANVAS_GROUP_RUN_CACHE_RESUME_MUTATE=<name,...> breaks the resume on purpose (tests), and GODOT_CANVAS_GROUP_RUN_CACHE_SKIP=<field,...> leaves fields out of the key (item,
// owner, material_owner, material, owner_material, rect, transform, flags, shader, group), for tests that prove each field is needed.

namespace {
const uint32_t GROUP_RUN_KEY_OWNER_FOLLOWS = 64u;

enum GroupRunKeyField {
	KEY_ITEM = 1,
	KEY_OWNER = 2,
	KEY_MATERIAL_OWNER = 4,
	KEY_MATERIAL = 8,
	KEY_OWNER_MATERIAL = 16,
	KEY_RECT = 32,
	KEY_TRANSFORM = 64,
	KEY_FLAGS = 128,
	KEY_SHADER = 256,
	KEY_GROUP = 512,
};

uint32_t _group_run_key_skip_from_environment() {
	static const char *names[] = { "item", "owner", "material_owner", "material", "owner_material", "rect", "transform", "flags", "shader", "group" };
	uint32_t mask = 0;
	const String list = OS::get_singleton()->get_environment("GODOT_CANVAS_GROUP_RUN_CACHE_SKIP");
	for (const String &name : list.split(",", false)) {
		for (int i = 0; i < 10; i++) {
			if (name.strip_edges() == names[i]) {
				mask |= 1u << i;
			}
		}
	}
	return mask;
}

// Tests only: GODOT_CANVAS_GROUP_RUN_CACHE_RESUME_MUTATE=<name,...> makes the resume wrong in one way each, for the checks that prove the
// verification sees it (late: a checkpoint too far on; first, hoist, second: the pass goes on from its last checkpoint, whatever
// changed; budget: it forgets what the part it keeps had spent).
enum GroupRunResumeMutation {
	RESUME_LATE = 1,
	RESUME_BUDGET = 2,
	RESUME_FIRST = 4,
	RESUME_HOIST = 8,
	RESUME_SECOND = 16,
};

uint32_t _group_run_resume_mutate_from_environment() {
	static const char *names[] = { "late", "budget", "first", "hoist", "second" };
	uint32_t mask = 0;
	const String list = OS::get_singleton()->get_environment("GODOT_CANVAS_GROUP_RUN_CACHE_RESUME_MUTATE");
	for (const String &name : list.split(",", false)) {
		for (int i = 0; i < 5; i++) {
			if (name.strip_edges() == names[i]) {
				mask |= 1u << i;
			}
		}
	}
	return mask;
}

// The last checkpoint of a pass that lies at or before p_limit and could be reached with the budget there is (every check of the budget
// before it saw more than nothing left, or the pass would have ended differently), or 0: from the first item.
template <typename T>
uint32_t _group_run_checkpoint_find(const LocalVector<T> &p_checkpoints, uint32_t p_limit, int p_budget, uint32_t p_mutate) {
	uint32_t found = 0;
	for (uint32_t i = p_checkpoints.size(); i-- > 1;) {
		if (p_checkpoints[i].pos <= p_limit && p_budget - p_checkpoints[i].used > 0) {
			found = i;
			break;
		}
	}
	if ((p_mutate & RESUME_LATE) && found + 1 < p_checkpoints.size()) {
		found++;
	}
	return found;
}

template <typename T>
bool _group_run_equal(const LocalVector<T> &p_a, const LocalVector<T> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_a.size(); i++) {
		if (!(p_a[i] == p_b[i])) {
			return false;
		}
	}
	return true;
}
} //namespace

// What a plan reads of one item. Everything is set, so the padding is zero and keys are compared as bytes.
void RendererCanvasRenderRD::_group_run_key_fill(GroupRunKey &r_key, Item *p_item, uint32_t p_skip, GroupRunShaderMemo &r_memo) {
	memset((void *)&r_key, 0, sizeof(GroupRunKey));
	if (!(p_skip & KEY_ITEM)) {
		r_key.item = p_item;
	}
	if (!(p_skip & KEY_OWNER)) {
		r_key.group_owner = p_item->canvas_group_owner;
	}
	if (!(p_skip & KEY_MATERIAL_OWNER)) {
		r_key.material_owner = p_item->material_owner;
	}
	if (!(p_skip & KEY_MATERIAL)) {
		r_key.material = p_item->material;
	}
	if (!(p_skip & KEY_OWNER_MATERIAL) && p_item->material_owner != nullptr) {
		r_key.owner_material = p_item->material_owner->material;
	}
	if (!(p_skip & KEY_RECT)) {
		r_key.rect = p_item->global_rect_cache;
	}
	if (!(p_skip & KEY_TRANSFORM)) {
		r_key.transform[0] = p_item->final_transform.columns[0].x;
		r_key.transform[1] = p_item->final_transform.columns[0].y;
		r_key.transform[2] = p_item->final_transform.columns[1].x;
		r_key.transform[3] = p_item->final_transform.columns[1].y;
	}
	if (!(p_skip & KEY_FLAGS)) {
		r_key.flags = (p_item->copy_back_buffer != nullptr ? 1u : 0u) | (p_item->skeleton.is_valid() ? 2u : 0u) | (p_item->vp_render != nullptr ? 4u : 0u) | (p_item->repeat_source ? 8u : 0u) | (p_item->repeat_source_item != nullptr ? 16u : 0u) | (p_item->canvas_group != nullptr ? 32u : 0u);
	}
	if (!(p_skip & KEY_SHADER)) {
		// What _canvas_group_run_item_ok() asks of the shader of the material the item is drawn with.
		const RID material = p_item->material_owner == nullptr ? p_item->material : p_item->material_owner->material;
		if (material.is_valid()) {
			CanvasMaterialData *md = static_cast<CanvasMaterialData *>(RendererRD::MaterialStorage::get_singleton()->material_get_data(material, RendererRD::MaterialStorage::SHADER_TYPE_2D));
			if (md) {
				uint32_t m = 0;
				while (m < r_memo.count && r_memo.shader[m] != md->shader_data) {
					m++;
				}
				if (m == r_memo.count) {
					const uint32_t bits = 1u | (md->shader_data->is_valid() ? 2u : 0u) | (md->shader_data->uses_screen_texture ? 4u : 0u) | (md->shader_data->uses_sdf ? 8u : 0u) | (md->shader_data->uses_time ? 16u : 0u);
					if (m < 8) {
						r_memo.shader[m] = md->shader_data;
						r_memo.bits[m] = bits;
						r_memo.count++;
					}
					r_key.shader = bits;
				} else {
					r_key.shader = r_memo.bits[m];
				}
			}
		}
	}
	if (!(p_skip & KEY_GROUP) && p_item->canvas_group != nullptr) {
		r_key.group_mode = (uint32_t)p_item->canvas_group->mode;
		r_key.group_sample_reach = p_item->canvas_group->sample_reach;
		r_key.group_clear_margin = p_item->canvas_group->clear_margin;
		r_key.group_blur_mipmaps = p_item->canvas_group->blur_mipmaps ? 1u : 0u;
	}
}

// Whether the list from p_first is what the plan looked at: the same items in the same order, each read the same, and the same item (or
// the end of the list) after them. An item that starts a group whose owner is past the items the plan looked at is followed by the key
// of the owner (the flag says so: it is the plan's, not the item's). Returns UINT32_MAX when it is, and otherwise the position in the
// list of the first item that is not (the item whose key read the difference; the count of the items when it is the one after them).
uint32_t RendererCanvasRenderRD::_group_run_keys_match(const GroupRunPlan &p_plan, Item *p_first, uint32_t p_skip) {
	GroupRunKey key;
	GroupRunShaderMemo memo;
	Item *c = p_first;
	uint32_t k = 0;
	for (uint32_t i = 0; i < p_plan.count; i++, c = c->next) {
		if (c == nullptr) {
			return i;
		}
		_group_run_key_fill(key, c, p_skip, memo);
		const GroupRunKey &stored = p_plan.keys[k++];
		key.flags |= stored.flags & GROUP_RUN_KEY_OWNER_FOLLOWS;
		if (memcmp(&key, &stored, sizeof(GroupRunKey)) != 0) {
			return i;
		}
		if (stored.flags & GROUP_RUN_KEY_OWNER_FOLLOWS) {
			Item *owner = c->canvas_group_owner;
			if (owner == nullptr) {
				return i;
			}
			_group_run_key_fill(key, owner, p_skip, memo);
			if (memcmp(&key, &p_plan.keys[k++], sizeof(GroupRunKey)) != 0) {
				return i;
			}
		}
	}
	return ((p_skip & KEY_ITEM) != 0 || c == p_plan.tail) ? UINT32_MAX : p_plan.count;
}

// The plan, the hoist before it and the plan again when it moved something, as canvas_render_items() does them, for the run that begins
// at p_first, into r_plan. p_changed is the first item of the list that is not what r_plan was made from (0: nothing of it is used):
// each of the three passes goes on from the last of its checkpoints that lies before it, which is where a new one would have been at that
// point, and the keys of the items before that are the ones it has. r_resumed says whether any of them began past the first item.
// r_plan is kept (used) when the budget allows, for the next frame.
void RendererCanvasRenderRD::_group_run_plan_build(GroupRunPlan &r_plan, Item *p_first, bool p_hoists, const Size2i &p_backbuffer_size, uint32_t p_changed, uint32_t p_skip, bool p_keep, bool &r_resumed) {
	static const uint32_t mutate_from_environment = _group_run_resume_mutate_from_environment();
	const uint32_t mutate = p_changed > 0 ? mutate_from_environment : 0; // (a plan made from the first item is the one to compare with)
	const bool old_hoisted = r_plan.hoisted;
	const int budget_start = group_hoist_budget;
	r_plan.first = p_first;
	r_plan.shift_ok = group_run_shift_ok;
	r_plan.hoists = p_hoists;
	r_plan.backbuffer_size = p_backbuffer_size;

	// The plan of the list as it is given.
	GroupPlanPass &pass_a = r_plan.plan_a;
	uint32_t cp = _group_run_checkpoint_find(pass_a.checkpoints, (mutate & RESUME_FIRST) ? UINT32_MAX : p_changed, budget_start, mutate);
	int start = budget_start;
	if ((mutate & RESUME_BUDGET) && cp > 0) {
		start += pass_a.checkpoints[cp].used; // forgets what the part kept had spent
	}
	const uint32_t resume_a = _plan_canvas_group_run(p_first, pass_a, cp, start, p_backbuffer_size);
	r_resumed = resume_a > 0;
	const int groups = pass_a.last_good ? pass_a.groups : 0;
	uint32_t count = pass_a.visited;

	// The hoist.
	bool hoisted = false;
	uint32_t resume_h = UINT32_MAX;
	if (p_hoists) {
		const int hoist_budget = group_hoist_budget;
		cp = _group_run_checkpoint_find(r_plan.hoist.checkpoints, (mutate & RESUME_HOIST) ? UINT32_MAX : p_changed, hoist_budget, mutate);
		resume_h = _hoist_canvas_group_run(p_first, r_plan.hoist, cp, hoist_budget);
		r_resumed = r_resumed || resume_h > 0;
		count = MAX(count, r_plan.hoist.visited);
		group_run_old_perm = r_plan.hoist_perm;
		hoisted = _hoist_canvas_group_run_apply(p_first, r_plan, pass_a.shifted > 0 ? 0 : groups);
	} else {
		r_plan.hoist_before.clear();
		r_plan.hoist_after.clear();
		r_plan.hoist_perm.clear();
		r_plan.hoist_rest = nullptr;
	}

	// The plan of the list the hoist made. The items it looks at are the ones of the list it looked at the frame before, in the same
	// order, up to the first that differs or is one of those that changed (the hoist's perm says which item of the list given stands
	// at each place).
	if (hoisted) {
		const int plan_budget = group_hoist_budget;
		uint32_t resume_b = 0;
		if (old_hoisted) {
			uint32_t at = 0;
			for (;; at++) {
				const uint32_t now = at < r_plan.hoist_perm.size() ? r_plan.hoist_perm[at] : at;
				const uint32_t then = at < group_run_old_perm.size() ? group_run_old_perm[at] : at;
				if (now >= p_changed || now != then) {
					break;
				}
			}
			resume_b = _group_run_checkpoint_find(r_plan.plan_b.checkpoints, (mutate & RESUME_SECOND) ? UINT32_MAX : at, plan_budget, mutate);
		}
		const uint32_t began_b = _plan_canvas_group_run(p_first, r_plan.plan_b, resume_b, plan_budget, p_backbuffer_size);
		r_resumed = r_resumed || began_b > 0;
		count = MAX(count, r_plan.plan_b.visited); // looked at in the new order: past the items moved, the same as before
		_plan_canvas_group_run_output(r_plan.plan_b, r_plan);
	} else {
		_plan_canvas_group_run_output(pass_a, r_plan);
	}
	r_plan.hoisted = hoisted;
	const int budget_used = budget_start - group_hoist_budget;
	r_plan.budget_used = budget_used;
	if (!p_keep || group_hoist_budget <= 0 || count > GROUP_RUN_PLAN_MAX_ITEMS) {
		r_plan.used = false;
		return; // a frame that spent its budget decided on the budget: not to be reused
	}

	// Keep it. The items as they stood in the list given: the ones the hoist moved in the order before, then the list after them.
	const uint32_t moved = r_plan.hoist_before.size();
	count = MAX(count, moved);
	r_plan.tail = nullptr;
	group_run_seen.clear();
	Item *c = p_first;
	for (uint32_t i = 0;; i++) {
		Item *item = i < moved ? r_plan.hoist_before[i] : c;
		if (i == count || item == nullptr) {
			r_plan.tail = item;
			break;
		}
		group_run_seen.push_back(item);
		c = i + 1 == moved ? r_plan.hoist_rest : item->next;
	}
	r_plan.count = group_run_seen.size();
	// The keys of the items before every pass's checkpoint are the ones it had: those items are the same, and a group of them is whole,
	// so its owner is among the items kept.
	uint32_t from = MIN(resume_a, resume_h);
	from = MIN(from, MIN(r_plan.count, r_plan.keys.size()));
	if (p_changed == 0 || r_plan.used == false) {
		from = 0;
	}
	r_plan.keys.resize(from);
	GroupRunShaderMemo memo;
	for (uint32_t i = from; i < group_run_seen.size(); i++) {
		Item *item = group_run_seen[i];
		GroupRunKey key;
		_group_run_key_fill(key, item, p_skip, memo);
		// A group's owner is read when its first item is, and usually looked at again when the plan gets to it: its key is kept
		// with the first item's only when it is not among the items kept.
		Item *owner = item->canvas_group_owner;
		bool owner_follows = owner != nullptr;
		for (uint32_t j = i + 1; owner_follows && j < group_run_seen.size(); j++) {
			owner_follows = group_run_seen[j] != owner;
		}
		key.flags |= owner_follows ? GROUP_RUN_KEY_OWNER_FOLLOWS : 0u;
		r_plan.keys.push_back(key);
		if (owner_follows) {
			_group_run_key_fill(key, owner, p_skip, memo);
			r_plan.keys.push_back(key);
		}
	}
	r_plan.used = true;
	r_plan.clock = ++group_run_plan_clock;
}

// The first thing that differs between two plans, or null: what a plan made from the first item and one that went on from a checkpoint
// must not.
const char *RendererCanvasRenderRD::_group_run_plan_diff(const GroupRunPlan &p_a, const GroupRunPlan &p_b) {
#define GROUP_RUN_DIFF(m_field, m_name) \
	if (!(p_a.m_field == p_b.m_field)) { \
		return m_name; \
	}
#define GROUP_RUN_DIFF_LIST(m_field, m_name) \
	if (!_group_run_equal(p_a.m_field, p_b.m_field)) { \
		return m_name; \
	}
#define GROUP_RUN_DIFF_PASS(m_pass, m_name) \
	GROUP_RUN_DIFF_LIST(m_pass.children, m_name " children") \
	GROUP_RUN_DIFF_LIST(m_pass.screen, m_name " screen") \
	GROUP_RUN_DIFF_LIST(m_pass.children_shift, m_name " children shift") \
	GROUP_RUN_DIFF_LIST(m_pass.screen_shift, m_name " screen shift") \
	GROUP_RUN_DIFF_LIST(m_pass.rects, m_name " rects") \
	GROUP_RUN_DIFF_LIST(m_pass.owns, m_name " owns") \
	GROUP_RUN_DIFF_LIST(m_pass.checkpoints, m_name " checkpoints") \
	GROUP_RUN_DIFF(m_pass.groups, m_name " groups") \
	GROUP_RUN_DIFF(m_pass.shifted, m_name " shifted") \
	GROUP_RUN_DIFF(m_pass.last_good, m_name " last") \
	GROUP_RUN_DIFF(m_pass.clear, m_name " clear") \
	GROUP_RUN_DIFF(m_pass.open, m_name " open") \
	GROUP_RUN_DIFF(m_pass.children_mark, m_name " children mark") \
	GROUP_RUN_DIFF(m_pass.screen_mark, m_name " screen mark") \
	GROUP_RUN_DIFF(m_pass.visited, m_name " visited") \
	GROUP_RUN_DIFF(m_pass.used, m_name " budget")
	// The passes first: what they hold is what the output of the next frame comes from.
	GROUP_RUN_DIFF_PASS(plan_a, "plan")
	if (p_a.hoists) {
		GROUP_RUN_DIFF_LIST(hoist.segments, "hoist segments")
		GROUP_RUN_DIFF_LIST(hoist.skipped, "hoist skipped")
		GROUP_RUN_DIFF_LIST(hoist.owns, "hoist owns")
		GROUP_RUN_DIFF_LIST(hoist.reaches, "hoist reaches")
		GROUP_RUN_DIFF_LIST(hoist.checkpoints, "hoist checkpoints")
		GROUP_RUN_DIFF(hoist.taken_count, "hoist taken")
		GROUP_RUN_DIFF(hoist.last_taken, "hoist last taken")
		GROUP_RUN_DIFF(hoist.first_skipped, "hoist first skipped")
		GROUP_RUN_DIFF(hoist.rejected, "hoist rejected")
		GROUP_RUN_DIFF(hoist.visited, "hoist visited")
		GROUP_RUN_DIFF(hoist.used, "hoist budget")
	}
	GROUP_RUN_DIFF(hoisted, "hoisted")
	GROUP_RUN_DIFF_LIST(hoist_before, "hoist before")
	GROUP_RUN_DIFF_LIST(hoist_after, "hoist after")
	GROUP_RUN_DIFF_LIST(hoist_perm, "hoist perm")
	GROUP_RUN_DIFF(hoist_rest, "hoist rest")
	if (p_a.hoisted) {
		GROUP_RUN_DIFF_PASS(plan_b, "second plan")
	}
	GROUP_RUN_DIFF(groups, "groups")
	GROUP_RUN_DIFF(last, "last item")
	GROUP_RUN_DIFF(clear, "clear rectangle")
	GROUP_RUN_DIFF(shifted, "shifted")
	GROUP_RUN_DIFF(budget_used, "budget used")
	GROUP_RUN_DIFF_LIST(children, "children")
	GROUP_RUN_DIFF_LIST(screen, "screen")
	GROUP_RUN_DIFF_LIST(children_shift, "children shift")
	GROUP_RUN_DIFF_LIST(screen_shift, "screen shift")
	GROUP_RUN_DIFF(used, "kept")
	if (p_a.used) {
		GROUP_RUN_DIFF(count, "count")
		GROUP_RUN_DIFF(tail, "tail")
		if (p_a.keys.size() != p_b.keys.size() || (p_a.keys.size() > 0 && memcmp(p_a.keys.ptr(), p_b.keys.ptr(), p_a.keys.size() * sizeof(GroupRunKey)) != 0)) {
			return "keys";
		}
	}
#undef GROUP_RUN_DIFF_PASS
#undef GROUP_RUN_DIFF_LIST
#undef GROUP_RUN_DIFF
	return nullptr;
}

// _plan_canvas_group_run(), then _hoist_canvas_group_run() and the plan again when it moved something, as canvas_render_items() does
// them, or what they found a frame ago when the list is the same and the budget allows, or as far on as that goes when it differs from
// some item on. Fills group_run_children and the others.
int RendererCanvasRenderRD::_plan_canvas_group_run_cached(Item *p_first, bool p_hoists, Item *&r_last, Rect2i &r_clear, const Size2i &p_backbuffer_size, int &r_shifted) {
	static const bool enabled = OS::get_singleton()->get_environment("GODOT_NO_CANVAS_GROUP_RUN_CACHE").is_empty();
	static const bool verify = !OS::get_singleton()->get_environment("GODOT_CANVAS_GROUP_RUN_CACHE_VERIFY").is_empty();
	static const uint32_t skip = _group_run_key_skip_from_environment();

	GroupRunPlan *plan = nullptr;
	if (enabled) {
		for (GroupRunPlan &p : group_run_plans) {
			if (p.used && p.first == p_first && p.shift_ok == group_run_shift_ok && p.hoists == p_hoists && p.backbuffer_size == p_backbuffer_size) {
				plan = &p;
				break;
			}
		}
	}
	uint32_t changed = 0; // the first item that is not what the plan was made from
	bool same = false;
	if (plan != nullptr) {
		changed = _group_run_keys_match(*plan, p_first, skip);
		same = changed == UINT32_MAX;
		if (same && group_hoist_budget <= plan->budget_used) {
			same = false; // the plan spent more than the frame has left: it is made again with the budget there is
			changed = plan->count;
		}
	} else if (enabled) {
		// A place for it: one that is free, or the one used least recently.
		for (GroupRunPlan &p : group_run_plans) {
			if (!p.used) {
				plan = &p;
				break;
			}
			if (plan == nullptr || p.clock < plan->clock) {
				plan = &p;
			}
		}
	} else {
		plan = &group_run_spare;
	}
	if (changed == 0 && !same) {
		plan->used = false;
		plan->hoisted = false;
		plan->keys.clear();
	}

	const int budget_before = group_hoist_budget;
	bool resumed = false;
	if (verify) {
		// A plan made from the first item, to compare the one reused or resumed with.
		group_run_verify.used = false;
		group_run_verify.hoisted = false;
		group_run_verify.keys.clear();
		_group_run_plan_build(group_run_verify, p_first, p_hoists, p_backbuffer_size, 0, skip, enabled, resumed);
		if (group_run_verify.hoisted) {
			// ...and the list as it was given.
			const LocalVector<Item *> &before = group_run_verify.hoist_before;
			for (uint32_t i = 0; i + 1 < before.size(); i++) {
				before[i]->next = before[i + 1];
			}
			before[before.size() - 1]->next = group_run_verify.hoist_rest;
		}
		group_hoist_budget = budget_before;
	}
	if (same) {
		group_hoist_budget -= plan->budget_used;
		if (!plan->hoist_after.is_empty()) {
			// The list is as it was when the hoist moved its items: put them where it put them.
			Item *rest = plan->hoist_before[plan->hoist_before.size() - 1]->next;
			for (uint32_t i = 0; i + 1 < plan->hoist_after.size(); i++) {
				plan->hoist_after[i]->next = plan->hoist_after[i + 1];
			}
			plan->hoist_after[plan->hoist_after.size() - 1]->next = rest;
		}
		plan->clock = ++group_run_plan_clock;
		group_run_plans_reused++;
	} else {
		resumed = false;
		_group_run_plan_build(*plan, p_first, p_hoists, p_backbuffer_size, changed, skip, enabled, resumed);
		group_run_plans_made++;
		group_run_plans_resumed += resumed ? 1 : 0;
	}
	if (verify && enabled) {
		const char *diff = _group_run_plan_diff(*plan, group_run_verify);
		if (diff != nullptr) {
			ERR_PRINT(vformat("Canvas group run cache: a %s plan differs from a new one (%s).", same ? "reused" : "resumed", diff));
		}
	}
	group_run_children = plan->children;
	group_run_screen = plan->screen;
	group_run_children_shift = plan->children_shift;
	group_run_screen_shift = plan->screen_shift;
	r_last = plan->last;
	r_clear = plan->clear;
	r_shifted = plan->shifted;
	return plan->groups;
}
