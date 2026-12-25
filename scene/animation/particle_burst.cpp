/**************************************************************************/
/*  particle_burst.cpp                                                    */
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

#include "particle_burst.h"

#include "core/io/image.h"
#include "core/object/callable_mp.h"
#include "scene/2d/cpu_particles_2d.h"
#include "scene/2d/gpu_particles_2d.h"
#include "scene/animation/canvas_item_motion.h"
#include "scene/gui/control.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/curve.h"
#include "scene/resources/gradient.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/packed_scene.h"

HashMap<StringName, Ref<Texture2D>> ParticleBurst::textures;

// Drawn here instead of shipped as files: four small shapes, white where the particle's own color shows.
Ref<Texture2D> ParticleBurst::_get_texture(const StringName &p_look) {
	if (const Ref<Texture2D> *found = textures.getptr(p_look)) {
		return *found;
	}
	constexpr int SIZE = 32;
	const String look = p_look;
	Ref<Image> image = Image::create_empty(SIZE, SIZE, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < SIZE; y++) {
		for (int x = 0; x < SIZE; x++) {
			const Vector2 at = (Vector2(x, y) + Vector2(0.5, 0.5)) / (SIZE * 0.5) - Vector2(1, 1);
			const real_t distance = at.length();
			Color color(1, 1, 1, 0);
			if (look == "sparkle") {
				// Four points: the closer to an axis, the farther it reaches.
				const real_t star = Math::sqrt(Math::abs(at.x)) + Math::sqrt(Math::abs(at.y));
				color.a = CLAMP((1 - star) * 6, (real_t)0, (real_t)1);
			} else if (look == "puff") {
				const real_t soft = MAX((real_t)0, 1 - distance);
				color.a = soft * soft * (3 - 2 * soft) * 0.8;
			} else if (look == "coins") {
				const real_t shade = distance > 0.78 ? 0.72 : (distance > 0.66 ? 1.0 : 0.88);
				color = Color(shade, shade, shade, CLAMP((1 - distance) * SIZE * 0.5, (real_t)0, (real_t)1));
				if (Math::abs(at.x) < 0.1 && Math::abs(at.y) < 0.4) {
					color = Color(0.7, 0.7, 0.7, 1);
				}
			} else { // confetti: a slip of paper
				color.a = Math::abs(at.x) < 0.55 && Math::abs(at.y) < 0.9 ? 1 : 0;
			}
			image->set_pixel(x, y, color);
		}
	}
	const Ref<Texture2D> texture = ImageTexture::create_from_image(image);
	textures[p_look] = texture;
	return texture;
}

static Ref<Curve> _make_curve(std::initializer_list<Vector2> p_points) {
	Ref<Curve> curve;
	curve.instantiate();
	for (const Vector2 &point : p_points) {
		curve->add_point(point);
	}
	return curve;
}

// A scene of the game's own: every emitter in it plays once. Returns how long that takes.
static double _start_emitters(Node *p_node) {
	double time = 0;
	if (CPUParticles2D *cpu = Object::cast_to<CPUParticles2D>(p_node)) {
		cpu->set_one_shot(true);
		cpu->restart();
		time = cpu->get_lifetime() * (2 - cpu->get_explosiveness_ratio()) / MAX(cpu->get_speed_scale(), 0.01);
	} else if (GPUParticles2D *gpu = Object::cast_to<GPUParticles2D>(p_node)) {
		gpu->set_one_shot(true);
		gpu->restart();
		time = gpu->get_lifetime() * (2 - gpu->get_explosiveness_ratio()) / MAX(gpu->get_speed_scale(), 0.01);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		time = MAX(time, _start_emitters(p_node->get_child(i)));
	}
	return time;
}

Node2D *ParticleBurst::spawn(Window *p_window, const Rect2 &p_area, const Variant &p_look, const Dictionary &p_options, bool p_reduced) {
	static const Vector<String> known = { "count", "colors", "duration", "strength", "size", "spread", "direction", "texture" };
	for (const KeyValue<Variant, Variant> &kv : p_options) {
		if (!known.has(String(kv.key))) {
			WARN_PRINT(vformat("burst(): there is no option \"%s\". The options are: %s.", kv.key, String(", ").join(known)));
		}
	}
	const Ref<PackedScene> scene = p_look;
	const String look = p_look.is_string() ? String(p_look) : String();
	ERR_FAIL_COND_V_MSG(scene.is_null() && look != "sparkle" && look != "confetti" && look != "puff" && look != "coins", nullptr, vformat("burst(): \"%s\" is not a look. Use \"sparkle\", \"confetti\", \"puff\", \"coins\" or a PackedScene of particles.", p_look));
	double duration = look == "confetti" ? 1.8 : (look == "puff" ? 1.1 : 0.8);
	ERR_FAIL_COND_V_MSG(p_options.has("duration") && (!CanvasItemMotion::read_time_option(p_options, "duration", "burst()", duration) || duration <= 0), nullptr, "burst(): the duration takes milliseconds (800) or a string (\"800ms\").");
	if (p_reduced) {
		return nullptr;
	}

	Node2D *burst = nullptr;
	double time = 0;
	if (scene.is_valid()) {
		Node *node = scene->instantiate();
		burst = Object::cast_to<Node2D>(node);
		if (!burst) {
			if (node) {
				memdelete(node);
			}
			ERR_FAIL_V_MSG(nullptr, "burst(): the root of the particle scene must be a Node2D, such as CPUParticles2D or GPUParticles2D.");
		}
		time = _start_emitters(burst);
		ERR_FAIL_COND_V_MSG((time <= 0 && (memdelete(burst), true)), nullptr, "burst(): the scene has no CPUParticles2D or GPUParticles2D.");
	} else {
		CPUParticles2D *p = memnew(CPUParticles2D);
		burst = p;
		const real_t strength = p_options.get("strength", 1.0);
		const real_t size = p_options.get("size", 1.0);
		const bool confetti = look == "confetti", puff = look == "puff", coins = look == "coins";
		// Enough for the size of what it comes out of, and no more.
		const int natural = CLAMP(int(Math::sqrt(MAX(p_area.get_area(), (real_t)1)) * (puff ? 0.12 : 0.22)), puff ? 6 : 12, 80);
		p->set_emitting(false);
		p->set_amount(CLAMP(int(p_options.get("count", natural)), 1, MAX_PARTICLES));
		p->set_one_shot(true);
		p->set_lifetime(duration);
		p->set_lifetime_randomness(0.4);
		p->set_explosiveness_ratio(puff ? 0.6 : 0.95);
		p->set_use_local_coordinates(true);
		p->set_emission_shape(CPUParticles2D::EMISSION_SHAPE_RECTANGLE);
		p->set_emission_rect_extents(p_area.size * (coins ? 0.25 : 0.45));
		p->set_direction(p_options.get("direction", Vector2(0, -1)));
		p->set_spread(p_options.get("spread", puff ? 35.0 : (confetti || coins ? 55.0 : 180.0)));
		const real_t speed = (confetti ? 420 : (coins ? 360 : (puff ? 45 : 90))) * strength;
		p->set_param_min(CPUParticles2D::PARAM_INITIAL_LINEAR_VELOCITY, speed * 0.4);
		p->set_param_max(CPUParticles2D::PARAM_INITIAL_LINEAR_VELOCITY, speed);
		p->set_gravity(Vector2(0, confetti ? 520 : (coins ? 1100 : (puff ? -30 : 60))));
		if (confetti) {
			p->set_param_min(CPUParticles2D::PARAM_DAMPING, 60);
			p->set_param_max(CPUParticles2D::PARAM_DAMPING, 160);
		}
		p->set_param_max(CPUParticles2D::PARAM_ANGLE, confetti || puff ? 360 : 0);
		p->set_param_min(CPUParticles2D::PARAM_ANGULAR_VELOCITY, confetti ? -540 : (puff ? -40 : 0));
		p->set_param_max(CPUParticles2D::PARAM_ANGULAR_VELOCITY, confetti ? 540 : (puff ? 40 : 0));
		const real_t base = (confetti ? 0.36 : (coins ? 0.55 : (puff ? 1.4 : 0.6))) * size;
		p->set_param_min(CPUParticles2D::PARAM_SCALE, base * 0.6);
		p->set_param_max(CPUParticles2D::PARAM_SCALE, base * 1.2);
		p->set_param_curve(CPUParticles2D::PARAM_SCALE, puff ? _make_curve({ Vector2(0, 0.3), Vector2(1, 1) }) : (confetti || coins ? _make_curve({ Vector2(0, 1), Vector2(0.8, 1), Vector2(1, 0) }) : _make_curve({ Vector2(0, 0), Vector2(0.25, 1), Vector2(1, 0) })));

		Ref<Gradient> fade;
		fade.instantiate();
		fade->set_offsets({ 0.0f, 0.7f, 1.0f });
		fade->set_colors({ Color(1, 1, 1, puff ? 0.6 : 1), Color(1, 1, 1, puff ? 0.35 : 1), Color(1, 1, 1, 0) });
		p->set_color_ramp(fade);

		PackedColorArray colors = p_options.get("colors", PackedColorArray());
		if (colors.is_empty()) {
			if (confetti) {
				colors = { Color(0.96, 0.31, 0.33), Color(1, 0.76, 0.2), Color(0.3, 0.8, 0.45), Color(0.28, 0.6, 1), Color(0.74, 0.42, 0.95) };
			} else if (coins) {
				colors = { Color(1, 0.8, 0.25) };
			} else if (puff) {
				colors = { Color(1, 1, 1) };
			} else {
				colors = { Color(1, 0.95, 0.65), Color(1, 1, 1), Color(1, 0.82, 0.35) };
			}
		}
		// One of them each, not a mix of two.
		Ref<Gradient> pick;
		pick.instantiate();
		pick->set_interpolation_mode(Gradient::GRADIENT_INTERPOLATE_CONSTANT);
		PackedFloat32Array offsets;
		for (int i = 0; i < colors.size(); i++) {
			offsets.push_back(float(i) / colors.size());
		}
		pick->set_offsets(offsets);
		pick->set_colors(colors);
		p->set_color_initial_ramp(pick);

		const Ref<Texture2D> own = p_options.get("texture", Variant());
		p->set_texture(own.is_valid() ? own : _get_texture(look));
		time = duration * (2 - p->get_explosiveness_ratio());
		p->set_emitting(true);
	}
	burst->set_position(p_area.get_center());
	burst->set_name("ParticleBurst");
	CanvasItemPicture::get_layer(p_window)->add_child(burst);
	SceneTree::get_singleton()->create_timer(time + 0.1, false)->connect("timeout", callable_mp((Node *)burst, &Node::queue_free));
	return burst;
}

Node2D *ParticleBurst::spawn_from(Object *p_object, Window *p_window, const Variant &p_look, const Dictionary &p_options, bool p_reduced) {
	Rect2 area;
	ERR_FAIL_COND_V_MSG(!CanvasItemMotion::get_window_rect(p_object, area), nullptr, "burst(): this is not on the screen's tree (a node outside the scene tree, or an element without a box).");
	return spawn(p_window, area, p_look, p_options, p_reduced);
}

void ParticleBurst::finalize() {
	textures.clear();
}
