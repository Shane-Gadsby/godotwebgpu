/**************************************************************************/
/*  light_2d_shape_texture.cpp                                            */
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

#include "light_2d_shape_texture.h"

#include "core/math/math_funcs.h"
#include "core/os/os.h"
#include "core/templates/hashfuncs.h"

namespace {

struct SpecHasher {
	static _FORCE_INLINE_ uint32_t hash(const Light2DShapeTexture::Spec &p_spec) { return p_spec.hash(); }
};

struct Entry {
	Ref<ImageTexture> texture;
	int users = 0;
	uint64_t bytes = 0;
};

Mutex cache_mutex;
HashMap<Light2DShapeTexture::Spec, Entry, SpecHasher> cache;
uint64_t generation_count = 0;
uint64_t last_generation_usec = 0;
uint64_t cached_bytes = 0;

// Texels along the long side: one for each pixel, up to the cap, in steps of 16 so near sizes share a texture.
int texels_for(real_t p_extent, int p_cap) {
	int n = (int)Math::ceil(p_extent - 0.0001);
	n = (n + 15) / 16 * 16;
	return CLAMP(n, Light2DShapeTexture::MIN_TEXELS, MAX(p_cap, (int)Light2DShapeTexture::MIN_TEXELS));
}

// Dimensions and scale of a texture that covers a box of p_extent pixels.
void box_dimensions(const Size2 &p_extent, int p_cap, int &r_width, int &r_height, real_t &r_scale) {
	const real_t long_side = MAX(p_extent.x, p_extent.y);
	const real_t short_side = MIN(p_extent.x, p_extent.y);
	int n = texels_for(long_side, p_cap);
	real_t scale = long_side / n;
	if (short_side / scale < (real_t)Light2DShapeTexture::MIN_CROSS_TEXELS) {
		// A thin shape: spend up to eight times the cap (at most 4096) along it so the falloff across it has texels to live in.
		const int wanted = (int)Math::ceil((real_t)Light2DShapeTexture::MIN_CROSS_TEXELS * long_side / MAX(short_side, (real_t)0.01));
		const int hard_cap = MIN(p_cap * 8, 4096);
		n = MAX(n, texels_for(MIN(wanted, hard_cap), hard_cap));
		scale = long_side / n;
	}
	r_scale = scale;
	r_width = MAX(1, (int)Math::ceil(p_extent.x / scale - 0.001));
	r_height = MAX(1, (int)Math::ceil(p_extent.y / scale - 0.001));
}

_FORCE_INLINE_ real_t smooth(real_t p_x) {
	return p_x * p_x * (3 - 2 * p_x);
}

} //namespace

bool Light2DShapeTexture::Spec::operator==(const Spec &p_other) const {
	return kind == p_other.kind && width == p_other.width && height == p_other.height && origin == p_other.origin &&
			a == p_other.a && b == p_other.b && c == p_other.c && d == p_other.d && lut == p_other.lut && points == p_other.points;
}

uint32_t Light2DShapeTexture::Spec::hash() const {
	uint32_t h = hash_murmur3_one_32((uint32_t)kind);
	h = hash_murmur3_one_32((uint32_t)width, h);
	h = hash_murmur3_one_32((uint32_t)height, h);
	h = hash_murmur3_one_float(origin.x, h);
	h = hash_murmur3_one_float(origin.y, h);
	h = hash_murmur3_one_float(a, h);
	h = hash_murmur3_one_float(b, h);
	h = hash_murmur3_one_float(c, h);
	h = hash_murmur3_one_float(d, h);
	if (!lut.is_empty()) {
		h = hash_murmur3_buffer(lut.ptr(), lut.size() * sizeof(uint16_t), h);
	}
	for (const Vector2 &point : points) {
		h = hash_murmur3_one_float(point.x, h);
		h = hash_murmur3_one_float(point.y, h);
	}
	return hash_fmix32(h);
}

Light2DShapeTexture::Layout Light2DShapeTexture::compute_layout(const Params &p_params) {
	Layout layout;
	Spec &spec = layout.spec;
	spec.kind = p_params.kind;

	if (p_params.falloff.is_valid() && p_params.falloff->get_point_count() > 0) {
		const Curve &curve = **p_params.falloff;
		const real_t from = curve.get_min_domain();
		const real_t span = curve.get_max_domain() - from;
		spec.lut.resize(LUT_SIZE);
		uint16_t *w = spec.lut.ptrw();
		for (int i = 0; i < LUT_SIZE; i++) {
			const real_t v = CLAMP(curve.sample_baked(from + span * i / (LUT_SIZE - 1)), (real_t)0, (real_t)1);
			w[i] = (uint16_t)Math::round(v * 65535);
		}
	}

	const int cap = CLAMP(p_params.max_texels, (int)MIN_TEXELS, 2048);
	real_t scale = 1;
	Vector2 polygon_shift; // Where the texture's centre falls, in pixels from the light's position.

	switch (p_params.kind) {
		case KIND_RADIAL: {
			const real_t radius = MAX(p_params.radius, (real_t)0.01);
			const int n = texels_for(radius * 2, cap);
			scale = radius * 2 / n;
			spec.width = spec.height = n;
			spec.origin = Vector2(n / 2.0f, n / 2.0f);
			spec.a = n / 2.0;
			spec.b = CLAMP(p_params.inner_radius, (real_t)0, radius) / scale;
		} break;
		case KIND_SPOT: {
			const real_t radius = MAX(p_params.radius, (real_t)0.01);
			const real_t half = CLAMP(Math::deg_to_rad(p_params.cone_angle) / 2, (real_t)0.001, (real_t)Math::PI);
			const real_t half_inner = CLAMP(Math::deg_to_rad(p_params.cone_inner_angle) / 2, (real_t)0, half);
			// The box around the cone: the apex at the light, the axis along +x.
			const real_t x0 = half > Math::PI / 2 ? Math::cos(half) : 0;
			const real_t y1 = half >= Math::PI / 2 ? 1 : Math::sin(half);
			const int n = texels_for(radius * 2, cap);
			scale = radius * 2 / n;
			const real_t r_texels = n / 2.0;
			spec.width = MAX(1, (int)Math::ceil((1 - x0) * r_texels - 0.001));
			spec.height = MAX(1, (int)Math::ceil(2 * y1 * r_texels - 0.001));
			spec.origin = Vector2(-x0 * r_texels, spec.height / 2.0f);
			spec.a = r_texels;
			spec.b = CLAMP(p_params.inner_radius, (real_t)0, radius) / scale;
			spec.c = half;
			spec.d = half_inner;
		} break;
		case KIND_RECT: {
			const Size2 core = p_params.size.max(Size2(0.01, 0.01));
			const real_t fade = MAX(p_params.falloff_distance, (real_t)0);
			box_dimensions(core + Size2(fade, fade) * 2, cap, spec.width, spec.height, scale);
			spec.origin = Vector2(spec.width / 2.0f, spec.height / 2.0f);
			spec.a = core.x / 2 / scale;
			spec.b = core.y / 2 / scale;
			spec.c = CLAMP(p_params.corner_radius, (real_t)0, MIN(core.x, core.y) / 2) / scale;
			spec.d = fade / scale;
		} break;
		case KIND_LINE: {
			const real_t w = MAX(p_params.width, (real_t)0.01);
			const real_t l = MAX(p_params.length, w);
			box_dimensions(Size2(l, w), cap, spec.width, spec.height, scale);
			spec.origin = Vector2(spec.width / 2.0f, spec.height / 2.0f);
			spec.a = (l - w) / 2 / scale;
			spec.b = w / 2 / scale;
		} break;
		case KIND_POLYGON: {
			Vector<Vector2> outline;
			for (const Vector2 &point : p_params.polygon) {
				if (Math::is_finite(point.x) && Math::is_finite(point.y)) {
					outline.push_back(point);
				}
			}
			spec.width = spec.height = 1; // Fewer than three points light nothing: one clear texel.
			spec.origin = Vector2(0.5, 0.5);
			if (outline.size() < 3) {
				break;
			}
			Rect2 box(outline[0], Size2());
			for (const Vector2 &point : outline) {
				box.expand_to(point);
			}
			const real_t fade = MAX(p_params.falloff_distance, (real_t)0);
			// Room for the fade, and for the antialiased edge of a hard outline: about one texel.
			const real_t margin = MAX(fade, MAX(box.size.x, box.size.y) / MAX(cap - 2, 1));
			box = box.grow(margin);
			box_dimensions(box.size.max(Size2(0.01, 0.01)), cap, spec.width, spec.height, scale);
			spec.origin = Vector2(spec.width / 2.0f, spec.height / 2.0f);
			// Snapped to 1/64 of a texel, so copies of a polygon made by different arithmetic still share.
			for (const Vector2 &point : outline) {
				spec.points.push_back(((point - box.position) / scale * 64).round() / 64);
			}
			spec.d = fade / scale;
			polygon_shift = box.position + Size2(spec.width, spec.height) * scale / 2;
		} break;
	}

	layout.scale = scale;
	layout.shift = p_params.kind == KIND_POLYGON ? polygon_shift : (Vector2(spec.width / 2.0f, spec.height / 2.0f) - spec.origin) * scale;
	return layout;
}

real_t Light2DShapeTexture::sample_falloff(const Spec &p_spec, real_t p_t) {
	const real_t t = CLAMP(p_t, (real_t)0, (real_t)1);
	if (p_spec.lut.is_empty()) {
		return (1 - t) * (1 - t);
	}
	const real_t x = t * (LUT_SIZE - 1);
	const int i = MIN((int)x, LUT_SIZE - 2);
	const real_t f = x - i;
	const uint16_t *lut = p_spec.lut.ptr();
	return (lut[i] * (1 - f) + lut[i + 1] * f) / 65535.0;
}

real_t Light2DShapeTexture::sample_shape(const Spec &p_spec, int p_x, int p_y) {
	const Vector2 p = Vector2(p_x + 0.5f, p_y + 0.5f) - p_spec.origin;
	real_t value = 0;
	switch (p_spec.kind) {
		case KIND_RADIAL: {
			const real_t dist = p.length();
			if (dist < p_spec.a) {
				value = sample_falloff(p_spec, p_spec.a > p_spec.b ? (dist - p_spec.b) / (p_spec.a - p_spec.b) : 0);
			}
		} break;
		case KIND_SPOT: {
			const real_t dist = p.length();
			if (dist >= p_spec.a) {
				break;
			}
			const real_t radial = sample_falloff(p_spec, p_spec.a > p_spec.b ? (dist - p_spec.b) / (p_spec.a - p_spec.b) : 0);
			const real_t angle = dist > 0 ? Math::abs(Math::atan2(p.y, p.x)) : 0;
			// The edge is a smooth step over the angles between the inner and the outer cone, and at least one texel wide.
			const real_t width = MAX(p_spec.c - p_spec.d, (real_t)1 / MAX(dist, (real_t)1));
			const real_t edge = CLAMP((p_spec.c - angle) / width, (real_t)0, (real_t)1);
			value = radial * smooth(edge);
		} break;
		case KIND_RECT: {
			const Vector2 q = p.abs() - Vector2(p_spec.a - p_spec.c, p_spec.b - p_spec.c);
			const real_t dist = q.max(Vector2()).length() + MIN(MAX(q.x, q.y), (real_t)0) - p_spec.c; // Signed distance to the core.
			if (dist <= 0) {
				// The edge of a hard rectangle is antialiased over the texel it falls in.
				value = p_spec.d > 0 ? 1 : CLAMP((real_t)0.5 - dist, (real_t)0, (real_t)1);
			} else if (p_spec.d > 0) {
				value = dist < p_spec.d ? sample_falloff(p_spec, dist / p_spec.d) : 0;
			}
		} break;
		case KIND_LINE: {
			const real_t dist = (p - Vector2(CLAMP(p.x, -p_spec.a, p_spec.a), 0)).length();
			if (dist < p_spec.b) {
				value = sample_falloff(p_spec, dist / p_spec.b);
			}
		} break;
		case KIND_POLYGON: {
			const int n = p_spec.points.size();
			if (n < 3) {
				break;
			}
			const Vector2 q(p_x + 0.5f, p_y + 0.5f);
			const Vector2 *pts = p_spec.points.ptr();
			real_t best = Math::INF;
			bool inside = false; // Even-odd: a self-crossing outline has holes.
			for (int i = 0, j = n - 1; i < n; j = i++) {
				const Vector2 &a = pts[j];
				const Vector2 &b = pts[i];
				if ((a.y > q.y) != (b.y > q.y) && q.x < (b.x - a.x) * (q.y - a.y) / (b.y - a.y) + a.x) {
					inside = !inside;
				}
				const Vector2 ab = b - a;
				const real_t len2 = ab.length_squared();
				const real_t t = len2 > 0 ? CLAMP((q - a).dot(ab) / len2, (real_t)0, (real_t)1) : 0;
				best = MIN(best, (q - (a + ab * t)).length_squared());
			}
			const real_t dist = inside ? -Math::sqrt(best) : Math::sqrt(best); // Signed distance to the outline.
			if (dist <= 0) {
				value = p_spec.d > 0 ? 1 : CLAMP((real_t)0.5 - dist, (real_t)0, (real_t)1);
			} else if (p_spec.d > 0) {
				value = dist < p_spec.d ? sample_falloff(p_spec, dist / p_spec.d) : 0;
			} else {
				value = CLAMP((real_t)0.5 - dist, (real_t)0, (real_t)1);
			}
		} break;
	}
	return CLAMP(value, (real_t)0, (real_t)1);
}

Ref<Image> Light2DShapeTexture::generate_image(const Spec &p_spec) {
	const uint64_t start = OS::get_singleton() ? OS::get_singleton()->get_ticks_usec() : 0;
	Vector<uint8_t> data;
	data.resize(p_spec.width * p_spec.height * 2);
	uint8_t *w = data.ptrw();
	for (int y = 0; y < p_spec.height; y++) {
		for (int x = 0; x < p_spec.width; x++) {
			*w++ = 255;
			*w++ = (uint8_t)Math::round(sample_shape(p_spec, x, y) * 255);
		}
	}
	if (OS::get_singleton()) {
		MutexLock lock(cache_mutex);
		generation_count++;
		last_generation_usec = OS::get_singleton()->get_ticks_usec() - start;
	}
	return Image::create_from_data(p_spec.width, p_spec.height, false, Image::FORMAT_LA8, data);
}

Ref<ImageTexture> Light2DShapeTexture::acquire(const Spec &p_spec) {
	{
		MutexLock lock(cache_mutex);
		Entry *entry = cache.getptr(p_spec);
		if (entry) {
			entry->users++;
			return entry->texture;
		}
	}
	Ref<ImageTexture> texture = ImageTexture::create_from_image(generate_image(p_spec));
	MutexLock lock(cache_mutex);
	Entry *entry = cache.getptr(p_spec);
	if (entry) { // Another thread made it first.
		entry->users++;
		return entry->texture;
	}
	Entry created;
	created.texture = texture;
	created.users = 1;
	created.bytes = p_spec.get_byte_size();
	cached_bytes += created.bytes;
	cache.insert(p_spec, created);
	return texture;
}

void Light2DShapeTexture::release(const Spec &p_spec) {
	Ref<ImageTexture> freed; // Freed outside the lock.
	{
		MutexLock lock(cache_mutex);
		Entry *entry = cache.getptr(p_spec);
		ERR_FAIL_NULL(entry);
		if (--entry->users > 0) {
			return;
		}
		freed = entry->texture;
		cached_bytes -= entry->bytes;
		cache.erase(p_spec);
	}
}

uint64_t Light2DShapeTexture::get_generation_count() {
	MutexLock lock(cache_mutex);
	return generation_count;
}

uint64_t Light2DShapeTexture::get_last_generation_usec() {
	MutexLock lock(cache_mutex);
	return last_generation_usec;
}

int Light2DShapeTexture::get_cached_texture_count() {
	MutexLock lock(cache_mutex);
	return cache.size();
}

uint64_t Light2DShapeTexture::get_cached_byte_size() {
	MutexLock lock(cache_mutex);
	return cached_bytes;
}
