/**************************************************************************/
/*  section_streamer.cpp                                                  */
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

#include "section_streamer.h"

#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "servers/rendering/rendering_server.h"

bool SectionStreamer::is_supported() {
#ifdef THREADS_ENABLED
	return WorkerThreadPool::get_singleton() != nullptr;
#else
	return false;
#endif
}

void SectionStreamer::_instantiate_task(void *p_section) {
	Section *section = static_cast<Section *>(p_section);
	Node *root = section->scene.is_valid() ? section->scene->instantiate() : nullptr;
	if (root) {
		// Take the children off the root while it is still outside the tree, which costs next to nothing, so that
		// attaching them can be spread over frames. Back to front: Node::remove_child() keeps its caches then.
		while (root->get_child_count(false) > 0) {
			Node *child = root->get_child(root->get_child_count(false) - 1, false);
			root->remove_child(child);
			section->pending_children.push_back(child);
		}
	}
	section->root = root;
}

uint64_t SectionStreamer::_get_budget_usec() const {
	if (attach_budget_ms >= 0.0f) {
		return uint64_t(double(attach_budget_ms) * 1000.0);
	}
	return uint64_t(double(RenderingServer::get_singleton()->streaming_get_attach_budget_ms()) * 1000.0);
}

Node *SectionStreamer::_get_root(const Section *p_section) const {
	if (p_section->root_id.is_null()) {
		return nullptr;
	}
	return Object::cast_to<Node>(ObjectDB::get_instance(p_section->root_id));
}

void SectionStreamer::_free_pending(Section *p_section) {
	for (Node *child : p_section->pending_children) {
		memdelete(child);
	}
	p_section->pending_children.clear();
}

void SectionStreamer::_discard_section(int p_id) {
	Section **section_ptr = sections.getptr(p_id);
	if (!section_ptr) {
		return;
	}
	Section *section = *section_ptr;
	_free_pending(section);
	if (section->root) {
		memdelete(section->root);
		section->root = nullptr;
	}
	sections.erase(p_id);
	order.erase(p_id);
	memdelete(section);
}

void SectionStreamer::_finish_unload(Section *p_section) {
	const int id = p_section->id;
	Node *root = _get_root(p_section);
	if (root) {
		Node *parent = root->get_parent();
		if (parent) {
			parent->remove_child(root);
		}
		memdelete(root);
	}
	p_section->root_id = ObjectID();
	_discard_section(id);
	emit_signal(SNAME("section_unloaded"), id);
}

void SectionStreamer::_step_section(Section *p_section, uint64_t p_deadline_usec, bool &r_budget_spent) {
	const int id = p_section->id;

	switch (p_section->state) {
		case SECTION_STATE_LOADING: {
			const ResourceLoader::ThreadLoadStatus status = ResourceLoader::load_threaded_get_status(p_section->path);
			if (status == ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
				return;
			}
			if (status != ResourceLoader::THREAD_LOAD_LOADED) {
				const String path = p_section->path;
				_discard_section(id);
				emit_signal(SNAME("section_failed"), id, path);
				return;
			}
			Ref<PackedScene> scene = ResourceLoader::load_threaded_get(p_section->path);
			if (p_section->unload_requested) {
				_discard_section(id);
				emit_signal(SNAME("section_unloaded"), id);
				return;
			}
			if (scene.is_null()) {
				const String path = p_section->path;
				_discard_section(id);
				emit_signal(SNAME("section_failed"), id, path);
				return;
			}
			p_section->scene = scene;
			p_section->task = WorkerThreadPool::get_singleton()->add_native_task(&SectionStreamer::_instantiate_task, p_section, false, "SectionStreamer: instantiate " + p_section->path);
			p_section->state = SECTION_STATE_INSTANTIATING;
		} break;

		case SECTION_STATE_INSTANTIATING: {
			if (!WorkerThreadPool::get_singleton()->is_task_completed(p_section->task)) {
				return;
			}
			WorkerThreadPool::get_singleton()->wait_for_task_completion(p_section->task);
			p_section->task = WorkerThreadPool::INVALID_TASK_ID;
			p_section->scene.unref();

			if (!p_section->root) {
				const String path = p_section->path;
				_discard_section(id);
				emit_signal(SNAME("section_failed"), id, path);
				return;
			}
			if (p_section->unload_requested) {
				_discard_section(id);
				emit_signal(SNAME("section_unloaded"), id);
				return;
			}

			Node *parent = Object::cast_to<Node>(ObjectDB::get_instance(p_section->parent_id));
			if (!parent) {
				parent = this;
			}
			Node *root = p_section->root;
			if (p_section->has_transform && root->is_class("Node3D")) {
				root->set("transform", p_section->transform);
			}
			p_section->root_id = root->get_instance_id();
			p_section->root = nullptr;
			// The root goes in empty; its children follow within the budget.
			parent->add_child(root);
			p_section->state = SECTION_STATE_ATTACHING;
			if (OS::get_singleton()->get_ticks_usec() >= p_deadline_usec) {
				r_budget_spent = true;
			}
		} break;

		case SECTION_STATE_ATTACHING: {
			Node *root = _get_root(p_section);
			if (!root) {
				// The game freed the section's root under us.
				_free_pending(p_section);
				_finish_unload(p_section);
				return;
			}
			if (p_section->unload_requested) {
				_free_pending(p_section);
				p_section->state = SECTION_STATE_DETACHING;
				return;
			}
			while (!p_section->pending_children.is_empty()) {
				if (r_budget_spent) {
					return;
				}
				Node *child = p_section->pending_children[p_section->pending_children.size() - 1];
				p_section->pending_children.resize(p_section->pending_children.size() - 1);
				// The scene's owner for the child is the root it is going back under; unset it for the add (Node
				// warns about an owner that is not an ancestor yet) and put it back.
				Node *owner = child->get_owner();
				if (owner) {
					child->set_owner(nullptr);
				}
				root->add_child(child);
				if (owner) {
					child->set_owner(owner);
				}
				if (OS::get_singleton()->get_ticks_usec() >= p_deadline_usec) {
					r_budget_spent = true;
				}
			}
			p_section->state = SECTION_STATE_READY;
			emit_signal(SNAME("section_ready"), id, root);
			if (root->has_method(SNAME("_section_ready"))) {
				root->call(SNAME("_section_ready"));
			}
		} break;

		case SECTION_STATE_READY: {
			if (p_section->unload_requested) {
				p_section->state = SECTION_STATE_DETACHING;
			}
		} break;

		case SECTION_STATE_DETACHING: {
			Node *root = _get_root(p_section);
			if (root) {
				while (root->get_child_count(false) > 0) {
					if (r_budget_spent) {
						return;
					}
					Node *child = root->get_child(root->get_child_count(false) - 1, false);
					root->remove_child(child);
					memdelete(child);
					if (OS::get_singleton()->get_ticks_usec() >= p_deadline_usec) {
						r_budget_spent = true;
					}
				}
			}
			_finish_unload(p_section);
		} break;

		case SECTION_STATE_UNKNOWN: {
		} break;
	}
}

void SectionStreamer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process_internal(true);
		} break;

		case NOTIFICATION_EXIT_TREE: {
			set_process_internal(false);
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			if (sections.is_empty()) {
				return;
			}
			const uint64_t budget = _get_budget_usec();
			const uint64_t begin = OS::get_singleton()->get_ticks_usec();
			const uint64_t deadline = budget == 0 ? UINT64_MAX : begin + budget;
			bool budget_spent = false;
			// Sections can go away while they are stepped, so step a copy of the order.
			Vector<int> ids;
			for (int id : order) {
				ids.push_back(id);
			}
			for (int id : ids) {
				Section **section = sections.getptr(id);
				if (section) {
					_step_section(*section, deadline, budget_spent);
				}
			}
		} break;
	}
}

int SectionStreamer::load_section(const String &p_path, Node *p_parent, const Transform3D &p_transform) {
	ERR_FAIL_COND_V_MSG(!is_inside_tree(), 0, "SectionStreamer.load_section() needs the streamer to be in the scene tree.");
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), 0, "SectionStreamer.load_section() needs a scene path.");
	Error err = ResourceLoader::load_threaded_request(p_path, "PackedScene", true);
	ERR_FAIL_COND_V_MSG(err != OK, 0, vformat("SectionStreamer could not start loading '%s'.", p_path));

	Section *section = memnew(Section);
	section->id = next_id++;
	section->path = p_path;
	section->parent_id = p_parent ? p_parent->get_instance_id() : ObjectID();
	section->transform = p_transform;
	section->has_transform = p_transform != Transform3D();
	sections.insert(section->id, section);
	order.push_back(section->id);
	return section->id;
}

Error SectionStreamer::unload_section(int p_id) {
	Section **section = sections.getptr(p_id);
	ERR_FAIL_NULL_V_MSG(section, ERR_DOES_NOT_EXIST, vformat("SectionStreamer has no section %d.", p_id));
	(*section)->unload_requested = true;
	return OK;
}

bool SectionStreamer::has_section(int p_id) const {
	return sections.has(p_id);
}

bool SectionStreamer::is_section_ready(int p_id) const {
	Section *const *section = sections.getptr(p_id);
	return section && (*section)->state == SECTION_STATE_READY;
}

SectionStreamer::SectionState SectionStreamer::get_section_state(int p_id) const {
	Section *const *section = sections.getptr(p_id);
	return section ? (*section)->state : SECTION_STATE_UNKNOWN;
}

Node *SectionStreamer::get_section_node(int p_id) const {
	Section *const *section = sections.getptr(p_id);
	return section ? _get_root(*section) : nullptr;
}

int SectionStreamer::get_pending_count() const {
	int count = 0;
	for (const KeyValue<int, Section *> &E : sections) {
		if (E.value->state != SECTION_STATE_READY) {
			count++;
		}
	}
	return count;
}

PackedInt32Array SectionStreamer::get_section_ids() const {
	PackedInt32Array ids;
	for (int id : order) {
		ids.push_back(id);
	}
	return ids;
}

void SectionStreamer::set_attach_budget_ms(float p_milliseconds) {
	attach_budget_ms = p_milliseconds;
}

float SectionStreamer::get_attach_budget_ms() const {
	return attach_budget_ms;
}

void SectionStreamer::_bind_methods() {
	ClassDB::bind_static_method("SectionStreamer", D_METHOD("is_supported"), &SectionStreamer::is_supported);

	ClassDB::bind_method(D_METHOD("load_section", "path", "parent", "transform"), &SectionStreamer::load_section, DEFVAL(Variant()), DEFVAL(Transform3D()));
	ClassDB::bind_method(D_METHOD("unload_section", "id"), &SectionStreamer::unload_section);
	ClassDB::bind_method(D_METHOD("has_section", "id"), &SectionStreamer::has_section);
	ClassDB::bind_method(D_METHOD("is_section_ready", "id"), &SectionStreamer::is_section_ready);
	ClassDB::bind_method(D_METHOD("get_section_state", "id"), &SectionStreamer::get_section_state);
	ClassDB::bind_method(D_METHOD("get_section_node", "id"), &SectionStreamer::get_section_node);
	ClassDB::bind_method(D_METHOD("get_pending_count"), &SectionStreamer::get_pending_count);
	ClassDB::bind_method(D_METHOD("get_section_ids"), &SectionStreamer::get_section_ids);

	ClassDB::bind_method(D_METHOD("set_attach_budget_ms", "milliseconds"), &SectionStreamer::set_attach_budget_ms);
	ClassDB::bind_method(D_METHOD("get_attach_budget_ms"), &SectionStreamer::get_attach_budget_ms);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "attach_budget_ms", PROPERTY_HINT_RANGE, "-1,20,0.1,or_greater,suffix:ms"), "set_attach_budget_ms", "get_attach_budget_ms");

	ADD_SIGNAL(MethodInfo("section_ready", PropertyInfo(Variant::INT, "id"), PropertyInfo(Variant::OBJECT, "node", PROPERTY_HINT_NODE_TYPE, "Node")));
	ADD_SIGNAL(MethodInfo("section_unloaded", PropertyInfo(Variant::INT, "id")));
	ADD_SIGNAL(MethodInfo("section_failed", PropertyInfo(Variant::INT, "id"), PropertyInfo(Variant::STRING, "path")));

	BIND_ENUM_CONSTANT(SECTION_STATE_UNKNOWN);
	BIND_ENUM_CONSTANT(SECTION_STATE_LOADING);
	BIND_ENUM_CONSTANT(SECTION_STATE_INSTANTIATING);
	BIND_ENUM_CONSTANT(SECTION_STATE_ATTACHING);
	BIND_ENUM_CONSTANT(SECTION_STATE_READY);
	BIND_ENUM_CONSTANT(SECTION_STATE_DETACHING);
}

SectionStreamer::SectionStreamer() {
}

SectionStreamer::~SectionStreamer() {
	// Anything still in flight is not in the tree yet and belongs to us.
	Vector<int> ids;
	for (int id : order) {
		ids.push_back(id);
	}
	for (int id : ids) {
		Section **section_ptr = sections.getptr(id);
		if (!section_ptr) {
			continue;
		}
		Section *section = *section_ptr;
		if (section->state == SECTION_STATE_INSTANTIATING && section->task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(section->task);
		}
		_discard_section(id);
	}
}
