/**************************************************************************/
/*  cinematic_preset_dialog.cpp                                           */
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

#include "cinematic_preset_dialog.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/main/cinematic_preset.h"
#include "servers/rendering/rendering_server.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/world_environment.h"

// Records, as one do and undo step per property, what makes p_target equal to p_wanted (a changed copy of it).
static void _add_changed_properties(EditorUndoRedoManager *p_undo_redo, Object *p_target, const Object *p_wanted) {
	List<PropertyInfo> properties;
	p_wanted->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (!(property.usage & PROPERTY_USAGE_STORAGE) || property.name == CoreStringName(script)) {
			continue;
		}
		const Variant wanted = p_wanted->get(property.name);
		const Variant current = p_target->get(property.name);
		if (wanted != current && property.type != Variant::OBJECT) {
			p_undo_redo->add_do_property(p_target, property.name, wanted);
			p_undo_redo->add_undo_property(p_target, property.name, current);
		}
	}
}

template <typename T>
static T *_find_first(Node *p_root) {
	T *found = Object::cast_to<T>(p_root);
	for (int i = 0; !found && i < p_root->get_child_count(); i++) {
		found = _find_first<T>(p_root->get_child(i));
	}
	return found;
}

static Camera3D *_find_current_camera(Node *p_root) {
	Camera3D *camera = Object::cast_to<Camera3D>(p_root);
	if (camera && camera->is_current()) {
		return camera;
	}
	for (int i = 0; i < p_root->get_child_count(); i++) {
		Camera3D *found = _find_current_camera(p_root->get_child(i));
		if (found) {
			return found;
		}
	}
	return nullptr;
}
#endif // _3D_DISABLED

enum {
	LIGHTING_FULL,
	LIGHTING_LIGHTER,
};

int CinematicPresetDialog::_get_lighting_tier() const {
#ifndef _3D_DISABLED
	const CinematicPreset::LightingTier detected = CinematicPreset::get_lighting_tier();
	// Mobile and Compatibility are left alone whatever the drop-down says.
	if (detected != CinematicPreset::LIGHTING_TIER_NONE && lighting->get_selected_id() == LIGHTING_LIGHTER) {
		return CinematicPreset::LIGHTING_TIER_LIGHTER;
	}
	return detected;
#else
	return 0;
#endif // _3D_DISABLED
}

void CinematicPresetDialog::_apply_to_scene(Node *p_root) {
#ifndef _3D_DISABLED
	WorldEnvironment *world_environment = _find_first<WorldEnvironment>(p_root);
	Camera3D *camera = _find_current_camera(p_root);
	if (!camera) {
		camera = _find_first<Camera3D>(p_root);
	}
	DirectionalLight3D *sun = CinematicPreset::find_sun(p_root);
	const CinematicPreset::LightingTier tier = CinematicPreset::LightingTier(_get_lighting_tier());
	if (!world_environment && !camera && !sun) {
		return;
	}

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Apply Cinematic Preset"), UndoRedo::MERGE_DISABLE, p_root);

	if (world_environment) {
		Ref<Environment> environment = world_environment->get_environment();
		if (environment.is_null()) {
			Ref<Environment> created;
			created.instantiate();
			CinematicPreset::apply_environment(created);
			CinematicPreset::apply_lighting(nullptr, created, nullptr, tier);
			CinematicPreset::apply_sky(created, sun, tier != CinematicPreset::LIGHTING_TIER_NONE && RS::get_singleton()->is_atmosphere_supported());
			undo_redo->add_do_property(world_environment, "environment", created);
			undo_redo->add_undo_property(world_environment, "environment", Variant());
		} else {
			Ref<Environment> wanted = environment->duplicate();
			CinematicPreset::apply_environment(wanted);
			CinematicPreset::apply_lighting(nullptr, wanted, nullptr, tier);
			CinematicPreset::apply_sky(wanted, sun, tier != CinematicPreset::LIGHTING_TIER_NONE && RS::get_singleton()->is_atmosphere_supported());
			_add_changed_properties(undo_redo, environment.ptr(), wanted.ptr());
		}
	}

	// The WorldEnvironment's camera attributes apply to every camera that has none of its own: use them when they
	// exist, and the camera's otherwise.
	Ref<CameraAttributes> attributes;
	Object *owner = nullptr;
	StringName property;
	if (camera && camera->get_attributes().is_valid()) {
		attributes = camera->get_attributes();
	} else if (world_environment && world_environment->get_camera_attributes().is_valid()) {
		attributes = world_environment->get_camera_attributes();
	} else if (camera) {
		owner = camera;
		property = "attributes";
	} else {
		owner = world_environment;
		property = "camera_attributes";
	}
	if (!camera && !world_environment) {
		// Only a sun to change.
	} else if (owner) {
		Ref<CameraAttributesPractical> created;
		created.instantiate();
		CinematicPreset::apply_camera_attributes(created);
		undo_redo->add_do_property(owner, property, created);
		undo_redo->add_undo_property(owner, property, Variant());
	} else {
		Ref<CameraAttributes> wanted = attributes->duplicate();
		CinematicPreset::apply_camera_attributes(wanted);
		_add_changed_properties(undo_redo, attributes.ptr(), wanted.ptr());
	}

	if (sun) {
		const Dictionary sun_properties = CinematicPreset::get_lighting_sun_properties(tier);
		for (const KeyValue<Variant, Variant> &kv : sun_properties) {
			undo_redo->add_do_property(sun, kv.key, kv.value);
			undo_redo->add_undo_property(sun, kv.key, sun->get(kv.key));
		}
	}

	undo_redo->commit_action();
#endif // _3D_DISABLED
}

void CinematicPresetDialog::ok_pressed() {
#ifndef _3D_DISABLED
	const Error err = CinematicPreset::write_project_settings(CinematicPreset::LightingTier(_get_lighting_tier()));
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(TTR("Couldn't save the project settings."));
		return;
	}
	Node *root = EditorInterface::get_singleton()->get_edited_scene_root();
	if (root && apply_to_scene->is_pressed()) {
		_apply_to_scene(root);
	}
#endif // _3D_DISABLED
}

void CinematicPresetDialog::_update_changes() {
	String text = TTR("These project settings will be written (restart the editor to see all of them):") + "\n";
#ifndef _3D_DISABLED
	const Dictionary settings = CinematicPreset::get_project_settings(CinematicPreset::LIGHTING_TIER_NONE);
	for (const KeyValue<Variant, Variant> &kv : settings) {
		text += "\n" + String(kv.key) + " = " + kv.value.get_construct_string();
	}
	text += "\n\n" + TTR("Applied to the open scene: the film tone curve, bloom, vignette, local and auto exposure and motion blur, on its WorldEnvironment and current Camera3D (undo works).");

	const CinematicPreset::LightingTier tier = CinematicPreset::LightingTier(_get_lighting_tier());
	String tier_name = TTR("none: Mobile and Compatibility renderers are left alone");
	if (tier == CinematicPreset::LIGHTING_TIER_RAY_TRACING) {
		tier_name = TTR("full, ray tracing");
	} else if (tier == CinematicPreset::LIGHTING_TIER_RASTER) {
		tier_name = TTR("full, no ray tracing");
	} else if (tier == CinematicPreset::LIGHTING_TIER_LIGHTER) {
		tier_name = TTR("lighter, for slower graphics cards");
	}
	text += "\n\n" + vformat(TTR("Lighting (%s)"), tier_name);
	const Dictionary lighting_settings = CinematicPreset::get_lighting_project_settings(tier);
	for (const KeyValue<Variant, Variant> &kv : lighting_settings) {
		text += "\n" + String(kv.key) + " = " + kv.value.get_construct_string();
	}
	if (tier == CinematicPreset::LIGHTING_TIER_LIGHTER) {
		text += "\n\n" + TTR("Applied to the open scene: SDFGI with 0.1 m cells and at most 4 cascades, so bounce light in a box 102 m across at most (the full preset keeps the scene's reach), SSAO, screen-space reflections off, the physical atmosphere if the scene has a sun and no sky of its own, and shadows with close-up cascade splits on the brightest DirectionalLight3D.");
	} else if (tier != CinematicPreset::LIGHTING_TIER_NONE) {
		text += "\n\n" + TTR("Applied to the open scene: SDFGI with cells of 0.1 m reaching as far as before, SSAO and SSR on its WorldEnvironment, the physical atmosphere if the scene has a sun and no sky of its own, and shadows with close-up cascade splits on the brightest DirectionalLight3D.");
	}
#endif // _3D_DISABLED
	changes->set_text(text);
}

void CinematicPresetDialog::popup_dialog() {
	apply_to_scene->set_disabled(EditorInterface::get_singleton()->get_edited_scene_root() == nullptr);
#ifndef _3D_DISABLED
	lighting->set_disabled(CinematicPreset::get_lighting_tier() == CinematicPreset::LIGHTING_TIER_NONE);
#endif // _3D_DISABLED
	_update_changes();
	popup_centered(Size2(620, 0) * EDSCALE);
}

CinematicPresetDialog::CinematicPresetDialog() {
	set_title(TTRC("Apply Cinematic Preset"));
	set_ok_button_text(TTRC("Apply"));

	VBoxContainer *vbox = memnew(VBoxContainer);
	add_child(vbox);

	HBoxContainer *lighting_row = memnew(HBoxContainer);
	vbox->add_child(lighting_row);
	Label *lighting_label = memnew(Label);
	lighting_label->set_text(TTRC("Lighting:"));
	lighting_row->add_child(lighting_label);
	lighting = memnew(OptionButton);
	lighting->set_accessibility_name(TTRC("Lighting:"));
	lighting->add_item(TTRC("Full"), LIGHTING_FULL);
	lighting->add_item(TTRC("Lighter (slower graphics cards)"), LIGHTING_LIGHTER);
	lighting->connect(SceneStringName(item_selected), callable_mp(this, &CinematicPresetDialog::_update_changes).unbind(1));
	lighting_row->add_child(lighting);

	changes = memnew(Label);
	changes->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	changes->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	changes->set_custom_minimum_size(Size2(580, 0) * EDSCALE);
	vbox->add_child(changes);

	apply_to_scene = memnew(CheckBox);
	apply_to_scene->set_text(TTRC("Also apply to the open scene"));
	apply_to_scene->set_pressed(true);
	vbox->add_child(apply_to_scene);
}
