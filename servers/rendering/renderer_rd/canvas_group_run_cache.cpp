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

#include "servers/rendering/renderer_rd/renderer_canvas_render_rd.h"

#include "core/os/os.h"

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
// GODOT_NO_CANVAS_GROUP_RUN_CACHE=1 plans every frame again (A/B). GODOT_CANVAS_GROUP_RUN_CACHE_VERIFY=1 plans every frame as well and
// reports a reused plan that differs from it, and GODOT_CANVAS_GROUP_RUN_CACHE_SKIP=<field,...> leaves fields out of the key (item,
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
// of the owner (the flag says so: it is the plan's, not the item's).
bool RendererCanvasRenderRD::_group_run_keys_match(const GroupRunPlan &p_plan, Item *p_first, uint32_t p_skip) {
	GroupRunKey key;
	GroupRunShaderMemo memo;
	Item *c = p_first;
	uint32_t k = 0;
	for (uint32_t i = 0; i < p_plan.count; i++, c = c->next) {
		if (c == nullptr) {
			return false;
		}
		_group_run_key_fill(key, c, p_skip, memo);
		const GroupRunKey &stored = p_plan.keys[k++];
		key.flags |= stored.flags & GROUP_RUN_KEY_OWNER_FOLLOWS;
		if (memcmp(&key, &stored, sizeof(GroupRunKey)) != 0) {
			return false;
		}
		if (stored.flags & GROUP_RUN_KEY_OWNER_FOLLOWS) {
			Item *owner = c->canvas_group_owner;
			if (owner == nullptr) {
				return false;
			}
			_group_run_key_fill(key, owner, p_skip, memo);
			if (memcmp(&key, &p_plan.keys[k++], sizeof(GroupRunKey)) != 0) {
				return false;
			}
		}
	}
	return (p_skip & KEY_ITEM) != 0 || c == p_plan.tail;
}

// _plan_canvas_group_run(), then _hoist_canvas_group_run() and the plan again when it moved something, as canvas_render_items() does
// them, or what they found a frame ago when the list is the same and the budget allows. Fills group_run_children and the others.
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
	if (plan != nullptr && group_hoist_budget > plan->budget_used && _group_run_keys_match(*plan, p_first, skip) && !verify) {
		group_hoist_budget -= plan->budget_used;
		if (!plan->hoist_after.is_empty()) {
			// The list is as it was when the hoist moved its items: put them where it put them.
			Item *rest = plan->hoist_before[plan->hoist_before.size() - 1]->next;
			for (uint32_t i = 0; i + 1 < plan->hoist_after.size(); i++) {
				plan->hoist_after[i]->next = plan->hoist_after[i + 1];
			}
			plan->hoist_after[plan->hoist_after.size() - 1]->next = rest;
		}
		group_run_children = plan->children;
		group_run_screen = plan->screen;
		group_run_children_shift = plan->children_shift;
		group_run_screen_shift = plan->screen_shift;
		r_last = plan->last;
		r_clear = plan->clear;
		r_shifted = plan->shifted;
		plan->clock = ++group_run_plan_clock;
		group_run_plans_reused++;
		return plan->groups;
	}
	const bool reusable = plan != nullptr && group_hoist_budget > plan->budget_used && _group_run_keys_match(*plan, p_first, skip);

	// Plan it.
	const int budget_before = group_hoist_budget;
	int groups = _plan_canvas_group_run(p_first, group_run_children, group_run_screen, r_last, r_clear, p_backbuffer_size, r_shifted);
	uint32_t count = group_plan_visited;
	bool hoisted = false;
	group_hoist_before.clear();
	group_hoist_after.clear();
	group_hoist_rest = nullptr;
	if (p_hoists) {
		hoisted = _hoist_canvas_group_run(p_first, r_shifted > 0 ? 0 : groups);
		count = MAX(count, group_hoist_visited);
		if (hoisted) {
			groups = _plan_canvas_group_run(p_first, group_run_children, group_run_screen, r_last, r_clear, p_backbuffer_size, r_shifted);
			count = MAX(count, group_plan_visited); // looked at in the new order: past the items moved, the same as before
		} else {
			group_hoist_before.clear();
			group_hoist_after.clear();
		}
	}
	group_run_plans_made++;
	const int budget_used = budget_before - group_hoist_budget;

	if (verify && reusable) {
		// Plan and cache must have found the same.
		bool same = plan->groups == groups && plan->last == r_last && plan->clear == r_clear && plan->shifted == r_shifted && plan->budget_used == budget_used;
		same = same && _group_run_equal(plan->children, group_run_children) && _group_run_equal(plan->screen, group_run_screen);
		same = same && _group_run_equal(plan->children_shift, group_run_children_shift) && _group_run_equal(plan->screen_shift, group_run_screen_shift);
		same = same && _group_run_equal(plan->hoist_after, group_hoist_after) && _group_run_equal(plan->hoist_before, group_hoist_before);
		if (!same) {
			ERR_PRINT("Canvas group run cache: a reused plan differs from a new one (the key leaves something out).");
		}
	}
	if (!enabled || group_hoist_budget <= 0 || count > GROUP_RUN_PLAN_MAX_ITEMS) {
		if (plan != nullptr) {
			plan->used = false;
		}
		return groups; // a frame that spent its budget decided on the budget: not to be reused
	}

	// Keep it. The items as they stood in the list given: the ones the hoist moved in the order before, then the list after them.
	if (plan == nullptr) {
		for (GroupRunPlan &p : group_run_plans) {
			if (!p.used) {
				plan = &p;
				break;
			}
			if (plan == nullptr || p.clock < plan->clock) {
				plan = &p;
			}
		}
	}
	plan->used = true;
	plan->clock = ++group_run_plan_clock;
	plan->first = p_first;
	plan->shift_ok = group_run_shift_ok;
	plan->hoists = p_hoists;
	plan->backbuffer_size = p_backbuffer_size;
	plan->budget_used = budget_used;
	plan->keys.clear();
	const uint32_t moved = group_hoist_before.size();
	count = MAX(count, moved);
	plan->count = 0;
	plan->tail = nullptr;
	// The items as they stood in the list given: the ones the hoist moved in the order they had, then the list from where they ended.
	group_run_seen.clear();
	Item *c = p_first;
	for (uint32_t i = 0;; i++) {
		Item *item = i < moved ? group_hoist_before[i] : c;
		if (i == count || item == nullptr) {
			plan->tail = item;
			break;
		}
		group_run_seen.push_back(item);
		c = i + 1 == moved ? group_hoist_rest : item->next;
	}
	plan->count = group_run_seen.size();
	GroupRunShaderMemo memo;
	for (uint32_t i = 0; i < group_run_seen.size(); i++) {
		Item *item = group_run_seen[i];
		GroupRunKey key;
		_group_run_key_fill(key, item, skip, memo);
		// A group's owner is read when its first item is, and usually looked at again when the plan gets to it: its key is kept
		// with the first item's only when it is not among the items kept.
		Item *owner = item->canvas_group_owner;
		bool owner_follows = owner != nullptr;
		for (uint32_t j = i + 1; owner_follows && j < group_run_seen.size(); j++) {
			owner_follows = group_run_seen[j] != owner;
		}
		key.flags |= owner_follows ? GROUP_RUN_KEY_OWNER_FOLLOWS : 0u;
		plan->keys.push_back(key);
		if (owner_follows) {
			_group_run_key_fill(key, owner, skip, memo);
			plan->keys.push_back(key);
		}
	}
	plan->hoist_before = group_hoist_before;
	plan->hoist_after = group_hoist_after;
	plan->children = group_run_children;
	plan->screen = group_run_screen;
	plan->children_shift = group_run_children_shift;
	plan->screen_shift = group_run_screen_shift;
	plan->last = r_last;
	plan->clear = r_clear;
	plan->shifted = r_shifted;
	plan->groups = groups;
	return groups;
}
