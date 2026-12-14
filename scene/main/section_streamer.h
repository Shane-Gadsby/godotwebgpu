/**************************************************************************/
/*  section_streamer.h                                                    */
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

#include "core/math/transform_3d.h"
#include "core/object/worker_thread_pool.h"
#include "core/templates/local_vector.h"
#include "scene/main/node.h"
#include "scene/resources/packed_scene.h"

// Loads scenes ("sections" of a world) in the background and puts them in the tree without a hitch: the file is read
// and its resources created by ResourceLoader's threads, the scene is instantiated on a worker thread, and the nodes
// are added to the tree a few at a time within a per-frame time budget. Unloading removes and frees them the same way.
// webgpu_notes/TASKS.md section 2.74.
class SectionStreamer : public Node {
	GDCLASS(SectionStreamer, Node);

public:
	enum SectionState {
		SECTION_STATE_UNKNOWN,
		SECTION_STATE_LOADING,
		SECTION_STATE_INSTANTIATING,
		SECTION_STATE_ATTACHING,
		SECTION_STATE_READY,
		SECTION_STATE_DETACHING,
	};

private:
	struct Section {
		int id = 0;
		String path;
		ObjectID parent_id;
		Transform3D transform;
		bool has_transform = false;
		SectionState state = SECTION_STATE_LOADING;
		bool unload_requested = false;
		Ref<PackedScene> scene;
		ObjectID root_id;
		Node *root = nullptr; // Only valid while instantiating and before the root is added to the tree.
		LocalVector<Node *> pending_children; // In reverse order: the next one to attach is at the back.
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};

	int next_id = 1;
	HashMap<int, Section *> sections;
	LocalVector<int> order;
	float attach_budget_ms = -1.0f;

	static void _instantiate_task(void *p_section);
	void _step_section(Section *p_section, uint64_t p_deadline_usec, bool &r_budget_spent);
	void _finish_unload(Section *p_section);
	void _discard_section(int p_id);
	void _free_pending(Section *p_section);
	uint64_t _get_budget_usec() const;
	Node *_get_root(const Section *p_section) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	static bool is_supported();

	int load_section(const String &p_path, Node *p_parent = nullptr, const Transform3D &p_transform = Transform3D());
	Error unload_section(int p_id);
	bool has_section(int p_id) const;
	bool is_section_ready(int p_id) const;
	SectionState get_section_state(int p_id) const;
	Node *get_section_node(int p_id) const;
	int get_pending_count() const;
	PackedInt32Array get_section_ids() const;

	void set_attach_budget_ms(float p_milliseconds);
	float get_attach_budget_ms() const;

	SectionStreamer();
	~SectionStreamer();
};

VARIANT_ENUM_CAST(SectionStreamer::SectionState);
