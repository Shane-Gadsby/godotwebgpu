/**************************************************************************/
/*  gltf_material_extensions.cpp                                          */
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

// glTF material extensions that map onto StandardMaterial3D features:
// KHR_materials_clearcoat, KHR_materials_sheen, KHR_materials_iridescence,
// KHR_materials_specular, KHR_materials_ior, KHR_materials_anisotropy,
// KHR_materials_transmission (approximated) and KHR_materials_volume (the
// attenuation, on the refraction).
// Both directions live here: _parse_material_extensions() for import and
// _serialize_material_extensions() for export.

#include "gltf_document.h"
#include "gltf_state.h"
#include "structures/gltf_texture.h"

#include "core/io/image.h"
#include "core/math/math_funcs.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"

namespace {

// Godot's metallic_specular 0.5 is F0 = 0.04, so F0 = 0.08 * metallic_specular.
constexpr float GODOT_SPECULAR_F0_SCALE = 0.08f;

float _ior_to_f0(float p_ior) {
	const float r = (p_ior - 1.0f) / (p_ior + 1.0f);
	return r * r;
}

float _f0_to_ior(float p_f0) {
	const float s = Math::sqrt(CLAMP(p_f0, 0.0f, 0.99f));
	return (1.0f + s) / (1.0f - s);
}

// StandardMaterial3D's albedo color is sRGB and the blend happens on linear
// light, so the premultiplication has to as well.
Color _premultiply_albedo(const Color &p_albedo) {
	Color linear = p_albedo.srgb_to_linear();
	linear.r *= linear.a;
	linear.g *= linear.a;
	linear.b *= linear.a;
	Color result = linear.linear_to_srgb();
	result.a = p_albedo.a;
	return result;
}

Color _unpremultiply_albedo(const Color &p_albedo) {
	Color linear = p_albedo.srgb_to_linear();
	if (linear.a > CMP_EPSILON) {
		linear.r = MIN(linear.r / linear.a, 1.0f);
		linear.g = MIN(linear.g / linear.a, 1.0f);
		linear.b = MIN(linear.b / linear.a, 1.0f);
	} else {
		// Nothing of the color survives a fully clear pixel.
		linear = Color(1, 1, 1, linear.a);
	}
	Color result = linear.linear_to_srgb();
	result.a = p_albedo.a;
	return result;
}

// The premultiplied blend scales the color with the material's alpha, but a
// base color texture's alpha reaches the shader only as ALPHA, which the blend
// leaves out of the color. A texture that varies in alpha therefore can't be
// premultiplied by the factor alone.
bool _albedo_texture_has_alpha(const Ref<BaseMaterial3D> &p_material) {
	Ref<Texture2D> texture = p_material->get_texture(BaseMaterial3D::TEXTURE_ALBEDO);
	if (texture.is_null()) {
		return false;
	}
	Ref<Image> image = texture->get_image();
	return image.is_valid() && image->detect_alpha() != Image::ALPHA_NONE;
}

constexpr const char *PREMULTIPLIED_TRANSMISSION_META = "gltf_transmission";

GLTFTextureIndex _texture_info_index(const Dictionary &p_dict, const String &p_key) {
	if (!p_dict.has(p_key)) {
		return -1;
	}
	const Dictionary info = p_dict[p_key];
	if (!info.has("index")) {
		return -1;
	}
	return info["index"];
}

int _texture_info_texcoord(const Dictionary &p_dict, const String &p_key) {
	if (!p_dict.has(p_key)) {
		return 0;
	}
	const Dictionary info = p_dict[p_key];
	return info.has("texCoord") ? int(info["texCoord"]) : 0;
}

void _name_extension_texture(const Ref<Texture2D> &p_texture, const String &p_path, const String &p_mat_name, const String &p_suffix) {
	if (p_texture->get_name().is_empty()) {
		if (p_path.is_empty()) {
			p_texture->set_name(p_mat_name + p_suffix);
		} else {
			p_texture->set_name(p_path.get_file().get_basename());
		}
	}
}

} // namespace

Ref<Image> GLTFDocument::_get_texture_source_image(Ref<GLTFState> p_state, GLTFTextureIndex p_texture) {
	ERR_FAIL_INDEX_V(p_texture, p_state->textures.size(), Ref<Image>());
	const GLTFImageIndex image_index = p_state->textures[p_texture]->get_src_image();
	ERR_FAIL_INDEX_V(image_index, p_state->source_images.size(), Ref<Image>());
	const Ref<Image> source = p_state->source_images[image_index];
	if (source.is_null() || source->is_empty()) {
		return Ref<Image>();
	}
	Ref<Image> image = source->duplicate();
	image->clear_mipmaps();
	if (image->is_compressed() && image->decompress() != OK) {
		return Ref<Image>();
	}
	image->convert(Image::FORMAT_RGBA8);
	return image;
}

// Godot reads one texture for the clear coat: R is the amount, G the roughness
// (the same layout as glTF, whose two textures are R and G of separate images).
// The iridescence's amount (R) and thickness (G) are packed the same way.
Ref<Texture2D> GLTFDocument::_pack_clearcoat_texture(Ref<GLTFState> p_state, GLTFTextureIndex p_coat_texture, GLTFTextureIndex p_roughness_texture, const String &p_name) {
	Ref<Image> coat_image;
	Ref<Image> roughness_image;
	if (p_coat_texture != -1) {
		coat_image = _get_texture_source_image(p_state, p_coat_texture);
	}
	if (p_roughness_texture != -1) {
		roughness_image = _get_texture_source_image(p_state, p_roughness_texture);
	}
	if (coat_image.is_null() && roughness_image.is_null()) {
		return Ref<Texture2D>();
	}
	int width = 0;
	int height = 0;
	for (const Ref<Image> &image : { coat_image, roughness_image }) {
		if (image.is_valid() && image->get_width() * image->get_height() > width * height) {
			width = image->get_width();
			height = image->get_height();
		}
	}
	for (Ref<Image> *image : { &coat_image, &roughness_image }) {
		if (image->is_valid() && ((*image)->get_width() != width || (*image)->get_height() != height)) {
			(*image)->resize(width, height, Image::INTERPOLATE_LANCZOS);
		}
	}

	Vector<uint8_t> packed;
	packed.resize(width * height * 4);
	uint8_t *dst = packed.ptrw();
	const Vector<uint8_t> coat_data = coat_image.is_valid() ? coat_image->get_data() : Vector<uint8_t>();
	const Vector<uint8_t> roughness_data = roughness_image.is_valid() ? roughness_image->get_data() : Vector<uint8_t>();
	const uint8_t *coat_src = coat_data.ptr();
	const uint8_t *roughness_src = roughness_data.ptr();
	for (int i = 0; i < width * height; i++) {
		// A missing texture is white: it leaves its factor alone.
		dst[i * 4 + 0] = coat_src ? coat_src[i * 4 + 0] : 255;
		dst[i * 4 + 1] = roughness_src ? roughness_src[i * 4 + 1] : 255;
		dst[i * 4 + 2] = 0;
		dst[i * 4 + 3] = 255;
	}
	Ref<Image> result = Image::create_from_data(width, height, false, Image::FORMAT_RGBA8, packed);
	result->generate_mipmaps();
	Ref<ImageTexture> texture = ImageTexture::create_from_image(result);
	texture->set_name(p_name);
	return texture;
}

// Godot reads one texture for the sheen: RGB the colour (sRGB) and A the
// roughness, which is where glTF's two textures hold them.
Ref<Texture2D> GLTFDocument::_pack_sheen_texture(Ref<GLTFState> p_state, GLTFTextureIndex p_color_texture, GLTFTextureIndex p_roughness_texture, const String &p_name) {
	Ref<Image> color_image;
	Ref<Image> roughness_image;
	if (p_color_texture != -1) {
		color_image = _get_texture_source_image(p_state, p_color_texture);
	}
	if (p_roughness_texture != -1) {
		roughness_image = _get_texture_source_image(p_state, p_roughness_texture);
	}
	if (color_image.is_null() && roughness_image.is_null()) {
		return Ref<Texture2D>();
	}
	int width = 0;
	int height = 0;
	for (const Ref<Image> &image : { color_image, roughness_image }) {
		if (image.is_valid() && image->get_width() * image->get_height() > width * height) {
			width = image->get_width();
			height = image->get_height();
		}
	}
	for (Ref<Image> *image : { &color_image, &roughness_image }) {
		if (image->is_valid() && ((*image)->get_width() != width || (*image)->get_height() != height)) {
			(*image)->resize(width, height, Image::INTERPOLATE_LANCZOS);
		}
	}

	Vector<uint8_t> packed;
	packed.resize(width * height * 4);
	uint8_t *dst = packed.ptrw();
	const Vector<uint8_t> color_data = color_image.is_valid() ? color_image->get_data() : Vector<uint8_t>();
	const Vector<uint8_t> roughness_data = roughness_image.is_valid() ? roughness_image->get_data() : Vector<uint8_t>();
	const uint8_t *color_src = color_data.ptr();
	const uint8_t *roughness_src = roughness_data.ptr();
	for (int i = 0; i < width * height; i++) {
		// A missing texture is white: it leaves its factor alone.
		for (int c = 0; c < 3; c++) {
			dst[i * 4 + c] = color_src ? color_src[i * 4 + c] : 255;
		}
		dst[i * 4 + 3] = roughness_src ? roughness_src[i * 4 + 3] : 255;
	}
	Ref<Image> result = Image::create_from_data(width, height, false, Image::FORMAT_RGBA8, packed);
	result->generate_mipmaps();
	Ref<ImageTexture> texture = ImageTexture::create_from_image(result);
	texture->set_name(p_name);
	return texture;
}

// glTF's anisotropy texture holds the direction in RG and the strength in B.
// Godot's flowmap holds the direction in RG and the strength in A (see the
// "rga" swizzle in BaseMaterial3D's shader). The rotation is baked in, since
// Godot has no rotation parameter. Without a texture, a rotation alone becomes
// a flowmap of one pixel.
Ref<Texture2D> GLTFDocument::_build_anisotropy_flowmap(Ref<GLTFState> p_state, GLTFTextureIndex p_texture, float p_rotation, const String &p_name) {
	const float cos_r = Math::cos(p_rotation);
	const float sin_r = Math::sin(p_rotation);
	Ref<Image> result;
	if (p_texture == -1) {
		if (Math::is_zero_approx(p_rotation)) {
			return Ref<Texture2D>();
		}
		Vector<uint8_t> pixel;
		pixel.resize(4);
		pixel.write[0] = uint8_t(Math::round((cos_r * 0.5f + 0.5f) * 255.0f));
		pixel.write[1] = uint8_t(Math::round((sin_r * 0.5f + 0.5f) * 255.0f));
		pixel.write[2] = 0;
		pixel.write[3] = 255;
		result = Image::create_from_data(1, 1, false, Image::FORMAT_RGBA8, pixel);
	} else {
		Ref<Image> source = _get_texture_source_image(p_state, p_texture);
		if (source.is_null()) {
			return Ref<Texture2D>();
		}
		const int count = source->get_width() * source->get_height();
		Vector<uint8_t> data = source->get_data();
		uint8_t *px = data.ptrw();
		for (int i = 0; i < count; i++) {
			const float dx = px[i * 4 + 0] / 255.0f * 2.0f - 1.0f;
			const float dy = px[i * 4 + 1] / 255.0f * 2.0f - 1.0f;
			const float rx = dx * cos_r - dy * sin_r;
			const float ry = dx * sin_r + dy * cos_r;
			const uint8_t strength = px[i * 4 + 2];
			px[i * 4 + 0] = uint8_t(Math::round(CLAMP(rx * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f));
			px[i * 4 + 1] = uint8_t(Math::round(CLAMP(ry * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f));
			px[i * 4 + 2] = 0;
			px[i * 4 + 3] = strength;
		}
		result = Image::create_from_data(source->get_width(), source->get_height(), false, Image::FORMAT_RGBA8, data);
	}
	result->generate_mipmaps();
	Ref<ImageTexture> texture = ImageTexture::create_from_image(result);
	texture->set_name(p_name);
	return texture;
}

void GLTFDocument::_parse_material_extensions(Ref<GLTFState> p_state, const Dictionary &p_material_dict, Ref<StandardMaterial3D> p_material, int p_primary_texture_coord, HashMap<String, Ref<Texture2D>> &r_packed_textures, HashMap<String, int> &r_unsupported_counts) {
	if (!p_material_dict.has("extensions")) {
		return;
	}
	const Dictionary extensions = p_material_dict["extensions"];
	const String material_name = p_material->get_name();

	// Godot has one UV map for these textures, the one of the base color texture.
	auto check_texcoord = [&](const Dictionary &p_ext, const String &p_key, const String &p_label) {
		const int coord = _texture_info_texcoord(p_ext, p_key);
		if (p_primary_texture_coord != -1 && coord != p_primary_texture_coord) {
			WARN_PRINT(vformat("glTF: File uses different UV maps for %s and base color textures. Godot does not support this. Using base color texture's UV map only and ignoring %s texture's UV map.", p_label, p_label));
		}
	};

	// KHR_materials_clearcoat.
	if (extensions.has("KHR_materials_clearcoat")) {
		const Dictionary coat = extensions["KHR_materials_clearcoat"];
		const float factor = coat.get("clearcoatFactor", 0.0f);
		if (factor > 0.0f) {
			p_material->set_feature(BaseMaterial3D::FEATURE_CLEARCOAT, true);
			p_material->set_clearcoat(factor);
			p_material->set_clearcoat_roughness(coat.get("clearcoatRoughnessFactor", 0.0f));

			const GLTFTextureIndex coat_texture = _texture_info_index(coat, "clearcoatTexture");
			const GLTFTextureIndex roughness_texture = _texture_info_index(coat, "clearcoatRoughnessTexture");
			if (coat_texture != -1) {
				check_texcoord(coat, "clearcoatTexture", "clear coat");
			}
			if (roughness_texture != -1) {
				check_texcoord(coat, "clearcoatRoughnessTexture", "clear coat roughness");
			}
			if (coat_texture != -1 || roughness_texture != -1) {
				const bool shared = coat_texture != -1 && roughness_texture != -1 &&
						(coat_texture == roughness_texture ||
								p_state->textures[coat_texture]->get_src_image() == p_state->textures[roughness_texture]->get_src_image());
				if (shared) {
					// The same image holds the coat in R and its roughness in G: Godot's own layout.
					p_material->set_texture(BaseMaterial3D::TEXTURE_CLEARCOAT, _get_texture(p_state, coat_texture, TEXTURE_TYPE_GENERIC));
				} else {
					const String key = vformat("clearcoat:%d:%d", coat_texture, roughness_texture);
					Ref<Texture2D> packed;
					if (r_packed_textures.has(key)) {
						packed = r_packed_textures[key];
					} else {
						packed = _pack_clearcoat_texture(p_state, coat_texture, roughness_texture, material_name + "_clearcoat");
						r_packed_textures[key] = packed;
					}
					if (packed.is_valid()) {
						p_material->set_texture(BaseMaterial3D::TEXTURE_CLEARCOAT, packed);
					} else {
						WARN_PRINT(vformat("glTF: Couldn't read the clear coat textures of material '%s'. The clear coat will use its factors only.", material_name));
					}
				}
			}
			const GLTFTextureIndex normal_texture = _texture_info_index(coat, "clearcoatNormalTexture");
			if (normal_texture != -1) {
				check_texcoord(coat, "clearcoatNormalTexture", "clear coat normal");
				const Dictionary normal_info = coat["clearcoatNormalTexture"];
				p_material->set_feature(BaseMaterial3D::FEATURE_CLEARCOAT_NORMAL_MAPPING, true);
				p_material->set_clearcoat_normal_scale(normal_info.get("scale", 1.0f));
				p_material->set_texture(BaseMaterial3D::TEXTURE_CLEARCOAT_NORMAL, _get_texture(p_state, normal_texture, TEXTURE_TYPE_NORMAL));
			}
		}
	}

	// KHR_materials_sheen. The colour factor is linear; a black one switches the
	// whole layer off.
	if (extensions.has("KHR_materials_sheen")) {
		const Dictionary sheen = extensions["KHR_materials_sheen"];
		Color color(0, 0, 0);
		if (sheen.has("sheenColorFactor")) {
			const Array factor = sheen["sheenColorFactor"];
			if (factor.size() == 3) {
				color = Color(factor[0], factor[1], factor[2]);
			}
		}
		if (color.r > 0.0f || color.g > 0.0f || color.b > 0.0f) {
			p_material->set_feature(BaseMaterial3D::FEATURE_SHEEN, true);
			p_material->set_sheen(1.0f);
			p_material->set_sheen_color(color.linear_to_srgb());
			p_material->set_sheen_roughness(sheen.get("sheenRoughnessFactor", 0.0f));

			const GLTFTextureIndex color_texture = _texture_info_index(sheen, "sheenColorTexture");
			const GLTFTextureIndex roughness_texture = _texture_info_index(sheen, "sheenRoughnessTexture");
			if (color_texture != -1) {
				check_texcoord(sheen, "sheenColorTexture", "sheen colour");
			}
			if (roughness_texture != -1) {
				check_texcoord(sheen, "sheenRoughnessTexture", "sheen roughness");
			}
			if (color_texture != -1 || roughness_texture != -1) {
				const bool shared = color_texture != -1 && roughness_texture != -1 &&
						(color_texture == roughness_texture ||
								p_state->textures[color_texture]->get_src_image() == p_state->textures[roughness_texture]->get_src_image());
				if (shared) {
					// The same image holds the colour in RGB and the roughness in A: Godot's own layout.
					p_material->set_texture(BaseMaterial3D::TEXTURE_SHEEN, _get_texture(p_state, color_texture, TEXTURE_TYPE_GENERIC));
				} else {
					const String key = vformat("sheen:%d:%d", color_texture, roughness_texture);
					Ref<Texture2D> packed;
					if (r_packed_textures.has(key)) {
						packed = r_packed_textures[key];
					} else {
						packed = _pack_sheen_texture(p_state, color_texture, roughness_texture, material_name + "_sheen");
						r_packed_textures[key] = packed;
					}
					if (packed.is_valid()) {
						p_material->set_texture(BaseMaterial3D::TEXTURE_SHEEN, packed);
					} else {
						WARN_PRINT(vformat("glTF: Couldn't read the sheen textures of material '%s'. The sheen will use its factors only.", material_name));
					}
				}
			}
		}
	}

	// KHR_materials_iridescence.
	if (extensions.has("KHR_materials_iridescence")) {
		const Dictionary iridescence = extensions["KHR_materials_iridescence"];
		const float factor = iridescence.get("iridescenceFactor", 0.0f);
		if (factor > 0.0f) {
			p_material->set_feature(BaseMaterial3D::FEATURE_IRIDESCENCE, true);
			p_material->set_iridescence(factor);
			p_material->set_iridescence_ior(iridescence.get("iridescenceIor", 1.3f));
			p_material->set_iridescence_thickness_min(iridescence.get("iridescenceThicknessMinimum", 100.0f));
			p_material->set_iridescence_thickness_max(iridescence.get("iridescenceThicknessMaximum", 400.0f));

			const GLTFTextureIndex amount_texture = _texture_info_index(iridescence, "iridescenceTexture");
			const GLTFTextureIndex thickness_texture = _texture_info_index(iridescence, "iridescenceThicknessTexture");
			if (amount_texture != -1) {
				check_texcoord(iridescence, "iridescenceTexture", "iridescence");
			}
			if (thickness_texture != -1) {
				check_texcoord(iridescence, "iridescenceThicknessTexture", "iridescence thickness");
			}
			if (amount_texture != -1 || thickness_texture != -1) {
				const bool shared = amount_texture != -1 && thickness_texture != -1 &&
						(amount_texture == thickness_texture ||
								p_state->textures[amount_texture]->get_src_image() == p_state->textures[thickness_texture]->get_src_image());
				if (shared) {
					p_material->set_texture(BaseMaterial3D::TEXTURE_IRIDESCENCE, _get_texture(p_state, amount_texture, TEXTURE_TYPE_GENERIC));
				} else {
					const String key = vformat("iridescence:%d:%d", amount_texture, thickness_texture);
					Ref<Texture2D> packed;
					if (r_packed_textures.has(key)) {
						packed = r_packed_textures[key];
					} else {
						packed = _pack_clearcoat_texture(p_state, amount_texture, thickness_texture, material_name + "_iridescence");
						r_packed_textures[key] = packed;
					}
					if (packed.is_valid()) {
						p_material->set_texture(BaseMaterial3D::TEXTURE_IRIDESCENCE, packed);
					} else {
						WARN_PRINT(vformat("glTF: Couldn't read the iridescence textures of material '%s'. The iridescence will use its factors only.", material_name));
					}
				}
			}
		}
	}

	// KHR_materials_volume. The values are kept whatever the transmission mode,
	// so that an export writes them back; only the refraction draws them.
	if (extensions.has("KHR_materials_volume")) {
		const Dictionary volume = extensions["KHR_materials_volume"];
		const float thickness = volume.get("thicknessFactor", 0.0f);
		if (thickness > 0.0f) {
			p_material->set_refraction_thickness(thickness);
			// Without a distance, light is never absorbed.
			p_material->set_refraction_attenuation_distance(volume.get("attenuationDistance", INFINITY));
			Color color(1, 1, 1);
			if (volume.has("attenuationColor")) {
				const Array factor = volume["attenuationColor"];
				if (factor.size() == 3) {
					color = Color(factor[0], factor[1], factor[2]);
				}
			}
			p_material->set_refraction_attenuation_color(color.linear_to_srgb());
			const GLTFTextureIndex thickness_texture = _texture_info_index(volume, "thicknessTexture");
			if (thickness_texture != -1) {
				check_texcoord(volume, "thicknessTexture", "volume thickness");
				p_material->set_texture(BaseMaterial3D::TEXTURE_REFRACTION_THICKNESS, _get_texture(p_state, thickness_texture, TEXTURE_TYPE_GENERIC));
			}
			if (extensions.has("KHR_materials_transmission") && _transmission_mode == TRANSMISSION_MODE_REFRACTION) {
				r_unsupported_counts["the bending of light by the thickness of KHR_materials_volume (refraction_scale stays a screen offset)"] += 1;
			} else if (extensions.has("KHR_materials_transmission")) {
				r_unsupported_counts["the attenuation of KHR_materials_volume (only the Refraction transmission mode draws it)"] += 1;
			} else {
				r_unsupported_counts["KHR_materials_volume without KHR_materials_transmission (kept, but nothing shows it)"] += 1;
			}
		}
	}

	// KHR_materials_ior and KHR_materials_specular: both set the F0 of the
	// dielectric, which Godot has as metallic_specular.
	if (extensions.has("KHR_materials_ior") || extensions.has("KHR_materials_specular")) {
		float ior = 1.5f;
		if (extensions.has("KHR_materials_ior")) {
			const Dictionary ior_ext = extensions["KHR_materials_ior"];
			ior = MAX(float(ior_ext.get("ior", 1.5f)), 1.0f);
		}
		float f0 = _ior_to_f0(ior);
		if (extensions.has("KHR_materials_specular")) {
			const Dictionary specular = extensions["KHR_materials_specular"];
			float specular_scale = specular.get("specularFactor", 1.0f);
			if (specular.has("specularColorFactor")) {
				const Array color = specular["specularColorFactor"];
				if (color.size() == 3) {
					const float r = color[0], g = color[1], b = color[2];
					if (Math::is_equal_approx(r, g) && Math::is_equal_approx(g, b)) {
						// A grey specular colour only scales F0.
						f0 = MIN(f0 * r, 1.0f);
					} else if (!Math::is_equal_approx(r, 1.0f) || !Math::is_equal_approx(g, 1.0f) || !Math::is_equal_approx(b, 1.0f)) {
						WARN_VERBOSE(vformat("glTF: Material '%s' has a coloured specular. Godot's specular is a single value, so the colour is ignored.", material_name));
					}
				}
			}
			if (specular.has("specularTexture") || specular.has("specularColorTexture")) {
				WARN_VERBOSE(vformat("glTF: Material '%s' has specular textures. Godot's specular has no texture, so they are ignored.", material_name));
			}
			f0 *= specular_scale;
		}
		p_material->set_specular(CLAMP(f0 / GODOT_SPECULAR_F0_SCALE, 0.0f, 1.0f));
	}

	// KHR_materials_anisotropy.
	if (extensions.has("KHR_materials_anisotropy")) {
		const Dictionary anisotropy = extensions["KHR_materials_anisotropy"];
		const float strength = anisotropy.get("anisotropyStrength", 0.0f);
		if (!Math::is_zero_approx(strength)) {
			p_material->set_feature(BaseMaterial3D::FEATURE_ANISOTROPY, true);
			p_material->set_anisotropy(CLAMP(strength, -1.0f, 1.0f));
			const GLTFTextureIndex texture = _texture_info_index(anisotropy, "anisotropyTexture");
			const float rotation = anisotropy.get("anisotropyRotation", 0.0f);
			if (texture != -1) {
				check_texcoord(anisotropy, "anisotropyTexture", "anisotropy");
			}
			if (texture != -1 || !Math::is_zero_approx(rotation)) {
				const String key = vformat("anisotropy:%d:%f", texture, rotation);
				Ref<Texture2D> flowmap;
				if (r_packed_textures.has(key)) {
					flowmap = r_packed_textures[key];
				} else {
					flowmap = _build_anisotropy_flowmap(p_state, texture, rotation, material_name + "_anisotropy");
					r_packed_textures[key] = flowmap;
				}
				if (flowmap.is_valid()) {
					p_material->set_texture(BaseMaterial3D::TEXTURE_FLOWMAP, flowmap);
				} else if (texture != -1) {
					WARN_PRINT(vformat("glTF: Couldn't read the anisotropy texture of material '%s'. The anisotropy will use its strength only.", material_name));
				}
			}
		}
	}

	// KHR_materials_transmission: Godot has no thin-surface transmission.
	if (extensions.has("KHR_materials_transmission") && _transmission_mode != TRANSMISSION_MODE_IGNORE) {
		const Dictionary transmission = extensions["KHR_materials_transmission"];
		const float factor = CLAMP(float(transmission.get("transmissionFactor", 0.0f)), 0.0f, 1.0f);
		if (factor > 0.0f) {
			if (transmission.has("transmissionTexture")) {
				WARN_VERBOSE(vformat("glTF: Material '%s' has a transmission texture. Godot can't use it, so the transmission factor applies everywhere.", material_name));
			}
			// Transmission lets the light through, which the closest standard
			// setting shows as less opacity. (Godot's refraction takes its
			// amount from the same alpha.)
			Color albedo = p_material->get_albedo();
			const Color base_color = albedo;
			albedo.a *= 1.0f - factor;
			p_material->set_albedo(albedo);
			if (_transmission_mode == TRANSMISSION_MODE_REFRACTION) {
				p_material->set_feature(BaseMaterial3D::FEATURE_REFRACTION, true);
			} else {
				if (p_material->get_transparency() == BaseMaterial3D::TRANSPARENCY_DISABLED) {
					p_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
				}
				// Plain alpha blending scales the reflections down with the
				// diffuse, so glass at full transmission vanishes. The
				// premultiplied blend (ONE, ONE_MINUS_SRC_ALPHA) scales only the
				// background and, with the albedo multiplied by the alpha, the
				// diffuse, and adds the reflections at full strength. Forward+,
				// Mobile and Compatibility all blend it that way and nothing in
				// StandardMaterial3D writes PREMUL_ALPHA_FACTOR.
				if (_albedo_texture_has_alpha(p_material)) {
					WARN_VERBOSE(vformat("glTF: Material '%s' has a base color texture with alpha, which a premultiplied blend can't scale into the color. It uses alpha blending, so its reflections fade with the transmission.", material_name));
				} else {
					p_material->set_blend_mode(BaseMaterial3D::BLEND_MODE_PREMULT_ALPHA);
					p_material->set_albedo(_premultiply_albedo(albedo));
					// What export needs to write the glTF values back.
					Dictionary origin;
					origin["factor"] = factor;
					origin["base_color"] = base_color;
					p_material->set_meta(PREMULTIPLIED_TRANSMISSION_META, origin);
				}
			}
		}
	}

	// Everything else of this family is out of scope.
	for (const Variant &key : extensions.keys()) {
		const String extension_name = key;
		if (extension_name.begins_with("KHR_materials_") &&
				extension_name != "KHR_materials_clearcoat" && extension_name != "KHR_materials_sheen" && extension_name != "KHR_materials_iridescence" && extension_name != "KHR_materials_volume" && extension_name != "KHR_materials_ior" && extension_name != "KHR_materials_specular" &&
				extension_name != "KHR_materials_anisotropy" && extension_name != "KHR_materials_transmission" &&
				extension_name != "KHR_materials_emissive_strength" && extension_name != "KHR_materials_unlit" && extension_name != "KHR_materials_pbrSpecularGlossiness") {
			r_unsupported_counts[extension_name + " (no Godot equivalent)"] += 1;
		}
	}
	if (extensions.has("KHR_materials_transmission") && _transmission_mode == TRANSMISSION_MODE_IGNORE) {
		r_unsupported_counts["KHR_materials_transmission (the transmission mode is Ignore)"] += 1;
	}
}

void GLTFDocument::_get_exported_base_color(Ref<BaseMaterial3D> p_material, Color &r_base_color, float &r_transmission) {
	const Color albedo = p_material->get_albedo();
	r_base_color = albedo;
	r_transmission = 0.0f;

	// Godot's refraction takes the opacity as its transmission.
	if (p_material->get_feature(BaseMaterial3D::FEATURE_REFRACTION)) {
		r_base_color.a = 1.0f;
		r_transmission = 1.0f - albedo.a;
		return;
	}
	if (p_material->get_blend_mode() != BaseMaterial3D::BLEND_MODE_PREMULT_ALPHA || p_material->get_transparency() == BaseMaterial3D::TRANSPARENCY_DISABLED) {
		return;
	}

	// A premultiplied material made by the import of a transmission goes back
	// to the factor and base color it came from, unless it was edited since.
	if (p_material->has_meta(PREMULTIPLIED_TRANSMISSION_META)) {
		const Dictionary origin = p_material->get_meta(PREMULTIPLIED_TRANSMISSION_META);
		const float factor = origin.get("factor", 0.0f);
		const Color base_color = origin.get("base_color", Color(1, 1, 1, 1));
		Color expected = base_color;
		expected.a *= 1.0f - factor;
		expected = _premultiply_albedo(expected);
		const float epsilon = 0.002f;
		if (Math::abs(expected.r - albedo.r) < epsilon && Math::abs(expected.g - albedo.g) < epsilon &&
				Math::abs(expected.b - albedo.b) < epsilon && Math::abs(expected.a - albedo.a) < epsilon) {
			r_base_color = base_color;
			r_transmission = factor;
			return;
		}
	}

	// Any other premultiplied material is a color that carries its alpha, which
	// glTF writes straight.
	r_base_color = _unpremultiply_albedo(albedo);
}

void GLTFDocument::_serialize_material_extensions(Ref<GLTFState> p_state, Ref<BaseMaterial3D> p_material, const String &p_mat_name, Dictionary &r_extensions) {
	const bool with_textures = _image_format != "None";
	const StandardMaterial3D::TextureFilter filter = p_material->get_texture_filter();
	const bool repeats = p_material->get_flag(BaseMaterial3D::FLAG_USE_TEXTURE_REPEAT);

	if (p_material->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT) && p_material->get_clearcoat() > 0.0f) {
		Dictionary coat;
		coat["clearcoatFactor"] = p_material->get_clearcoat();
		coat["clearcoatRoughnessFactor"] = p_material->get_clearcoat_roughness();
		const Ref<Texture2D> texture = p_material->get_texture(BaseMaterial3D::TEXTURE_CLEARCOAT);
		if (with_textures && texture.is_valid() && texture->get_image().is_valid()) {
			_name_extension_texture(texture, texture->get_path(), p_mat_name, "_clearcoat");
			const GLTFTextureIndex index = _set_texture(p_state, texture, filter, repeats);
			if (index != -1) {
				// R is the amount and G the roughness in both Godot and glTF, so one texture serves both.
				Dictionary info;
				info["index"] = index;
				coat["clearcoatTexture"] = info;
				coat["clearcoatRoughnessTexture"] = info.duplicate();
			}
		}
		const Ref<Texture2D> normal_texture = p_material->get_texture(BaseMaterial3D::TEXTURE_CLEARCOAT_NORMAL);
		if (with_textures && p_material->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT_NORMAL_MAPPING) && normal_texture.is_valid() && normal_texture->get_image().is_valid()) {
			Ref<Image> image = normal_texture->get_image()->duplicate();
			if (!image->is_compressed() || image->decompress() == OK) {
				// An RG compressed normal map has no blue: glTF wants all three.
				image->clear_mipmaps();
				image->convert(Image::FORMAT_RGBA8);
				for (int y = 0; y < image->get_height(); y++) {
					for (int x = 0; x < image->get_width(); x++) {
						Color c = image->get_pixel(x, y);
						const Vector2 xy = Vector2(c.r, c.g) * 2.0f - Vector2(1.0f, 1.0f);
						c.b = Math::sqrt(MAX(0.0f, 1.0f - xy.dot(xy))) * 0.5f + 0.5f;
						image->set_pixel(x, y, c);
					}
				}
				Ref<ImageTexture> full = ImageTexture::create_from_image(image);
				_name_extension_texture(full, normal_texture->get_path(), p_mat_name, "_clearcoat_normal");
				const GLTFTextureIndex index = _set_texture(p_state, full, filter, repeats);
				if (index != -1) {
					Dictionary info;
					info["index"] = index;
					info["scale"] = p_material->get_clearcoat_normal_scale();
					coat["clearcoatNormalTexture"] = info;
				}
			}
		}
		r_extensions["KHR_materials_clearcoat"] = coat;
		p_state->add_used_extension("KHR_materials_clearcoat");
	}

	const Color sheen_color = p_material->get_sheen_color().srgb_to_linear() * p_material->get_sheen();
	if (p_material->get_feature(BaseMaterial3D::FEATURE_SHEEN) && (sheen_color.r > 0.0f || sheen_color.g > 0.0f || sheen_color.b > 0.0f)) {
		Dictionary sheen;
		sheen["sheenColorFactor"] = Array({ MIN(sheen_color.r, 1.0f), MIN(sheen_color.g, 1.0f), MIN(sheen_color.b, 1.0f) });
		sheen["sheenRoughnessFactor"] = p_material->get_sheen_roughness();
		const Ref<Texture2D> texture = p_material->get_texture(BaseMaterial3D::TEXTURE_SHEEN);
		if (with_textures && texture.is_valid() && texture->get_image().is_valid()) {
			_name_extension_texture(texture, texture->get_path(), p_mat_name, "_sheen");
			const GLTFTextureIndex index = _set_texture(p_state, texture, filter, repeats);
			if (index != -1) {
				// RGB is the colour and A the roughness in both Godot and glTF.
				Dictionary info;
				info["index"] = index;
				sheen["sheenColorTexture"] = info;
				sheen["sheenRoughnessTexture"] = info.duplicate();
			}
		}
		r_extensions["KHR_materials_sheen"] = sheen;
		p_state->add_used_extension("KHR_materials_sheen");
	}

	if (p_material->get_feature(BaseMaterial3D::FEATURE_IRIDESCENCE) && p_material->get_iridescence() > 0.0f) {
		Dictionary iridescence;
		iridescence["iridescenceFactor"] = p_material->get_iridescence();
		iridescence["iridescenceIor"] = p_material->get_iridescence_ior();
		iridescence["iridescenceThicknessMinimum"] = p_material->get_iridescence_thickness_min();
		iridescence["iridescenceThicknessMaximum"] = p_material->get_iridescence_thickness_max();
		const Ref<Texture2D> texture = p_material->get_texture(BaseMaterial3D::TEXTURE_IRIDESCENCE);
		if (with_textures && texture.is_valid() && texture->get_image().is_valid()) {
			_name_extension_texture(texture, texture->get_path(), p_mat_name, "_iridescence");
			const GLTFTextureIndex index = _set_texture(p_state, texture, filter, repeats);
			if (index != -1) {
				// R is the amount and G the thickness in both Godot and glTF.
				Dictionary info;
				info["index"] = index;
				iridescence["iridescenceTexture"] = info;
				iridescence["iridescenceThicknessTexture"] = info.duplicate();
			}
		}
		r_extensions["KHR_materials_iridescence"] = iridescence;
		p_state->add_used_extension("KHR_materials_iridescence");
	}

	if (p_material->get_refraction_thickness() > 0.0f) {
		Dictionary volume;
		volume["thicknessFactor"] = p_material->get_refraction_thickness();
		const float distance = p_material->get_refraction_attenuation_distance();
		if (Math::is_finite(distance) && distance > 0.0f) {
			volume["attenuationDistance"] = distance;
		}
		const Color color = p_material->get_refraction_attenuation_color().srgb_to_linear();
		volume["attenuationColor"] = Array({ MIN(color.r, 1.0f), MIN(color.g, 1.0f), MIN(color.b, 1.0f) });
		const Ref<Texture2D> texture = p_material->get_texture(BaseMaterial3D::TEXTURE_REFRACTION_THICKNESS);
		if (with_textures && texture.is_valid() && texture->get_image().is_valid()) {
			_name_extension_texture(texture, texture->get_path(), p_mat_name, "_thickness");
			const GLTFTextureIndex index = _set_texture(p_state, texture, filter, repeats);
			if (index != -1) {
				Dictionary info;
				info["index"] = index;
				volume["thicknessTexture"] = info;
			}
		}
		r_extensions["KHR_materials_volume"] = volume;
		p_state->add_used_extension("KHR_materials_volume");
	}

	const float metallic_specular = p_material->get_specular();
	if (!Math::is_equal_approx(metallic_specular, 0.5f)) {
		// Keep specularFactor within 0 to 1: below the default, scale the default
		// IOR's F0 with it; above, raise the IOR instead.
		Dictionary specular;
		if (metallic_specular < 0.5f) {
			specular["specularFactor"] = metallic_specular * 2.0f;
		} else {
			Dictionary ior;
			ior["ior"] = _f0_to_ior(metallic_specular * GODOT_SPECULAR_F0_SCALE);
			r_extensions["KHR_materials_ior"] = ior;
			p_state->add_used_extension("KHR_materials_ior");
		}
		if (!specular.is_empty()) {
			r_extensions["KHR_materials_specular"] = specular;
			p_state->add_used_extension("KHR_materials_specular");
		}
	}

	if (p_material->get_feature(BaseMaterial3D::FEATURE_ANISOTROPY) && !Math::is_zero_approx(p_material->get_anisotropy())) {
		Dictionary anisotropy;
		const float strength = p_material->get_anisotropy();
		// A negative Godot anisotropy stretches the highlight across the flow, which is a quarter turn.
		anisotropy["anisotropyStrength"] = Math::abs(strength);
		if (strength < 0.0f) {
			anisotropy["anisotropyRotation"] = Math::PI * 0.5f;
		}
		const Ref<Texture2D> flowmap = p_material->get_texture(BaseMaterial3D::TEXTURE_FLOWMAP);
		if (with_textures && flowmap.is_valid() && flowmap->get_image().is_valid()) {
			Ref<Image> image = flowmap->get_image()->duplicate();
			image->clear_mipmaps();
			if (image->is_compressed()) {
				image->decompress();
			}
			image->convert(Image::FORMAT_RGBA8);
			// Godot keeps the strength in A, glTF in B.
			Vector<uint8_t> data = image->get_data();
			uint8_t *px = data.ptrw();
			const int count = image->get_width() * image->get_height();
			for (int i = 0; i < count; i++) {
				px[i * 4 + 2] = px[i * 4 + 3];
				px[i * 4 + 3] = 255;
			}
			Ref<Image> converted = Image::create_from_data(image->get_width(), image->get_height(), false, Image::FORMAT_RGBA8, data);
			Ref<ImageTexture> converted_texture = ImageTexture::create_from_image(converted);
			converted_texture->set_name(p_mat_name + "_anisotropy");
			const GLTFTextureIndex index = _set_texture(p_state, converted_texture, filter, repeats);
			if (index != -1) {
				Dictionary info;
				info["index"] = index;
				anisotropy["anisotropyTexture"] = info;
			}
		}
		r_extensions["KHR_materials_anisotropy"] = anisotropy;
		p_state->add_used_extension("KHR_materials_anisotropy");
	}

	Color base_color;
	float transmission = 0.0f;
	_get_exported_base_color(p_material, base_color, transmission);
	if (transmission > 0.0f) {
		Dictionary transmission_dict;
		transmission_dict["transmissionFactor"] = transmission;
		r_extensions["KHR_materials_transmission"] = transmission_dict;
		p_state->add_used_extension("KHR_materials_transmission");
	}
}
