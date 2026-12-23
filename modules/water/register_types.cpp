/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "buoyancy_3d.h"
#include "sand_material_3d.h"
#include "ship_propulsion_3d.h"
#ifndef _3D_DISABLED
#include "swimmer_3d.h"
#include "water_surface_3d.h"
#endif // _3D_DISABLED

#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

void initialize_water_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
#ifndef _3D_DISABLED
		GDREGISTER_CLASS(WaterSurface3D);
#endif // _3D_DISABLED
		GDREGISTER_CLASS(SandMaterial3D);
		// The shore's data for materials that are not the water (a beach), as global shader parameters: a material that
		// says `global uniform sampler2D water_shore_swash;` finds them whether or not a WaterSurface3D has started yet.
		// A WaterSurface3D writes them (see WaterSurface3D::_publish_shore_globals()). Dormant, they hold zeros.
		if (RS::get_singleton() != nullptr) {
			RS::get_singleton()->global_shader_parameter_add("water_shore_rect", RSE::GLOBAL_VAR_TYPE_VEC4, Vector4(0, 0, 0, 0));
			RS::get_singleton()->global_shader_parameter_add("water_shore_swash", RSE::GLOBAL_VAR_TYPE_SAMPLER2D, RID());
			RS::get_singleton()->global_shader_parameter_add("water_sea_level", RSE::GLOBAL_VAR_TYPE_FLOAT, 0.0f);
		}
#ifndef _3D_DISABLED
		GDREGISTER_CLASS(Swimmer3D);
#endif // _3D_DISABLED
#ifndef PHYSICS_3D_DISABLED
		GDREGISTER_CLASS(Buoyancy3D);
		GDREGISTER_CLASS(ShipPropulsion3D);
#endif // PHYSICS_3D_DISABLED
	}
}

void uninitialize_water_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
#ifndef _3D_DISABLED
		WaterSurface3D::cleanup_statics();
#endif // _3D_DISABLED
		SandMaterial3D::cleanup_statics();
	}
}
