/**************************************************************************/
/*  acoustic_surface_3d.cpp                                               */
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

#include "acoustic_surface_3d.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/audio_occlusion_tracer.h"
#ifndef PHYSICS_3D_DISABLED
#include "scene/3d/physics/collision_object_3d.h"
#endif // PHYSICS_3D_DISABLED
#include "servers/audio/acoustic_material.h"

void AcousticSurface3D::_register() {
#ifndef PHYSICS_3D_DISABLED
	if (!is_inside_tree()) {
		return;
	}
	CollisionObject3D *collider = Object::cast_to<CollisionObject3D>(get_parent());
	if (!collider || !AudioOcclusionTracer::get_singleton()) {
		return;
	}
	registered_collider = collider->get_instance_id();
	AudioOcclusionTracer::get_singleton()->set_surface_material(registered_collider, material);
#endif
}

void AcousticSurface3D::_unregister() {
#ifndef PHYSICS_3D_DISABLED
	if (registered_collider.is_valid() && AudioOcclusionTracer::get_singleton()) {
		AudioOcclusionTracer::get_singleton()->set_surface_material(registered_collider, Ref<AcousticMaterial>());
	}
#endif
	registered_collider = ObjectID();
}

void AcousticSurface3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_register();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_unregister();
		} break;
		case NOTIFICATION_PARENTED: {
			update_configuration_warnings();
		} break;
	}
}

void AcousticSurface3D::set_material(const Ref<AcousticMaterial> &p_material) {
	if (material == p_material) {
		return;
	}
	if (material.is_valid()) {
		material->disconnect_changed(callable_mp(this, &AcousticSurface3D::_register));
	}
	material = p_material;
	if (material.is_valid()) {
		material->connect_changed(callable_mp(this, &AcousticSurface3D::_register));
	}
	if (is_inside_tree()) {
		_unregister();
		_register();
	}
}

Ref<AcousticMaterial> AcousticSurface3D::get_material() const {
	return material;
}

PackedStringArray AcousticSurface3D::get_configuration_warnings() const {
	PackedStringArray warnings = Node::get_configuration_warnings();
#ifndef PHYSICS_3D_DISABLED
	if (!Object::cast_to<CollisionObject3D>(get_parent())) {
		warnings.push_back(RTR("AcousticSurface3D only works as a child of a CollisionObject3D (a body or an area): it sets the acoustic material of its parent."));
	}
#endif
	return warnings;
}

void AcousticSurface3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_material", "material"), &AcousticSurface3D::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &AcousticSurface3D::get_material);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, "AcousticMaterial"), "set_material", "get_material");
}

AcousticSurface3D::AcousticSurface3D() {
}
