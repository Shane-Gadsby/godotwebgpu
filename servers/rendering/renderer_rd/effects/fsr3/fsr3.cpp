/**************************************************************************/
/*  fsr3.cpp                                                              */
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

#include "fsr3.h"

#include "core/config/project_settings.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/shader_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_accumulate_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_autogen_reactive_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_debug_view_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_compute_game_vector_field_inpainting_pyramid_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_compute_inpainting_pyramid_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_debug_view_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_disocclusion_mask_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_game_motion_vector_field_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_inpainting_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_interpolation_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_optical_flow_vector_field_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_reconstruct_and_dilate_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_reconstruct_previous_depth_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_fi_setup_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_luma_instability_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_luma_pyramid_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_of_compute_luminance_pyramid_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_of_compute_optical_flow_advanced_pass_v5.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_of_compute_scd_divergence_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_of_filter_optical_flow_pass_v5.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_of_generate_scd_histogram_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_of_prepare_luma_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_of_scale_optical_flow_advanced_pass_v5.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_prepare_inputs_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_prepare_reactivity_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_rcas_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_shading_change_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_shading_change_pyramid_pass.glsl.gen.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_device.h"

// This flag doesn't actually control anything GCC specific in the SDK. It determines if symbols should be exported,
// which is not required for Godot.
#ifndef FFX_GCC
#define FFX_GCC
#endif

// The SDK's headers carry MSVC pragmas and inline helpers that initialise a structure partly.
#if defined(__GNUC__) || defined(__clang__) // clang-cl defines only __clang__.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wmissing-braces"
#pragma GCC diagnostic ignored "-Wunused-variable"
#endif
#include <FidelityFX/host/ffx_frameinterpolation.h>
#include <FidelityFX/host/ffx_fsr3upscaler.h>
#include <FidelityFX/host/ffx_opticalflow.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#ifndef _MSC_VER
#include <wchar.h>
#define wcscpy_s wcscpy
#endif

using namespace RendererRD;

namespace RendererRD {

// The most resources one pass binds (frame interpolation's inpainting pyramids: 13 mips, a texture and a buffer).
static constexpr uint32_t FSR3_MAX_JOB_BINDINGS = 32;
// The SDK stages each pass's constants here until the jobs run. FSR 3's biggest block is a few hundred bytes.
static constexpr uint32_t FSR3_STAGING_SIZE = FFX_MAX_QUEUED_FRAMES * 4096;

// FSR 2 (fsr2.h) has its own, different, FfxResourceDescription, FfxResourceBinding and FfxGpuJobDescription under the same
// names, and a container of one of them would be the same template instantiation as the other's, which the linker merges.
// Each is wrapped in a type of ours so no instantiation here has a name the other effect also uses.
struct FSR3ResourceDescription {
	FfxResourceDescription description = {};
};

struct FSR3Binding {
	FfxResourceBinding binding = {};
};

// What a job needs to be recorded, copied out of the SDK's description when it is scheduled. That description is about
// 72 KB (a whole FfxPipelineState, every binding with a 64 character name, by value), and frame generation schedules about
// 80 jobs a frame: keeping it cost 0.7 ms of CPU a frame in copies alone.
struct FSR3Job {
	enum BindingKind : uint8_t {
		BINDING_TEXTURE,
		BINDING_IMAGE,
		BINDING_BUFFER,
	};
	struct Binding {
		uint32_t slot = 0;
		int32_t resource = -1;
		uint32_t mip = 0;
		BindingKind kind = BINDING_TEXTURE;
	};

	FfxGpuJobType type = FFX_GPU_JOB_COMPUTE;
	// False for a job the backend could not take: executing the list then fails, as the SDK ignores what scheduling
	// returns.
	bool valid = true;
	// Clear.
	float clear_color[4] = {};
	// Clear (target) and copy (source, destination).
	int32_t resource_a = -1;
	int32_t resource_b = -1;
	// Compute.
	const RID *shader = nullptr;
	const RID *pipeline = nullptr;
	uint32_t dimensions[3] = {};
	uint32_t binding_count = 0;
	Binding bindings[FSR3_MAX_JOB_BINDINGS];
	uint32_t constant_count = 0;
	uint32_t constant_slots[FFX_MAX_NUM_CONST_BUFFERS] = {};
	FfxConstantBuffer constants[FFX_MAX_NUM_CONST_BUFFERS] = {};
};

// The uniform set and the constant buffers of the n-th dispatch of a frame. The SDK runs the same passes on the same
// resources in the same order every frame, so the n-th dispatch's set is last frame's unless one of its resources
// changed (a resize, a reset, an alternating history): it is reused without building or hashing the uniforms. Each
// dispatch has its own constant buffers, so they stay the same buffers and the set stays valid; RenderingDevice orders a
// buffer's update after the previous frame's reads, which is why no ring of frames is needed.
struct FSR3DispatchSlot {
	RID shader;
	RID uniform_set;
	uint32_t key_size = 0;
	uint64_t key[FSR3_MAX_JOB_BINDINGS] = {};
	RID constant_buffers[FFX_MAX_NUM_CONST_BUFFERS];
	// What each buffer holds, so an unchanged block is not uploaded again.
	LocalVector<uint32_t> constant_shadow[FFX_MAX_NUM_CONST_BUFFERS];
};

// Texture ids are indices into Resources; the SDK passes them back as FfxResourceInternal.
struct FSR3Resources {
	LocalVector<RID> rids;
	LocalVector<LocalVector<RID>> mip_slice_rids;
	LocalVector<FSR3ResourceDescription> descriptions;
	LocalVector<uint32_t> dynamic_list;
	LocalVector<uint32_t> free_list;

	uint32_t add(RID p_rid, bool p_dynamic, const FfxResourceDescription &p_description) {
		uint32_t index = 0;
		if (free_list.is_empty()) {
			index = rids.size();
			rids.resize(index + 1);
			mip_slice_rids.resize(index + 1);
			descriptions.resize(index + 1);
		} else {
			index = free_list[free_list.size() - 1];
			free_list.resize(free_list.size() - 1);
		}
		rids[index] = p_rid;
		mip_slice_rids[index].clear();
		descriptions[index].description = p_description;
		if (p_dynamic) {
			dynamic_list.push_back(index);
		}
		return index;
	}

	void remove(uint32_t p_index) {
		DEV_ASSERT(p_index < rids.size());
		free_list.push_back(p_index);
		rids[p_index] = RID();
		mip_slice_rids[p_index].clear();
		descriptions[p_index] = FSR3ResourceDescription();
		dynamic_list.erase(p_index);
	}
};

// One compute pass of the SDK, backed by a shader of ours.
struct FSR3Pass {
	ShaderRD *shader = nullptr;
	RID shader_version;
	uint32_t shader_variant = 0;
	RID shader_rid;
	RID pipeline_rid;
	Vector<FSR3Binding> sampled_bindings;
	Vector<FSR3Binding> storage_bindings;
	Vector<FSR3Binding> uniform_bindings;
	// Structured buffers (frame interpolation's counters): read only and read write.
	Vector<FSR3Binding> sampled_buffer_bindings;
	Vector<FSR3Binding> storage_buffer_bindings;
};

// State shared by every context of an effect. The upscaler's device fills `passes`, the frame interpolation's the other
// two tables; create_pipeline_rd() picks the table from the effect the SDK names.
struct FSR3Device {
	FSR3Pass passes[FFX_FSR3UPSCALER_PASS_COUNT];
	FSR3Pass frame_interpolation_passes[FFX_FRAMEINTERPOLATION_PASS_COUNT];
	FSR3Pass optical_flow_passes[FFX_OPTICALFLOW_PASS_COUNT];
	RID point_clamp_sampler;
	RID linear_clamp_sampler;
};

struct FSR3Scratch {
	FSR3Resources resources;
	LocalVector<FSR3Job> gpu_jobs;
	uint32_t gpu_job_count = 0;
	LocalVector<FSR3DispatchSlot> dispatch_slots;
	// Which RenderingDevice frame dispatch_index counts in.
	uint64_t dispatch_frame = UINT64_MAX;
	uint32_t dispatch_index = 0;
	uint8_t *staging = nullptr;
	size_t staging_base = 0;
	FSR3Device *device = nullptr;
};

class FSR3Context {
public:
	FSR3Scratch scratch;
	FfxFsr3UpscalerContext fsr_context = {};
	FfxFsr3UpscalerContextDescription fsr_desc = {};
	bool created = false;

	// Outputs of the upscaler that its frame generation would also read: the SDK wants the caller to own them.
	FfxResourceInternal reconstructed_prev_nearest_depth = { -1 };
	FfxResourceInternal dilated_depth = { -1 };
	FfxResourceInternal dilated_motion_vectors = { -1 };

	Size2i max_render_size;
	Size2i display_size;

	~FSR3Context() {
		if (created) {
			fsr_desc.backendInterface.fpDestroyResource(&fsr_desc.backendInterface, reconstructed_prev_nearest_depth, uint32_t(-1));
			fsr_desc.backendInterface.fpDestroyResource(&fsr_desc.backendInterface, dilated_depth, uint32_t(-1));
			fsr_desc.backendInterface.fpDestroyResource(&fsr_desc.backendInterface, dilated_motion_vectors, uint32_t(-1));
			ffxFsr3UpscalerContextDestroy(&fsr_context);
		} else if (fsr_desc.backendInterface.fpDestroyBackendContext) {
			// A context that failed to be made may have got as far as the backend's buffers.
			fsr_desc.backendInterface.fpDestroyBackendContext(&fsr_desc.backendInterface, 0);
		}
	}
};

struct FSR3Effect::Impl {
	struct {
		Fsr3PrepareInputsPassShaderRD prepare_inputs;
		Fsr3LumaPyramidPassShaderRD luma_pyramid;
		Fsr3ShadingChangePyramidPassShaderRD shading_change_pyramid;
		Fsr3ShadingChangePassShaderRD shading_change;
		Fsr3PrepareReactivityPassShaderRD prepare_reactivity;
		Fsr3LumaInstabilityPassShaderRD luma_instability;
		Fsr3AccumulatePassShaderRD accumulate;
		Fsr3RcasPassShaderRD rcas;
		Fsr3DebugViewPassShaderRD debug_view;
		Fsr3AutogenReactivePassShaderRD autogen_reactive;
	} shaders;

	FSR3Device device;
};

} // namespace RendererRD

// ---------------------------------------------------------------------------------------------------------------------
// The SDK's backend interface on top of RenderingDevice.

static RD::DataFormat ffx_format_to_rd(FfxSurfaceFormat p_format) {
	switch (p_format) {
		case FFX_SURFACE_FORMAT_R32G32B32A32_TYPELESS:
		case FFX_SURFACE_FORMAT_R32G32B32A32_FLOAT:
			return RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
		case FFX_SURFACE_FORMAT_R16G16B16A16_FLOAT:
			return RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
		case FFX_SURFACE_FORMAT_R32G32_FLOAT:
			return RD::DATA_FORMAT_R32G32_SFLOAT;
		case FFX_SURFACE_FORMAT_R32_UINT:
			return RD::DATA_FORMAT_R32_UINT;
		case FFX_SURFACE_FORMAT_R8G8B8A8_TYPELESS:
		case FFX_SURFACE_FORMAT_R8G8B8A8_UNORM:
			return RD::DATA_FORMAT_R8G8B8A8_UNORM;
		case FFX_SURFACE_FORMAT_R11G11B10_FLOAT:
			return RD::DATA_FORMAT_B10G11R11_UFLOAT_PACK32;
		case FFX_SURFACE_FORMAT_R16G16_FLOAT:
			return RD::DATA_FORMAT_R16G16_SFLOAT;
		case FFX_SURFACE_FORMAT_R16G16_UINT:
			return RD::DATA_FORMAT_R16G16_UINT;
		case FFX_SURFACE_FORMAT_R16G16_SINT:
			return RD::DATA_FORMAT_R16G16_SINT;
		case FFX_SURFACE_FORMAT_R8G8_UINT:
			return RD::DATA_FORMAT_R8G8_UINT;
		case FFX_SURFACE_FORMAT_B8G8R8A8_TYPELESS:
		case FFX_SURFACE_FORMAT_B8G8R8A8_UNORM:
			return RD::DATA_FORMAT_B8G8R8A8_UNORM;
		case FFX_SURFACE_FORMAT_R16_FLOAT:
			return RD::DATA_FORMAT_R16_SFLOAT;
		case FFX_SURFACE_FORMAT_R16_UINT:
			return RD::DATA_FORMAT_R16_UINT;
		case FFX_SURFACE_FORMAT_R16_UNORM:
			return RD::DATA_FORMAT_R16_UNORM;
		case FFX_SURFACE_FORMAT_R16_SNORM:
			return RD::DATA_FORMAT_R16_SNORM;
		case FFX_SURFACE_FORMAT_R8_UNORM:
			return RD::DATA_FORMAT_R8_UNORM;
		case FFX_SURFACE_FORMAT_R8_UINT:
			return RD::DATA_FORMAT_R8_UINT;
		case FFX_SURFACE_FORMAT_R8G8_UNORM:
			return RD::DATA_FORMAT_R8G8_UNORM;
		case FFX_SURFACE_FORMAT_R32_FLOAT:
			return RD::DATA_FORMAT_R32_SFLOAT;
		default:
			return RD::DATA_FORMAT_MAX;
	}
}

static FfxSurfaceFormat rd_format_to_ffx(RD::DataFormat p_format) {
	switch (p_format) {
		case RD::DATA_FORMAT_R32G32B32A32_SFLOAT:
			return FFX_SURFACE_FORMAT_R32G32B32A32_FLOAT;
		case RD::DATA_FORMAT_R16G16B16A16_SFLOAT:
			return FFX_SURFACE_FORMAT_R16G16B16A16_FLOAT;
		case RD::DATA_FORMAT_R32G32_SFLOAT:
			return FFX_SURFACE_FORMAT_R32G32_FLOAT;
		case RD::DATA_FORMAT_R32_UINT:
			return FFX_SURFACE_FORMAT_R32_UINT;
		case RD::DATA_FORMAT_R8G8B8A8_UNORM:
			return FFX_SURFACE_FORMAT_R8G8B8A8_UNORM;
		case RD::DATA_FORMAT_B10G11R11_UFLOAT_PACK32:
			return FFX_SURFACE_FORMAT_R11G11B10_FLOAT;
		case RD::DATA_FORMAT_R16G16_SFLOAT:
			return FFX_SURFACE_FORMAT_R16G16_FLOAT;
		case RD::DATA_FORMAT_R16G16_UINT:
			return FFX_SURFACE_FORMAT_R16G16_UINT;
		case RD::DATA_FORMAT_R16G16_SINT:
			return FFX_SURFACE_FORMAT_R16G16_SINT;
		case RD::DATA_FORMAT_R8G8_UINT:
			return FFX_SURFACE_FORMAT_R8G8_UINT;
		case RD::DATA_FORMAT_B8G8R8A8_UNORM:
			return FFX_SURFACE_FORMAT_B8G8R8A8_UNORM;
		case RD::DATA_FORMAT_R16_SFLOAT:
			return FFX_SURFACE_FORMAT_R16_FLOAT;
		case RD::DATA_FORMAT_R16_UINT:
			return FFX_SURFACE_FORMAT_R16_UINT;
		case RD::DATA_FORMAT_R16_UNORM:
			return FFX_SURFACE_FORMAT_R16_UNORM;
		case RD::DATA_FORMAT_R16_SNORM:
			return FFX_SURFACE_FORMAT_R16_SNORM;
		case RD::DATA_FORMAT_R8_UNORM:
			return FFX_SURFACE_FORMAT_R8_UNORM;
		case RD::DATA_FORMAT_R8_UINT:
			return FFX_SURFACE_FORMAT_R8_UINT;
		case RD::DATA_FORMAT_R8G8_UNORM:
			return FFX_SURFACE_FORMAT_R8G8_UNORM;
		case RD::DATA_FORMAT_R32_SFLOAT:
			return FFX_SURFACE_FORMAT_R32_FLOAT;
		default:
			return FFX_SURFACE_FORMAT_UNKNOWN;
	}
}

static RD::TextureType ffx_type_to_rd(FfxResourceType p_type) {
	switch (p_type) {
		case FFX_RESOURCE_TYPE_TEXTURE1D:
			return RD::TEXTURE_TYPE_1D;
		case FFX_RESOURCE_TYPE_TEXTURE3D:
			return RD::TEXTURE_TYPE_3D;
		default:
			return RD::TEXTURE_TYPE_2D;
	}
}

static FfxResourceType rd_type_to_ffx(RD::TextureType p_type) {
	switch (p_type) {
		case RD::TEXTURE_TYPE_1D:
			return FFX_RESOURCE_TYPE_TEXTURE1D;
		case RD::TEXTURE_TYPE_3D:
			return FFX_RESOURCE_TYPE_TEXTURE3D;
		default:
			return FFX_RESOURCE_TYPE_TEXTURE2D;
	}
}

static uint32_t ffx_usage_to_rd(uint32_t p_flags, RD::DataFormat p_format) {
	uint32_t ret = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_UPDATE_BIT;
	if (p_flags & FFX_RESOURCE_USAGE_RENDERTARGET) {
		ret |= RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;
	}
	if (p_flags & FFX_RESOURCE_USAGE_UAV) {
		ret |= RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;
		if (p_format == RD::DATA_FORMAT_R32_UINT) {
			// The luminance pyramid's counter and the reconstructed previous depth are updated with image atomics.
			ret |= RD::TEXTURE_USAGE_STORAGE_ATOMIC_BIT;
		}
	}
	return ret;
}

static FSR3Scratch &scratch_of(FfxInterface *p_interface) {
	return *reinterpret_cast<FSR3Scratch *>(p_interface->scratchBuffer);
}

static FfxVersionNumber get_sdk_version_rd(FfxInterface *p_interface) {
	return FFX_SDK_MAKE_VERSION(FFX_SDK_VERSION_MAJOR, FFX_SDK_VERSION_MINOR, FFX_SDK_VERSION_PATCH);
}

static FfxErrorCode create_backend_context_rd(FfxInterface *p_interface, FfxEffect p_effect, FfxEffectBindlessConfig *p_bindless_config, FfxUInt32 *p_effect_context_id) {
	FSR3Scratch &scratch = scratch_of(p_interface);
	scratch.device = reinterpret_cast<FSR3Device *>(p_interface->device);
	scratch.staging = (uint8_t *)memalloc(FSR3_STAGING_SIZE);
	ERR_FAIL_NULL_V(scratch.staging, FFX_ERROR_OUT_OF_MEMORY);
	scratch.staging_base = 0;

	if (p_effect_context_id) {
		*p_effect_context_id = 0;
	}
	return FFX_OK;
}

static FfxErrorCode get_device_capabilities_rd(FfxInterface *p_interface, FfxDeviceCapabilities *p_out) {
	*p_out = {};
	p_out->maximumSupportedShaderModel = FFX_SHADER_MODEL_6_7;
	// Selects the reference Lanczos instead of the lookup table, and no forced wave size.
	p_out->waveLaneCountMin = 32;
	p_out->waveLaneCountMax = 32;
	// The 16 bit permutation of the SDK's shaders is not built: it needs the 16 bit arithmetic extensions in every pass.
	p_out->fp16Supported = false;
	p_out->raytracingSupported = false;
	return FFX_OK;
}

static FfxErrorCode destroy_backend_context_rd(FfxInterface *p_interface, FfxUInt32 p_effect_context_id) {
	FSR3Scratch &scratch = scratch_of(p_interface);
	if (scratch.staging) {
		memfree(scratch.staging);
		scratch.staging = nullptr;
	}
	// The uniform sets were made by UniformSetCacheRD, which frees them with the buffers they use.
	for (FSR3DispatchSlot &slot : scratch.dispatch_slots) {
		for (RID &buffer : slot.constant_buffers) {
			if (buffer.is_valid()) {
				RD::get_singleton()->free_rid(buffer);
				buffer = RID();
			}
		}
	}
	scratch.dispatch_slots.clear();
	scratch.gpu_jobs.clear();
	scratch.gpu_job_count = 0;
	// The mip slices and the textures of the SDK's own resources are freed one by one by destroy_resource_rd().
	return FFX_OK;
}

static FfxErrorCode create_resource_rd(FfxInterface *p_interface, const FfxCreateResourceDescription *p_desc, FfxUInt32 p_effect_context_id, FfxResourceInternal *p_out) {
	ERR_FAIL_COND_V(p_desc->heapType != FFX_HEAP_TYPE_DEFAULT, FFX_ERROR_INVALID_ARGUMENT);

	RD *rd = RD::get_singleton();
	FSR3Scratch &scratch = scratch_of(p_interface);
	FfxResourceDescription res_desc = p_desc->resourceDescription;

	if (res_desc.type == FFX_RESOURCE_TYPE_BUFFER) {
		// A structured buffer (frame interpolation's counters): `size` bytes, `stride` per element.
		Vector<uint8_t> initial_bytes;
		if (p_desc->initData.type == FFX_RESOURCE_INIT_DATA_TYPE_BUFFER) {
			initial_bytes.resize(p_desc->initData.size);
			memcpy(initial_bytes.ptrw(), p_desc->initData.buffer, p_desc->initData.size);
		} else {
			// Zeroed, which is what the counters start from.
			initial_bytes.resize(res_desc.size);
			memset(initial_bytes.ptrw(), 0, res_desc.size);
		}
		RID buffer = rd->storage_buffer_create(res_desc.size, initial_bytes);
		ERR_FAIL_COND_V(buffer.is_null(), FFX_ERROR_BACKEND_API_ERROR);
		rd->set_resource_name(buffer, String(p_desc->name));
		res_desc.mipCount = 1;
		p_out->internalIndex = scratch.resources.add(buffer, false, res_desc);
		return FFX_OK;
	}

	ERR_FAIL_COND_V(res_desc.type != FFX_RESOURCE_TYPE_TEXTURE1D && res_desc.type != FFX_RESOURCE_TYPE_TEXTURE2D && res_desc.type != FFX_RESOURCE_TYPE_TEXTURE3D, FFX_ERROR_INVALID_ARGUMENT);

	if (res_desc.mipCount == 0) {
		// The full chain: derived from the dimensions.
		res_desc.mipCount = uint32_t(1 + std::floor(std::log2(MAX(MAX(res_desc.width, res_desc.height), res_desc.depth))));
	}

	Vector<PackedByteArray> initial_data;
	if (p_desc->initData.type != FFX_RESOURCE_INIT_DATA_TYPE_UNINITIALIZED) {
		PackedByteArray bytes;
		bytes.resize(p_desc->initData.size);
		switch (p_desc->initData.type) {
			case FFX_RESOURCE_INIT_DATA_TYPE_BUFFER:
				memcpy(bytes.ptrw(), p_desc->initData.buffer, p_desc->initData.size);
				break;
			case FFX_RESOURCE_INIT_DATA_TYPE_VALUE:
				memcpy(bytes.ptrw(), &p_desc->initData.value, p_desc->initData.size);
				break;
			default:
				ERR_PRINT("FSR 3: invalid initial data type.");
				break;
		}
		initial_data.push_back(bytes);
	}

	RD::TextureFormat texture_format;
	texture_format.texture_type = ffx_type_to_rd(res_desc.type);
	texture_format.format = ffx_format_to_rd(res_desc.format);
	ERR_FAIL_COND_V(texture_format.format == RD::DATA_FORMAT_MAX, FFX_ERROR_INVALID_ARGUMENT);
	texture_format.usage_bits = ffx_usage_to_rd(res_desc.usage, texture_format.format);
	texture_format.width = res_desc.width;
	texture_format.height = res_desc.height;
	texture_format.depth = res_desc.depth;
	texture_format.mipmaps = res_desc.mipCount;
	// The history survives from one frame to the next: nothing here may be discarded.
	texture_format.is_discardable = false;

	RID texture = rd->texture_create(texture_format, RD::TextureView(), initial_data);
	ERR_FAIL_COND_V(texture.is_null(), FFX_ERROR_BACKEND_API_ERROR);
	rd->set_resource_name(texture, String(p_desc->name));
	p_out->internalIndex = scratch.resources.add(texture, false, res_desc);
	return FFX_OK;
}

static FfxErrorCode register_resource_rd(FfxInterface *p_interface, const FfxResource *p_in, FfxUInt32 p_effect_context_id, FfxResourceInternal *p_out) {
	if (p_in->resource == nullptr) {
		// A null resource: the SDK substitutes its own defaults.
		p_out->internalIndex = -1;
		return FFX_OK;
	}
	FSR3Scratch &scratch = scratch_of(p_interface);
	const RID &rid = *reinterpret_cast<const RID *>(p_in->resource);
	ERR_FAIL_COND_V(rid.is_null(), FFX_ERROR_INVALID_ARGUMENT);
	p_out->internalIndex = scratch.resources.add(rid, true, p_in->description);
	return FFX_OK;
}

static FfxErrorCode unregister_resources_rd(FfxInterface *p_interface, FfxCommandList p_command_list, FfxUInt32 p_effect_context_id) {
	FSR3Scratch &scratch = scratch_of(p_interface);
	LocalVector<uint32_t> dynamic_copy(scratch.resources.dynamic_list);
	for (uint32_t i : dynamic_copy) {
		scratch.resources.remove(i);
	}
	return FFX_OK;
}

static FfxResourceDescription get_resource_description_rd(FfxInterface *p_interface, FfxResourceInternal p_resource) {
	if (p_resource.internalIndex != -1) {
		return scratch_of(p_interface).resources.descriptions[p_resource.internalIndex].description;
	}
	return {};
}

static FfxErrorCode destroy_resource_rd(FfxInterface *p_interface, FfxResourceInternal p_resource, FfxUInt32 p_effect_context_id) {
	if (p_resource.internalIndex != -1) {
		FSR3Scratch &scratch = scratch_of(p_interface);
		if (scratch.resources.rids[p_resource.internalIndex].is_valid()) {
			// A slice is a shared texture: free it before the texture it views.
			for (const RID &slice : scratch.resources.mip_slice_rids[p_resource.internalIndex]) {
				if (slice.is_valid()) {
					RD::get_singleton()->free_rid(slice);
				}
			}
			RD::get_singleton()->free_rid(scratch.resources.rids[p_resource.internalIndex]);
			scratch.resources.remove(p_resource.internalIndex);
		}
	}
	return FFX_OK;
}

static FfxErrorCode create_pipeline_rd(FfxInterface *p_interface, FfxEffect p_effect, FfxPass p_pass, uint32_t p_permutation_options, const FfxPipelineDescription *p_description, FfxUInt32 p_effect_context_id, FfxPipelineState *p_out) {
	FSR3Scratch &scratch = scratch_of(p_interface);
	FSR3Device &device = *scratch.device;
	FSR3Pass *table = device.passes;
	uint32_t pass_count = FFX_FSR3UPSCALER_PASS_COUNT;
	if (p_effect == FFX_EFFECT_FRAMEINTERPOLATION) {
		table = device.frame_interpolation_passes;
		pass_count = FFX_FRAMEINTERPOLATION_PASS_COUNT;
	} else if (p_effect == FFX_EFFECT_OPTICALFLOW) {
		table = device.optical_flow_passes;
		pass_count = FFX_OPTICALFLOW_PASS_COUNT;
	}
	ERR_FAIL_COND_V(uint32_t(p_pass) >= pass_count, FFX_ERROR_INVALID_ARGUMENT);
	FSR3Pass &pass = table[p_pass];
	if (pass.shader == nullptr) {
		// The deprecated automatic transparency pass: not part of this build.
		return FFX_ERROR_INVALID_ARGUMENT;
	}

	// Accumulation's sharpening permutation is its own shader variant; the others have one.
	uint32_t variant = pass.shader_variant;
	if (p_effect == FFX_EFFECT_FSR3UPSCALER && p_pass == FFX_FSR3UPSCALER_PASS_ACCUMULATE_SHARPEN) {
		variant = pass.shader_variant + 1;
	}

	// The pipeline belongs to the device, not to a context: a second context (a resize, a new viewport) reuses it. The
	// SDK takes the pointers to carry the shader and the pipeline back to the job, so they live in the pass.
	if (pass.pipeline_rid.is_null()) {
		RID shader_rid = pass.shader->version_get_shader(pass.shader_version, variant);
		ERR_FAIL_COND_V_MSG(shader_rid.is_null(), FFX_ERROR_BACKEND_API_ERROR, "FSR 3: a pass failed to compile.");
		RID pipeline_rid = RD::get_singleton()->compute_pipeline_create(shader_rid);
		ERR_FAIL_COND_V(pipeline_rid.is_null(), FFX_ERROR_BACKEND_API_ERROR);
		pass.shader_rid = shader_rid;
		pass.pipeline_rid = pipeline_rid;
	}

	memcpy(p_out->name, p_description->name, sizeof(p_out->name));
	p_out->pipeline = reinterpret_cast<FfxPipeline>(&pass.pipeline_rid);
	p_out->rootSignature = reinterpret_cast<FfxRootSignature>(&pass.shader_rid);

	p_out->srvBufferCount = pass.sampled_buffer_bindings.size();
	ERR_FAIL_COND_V(p_out->srvBufferCount > FFX_MAX_NUM_SRVS, FFX_ERROR_OUT_OF_RANGE);
	for (uint32_t i = 0; i < p_out->srvBufferCount; i++) {
		p_out->srvBufferBindings[i] = pass.sampled_buffer_bindings[i].binding;
	}
	p_out->srvTextureCount = pass.sampled_bindings.size();
	ERR_FAIL_COND_V(p_out->srvTextureCount > FFX_MAX_NUM_SRVS, FFX_ERROR_OUT_OF_RANGE);
	for (uint32_t i = 0; i < p_out->srvTextureCount; i++) {
		p_out->srvTextureBindings[i] = pass.sampled_bindings[i].binding;
	}

	p_out->uavBufferCount = pass.storage_buffer_bindings.size();
	ERR_FAIL_COND_V(p_out->uavBufferCount > FFX_MAX_NUM_UAVS, FFX_ERROR_OUT_OF_RANGE);
	for (uint32_t i = 0; i < p_out->uavBufferCount; i++) {
		p_out->uavBufferBindings[i] = pass.storage_buffer_bindings[i].binding;
	}
	p_out->uavTextureCount = pass.storage_bindings.size();
	ERR_FAIL_COND_V(p_out->uavTextureCount > FFX_MAX_NUM_UAVS, FFX_ERROR_OUT_OF_RANGE);
	for (uint32_t i = 0; i < p_out->uavTextureCount; i++) {
		p_out->uavTextureBindings[i] = pass.storage_bindings[i].binding;
	}

	p_out->constCount = pass.uniform_bindings.size();
	ERR_FAIL_COND_V(p_out->constCount > FFX_MAX_NUM_CONST_BUFFERS, FFX_ERROR_OUT_OF_RANGE);
	for (uint32_t i = 0; i < p_out->constCount; i++) {
		p_out->constantBufferBindings[i] = pass.uniform_bindings[i].binding;
	}

	return FFX_OK;
}

static FfxErrorCode destroy_pipeline_rd(FfxInterface *p_interface, FfxPipelineState *p_pipeline, FfxUInt32 p_effect_context_id) {
	// The pipelines belong to the effect and are freed with it.
	return FFX_OK;
}

static FfxErrorCode schedule_gpu_job_rd(FfxInterface *p_interface, const FfxGpuJobDescription *p_job) {
	ERR_FAIL_NULL_V(p_job, FFX_ERROR_INVALID_ARGUMENT);
	if (p_job->jobType == FFX_GPU_JOB_BARRIER || p_job->jobType == FFX_GPU_JOB_DISCARD) {
		// RD tracks the hazards of the compute lists itself, and has no use for the SDK's aliasing hints.
		return FFX_OK;
	}

	FSR3Scratch &scratch = scratch_of(p_interface);
	if (scratch.gpu_job_count == scratch.gpu_jobs.size()) {
		scratch.gpu_jobs.resize(scratch.gpu_job_count + 1);
	}
	FSR3Job &job = scratch.gpu_jobs[scratch.gpu_job_count++];
	job.type = p_job->jobType;
	job.valid = true;
	job.binding_count = 0;
	job.constant_count = 0;

	switch (p_job->jobType) {
		case FFX_GPU_JOB_CLEAR_FLOAT: {
			const FfxClearFloatJobDescription &clear = p_job->clearJobDescriptor;
			memcpy(job.clear_color, clear.color, sizeof(job.clear_color));
			job.resource_a = clear.target.internalIndex;
		} break;
		case FFX_GPU_JOB_COPY: {
			job.resource_a = p_job->copyJobDescriptor.src.internalIndex;
			job.resource_b = p_job->copyJobDescriptor.dst.internalIndex;
		} break;
		case FFX_GPU_JOB_COMPUTE: {
			const FfxComputeJobDescription &compute = p_job->computeJobDescriptor;
			const FfxPipelineState &pipeline = compute.pipeline;
			job.shader = reinterpret_cast<const RID *>(pipeline.rootSignature);
			job.pipeline = reinterpret_cast<const RID *>(pipeline.pipeline);
			memcpy(job.dimensions, compute.dimensions, sizeof(job.dimensions));

			const uint32_t binding_count = pipeline.srvTextureCount + pipeline.uavTextureCount + pipeline.srvBufferCount + pipeline.uavBufferCount;
			if (binding_count > FSR3_MAX_JOB_BINDINGS || pipeline.constCount > FFX_MAX_NUM_CONST_BUFFERS) {
				ERR_PRINT(vformat("FSR 3: pass %s binds more resources than the backend holds.", String(pipeline.name)));
				job.valid = false;
				return FFX_ERROR_OUT_OF_RANGE;
			}
			auto add = [&](FSR3Job::BindingKind p_kind, const FfxResourceBinding &p_binding, int32_t p_resource, uint32_t p_mip) {
				if (p_resource < 0) {
					ERR_PRINT(vformat("FSR 3: pass %s has nothing bound at its binding %d.", String(pipeline.name), p_binding.slotIndex));
					job.valid = false;
				}
				FSR3Job::Binding &b = job.bindings[job.binding_count++];
				b.kind = p_kind;
				b.slot = p_binding.slotIndex;
				b.resource = p_resource;
				b.mip = p_mip;
			};
			for (uint32_t i = 0; i < pipeline.srvTextureCount; i++) {
				add(FSR3Job::BINDING_TEXTURE, pipeline.srvTextureBindings[i], compute.srvTextures[i].resource.internalIndex, 0);
			}
			for (uint32_t i = 0; i < pipeline.uavTextureCount; i++) {
				add(FSR3Job::BINDING_IMAGE, pipeline.uavTextureBindings[i], compute.uavTextures[i].resource.internalIndex, compute.uavTextures[i].mip);
			}
			for (uint32_t i = 0; i < pipeline.srvBufferCount; i++) {
				add(FSR3Job::BINDING_BUFFER, pipeline.srvBufferBindings[i], compute.srvBuffers[i].resource.internalIndex, 0);
			}
			for (uint32_t i = 0; i < pipeline.uavBufferCount; i++) {
				add(FSR3Job::BINDING_BUFFER, pipeline.uavBufferBindings[i], compute.uavBuffers[i].resource.internalIndex, 0);
			}
			job.constant_count = pipeline.constCount;
			for (uint32_t i = 0; i < pipeline.constCount; i++) {
				job.constant_slots[i] = pipeline.constantBufferBindings[i].slotIndex;
				job.constants[i] = compute.cbs[i];
			}
			if (!job.valid) {
				return FFX_ERROR_INVALID_ARGUMENT;
			}
		} break;
		default: {
			job.valid = false;
			return FFX_ERROR_INVALID_ARGUMENT;
		}
	}
	return FFX_OK;
}

static FfxErrorCode execute_clear_rd(FSR3Scratch &p_scratch, const FSR3Job &p_job) {
	ERR_FAIL_COND_V(p_job.resource_a < 0, FFX_ERROR_INVALID_ARGUMENT);
	RID resource = p_scratch.resources.rids[p_job.resource_a];
	const FfxResourceDescription &desc = p_scratch.resources.descriptions[p_job.resource_a].description;
	RD::get_singleton()->texture_clear(resource, Color(p_job.clear_color[0], p_job.clear_color[1], p_job.clear_color[2], p_job.clear_color[3]), 0, desc.mipCount, 0, 1);
	return FFX_OK;
}

static FfxErrorCode execute_copy_rd(FSR3Scratch &p_scratch, const FSR3Job &p_job) {
	ERR_FAIL_COND_V(p_job.resource_a < 0 || p_job.resource_b < 0, FFX_ERROR_INVALID_ARGUMENT);
	RID src = p_scratch.resources.rids[p_job.resource_a];
	RID dst = p_scratch.resources.rids[p_job.resource_b];
	const FfxResourceDescription &src_desc = p_scratch.resources.descriptions[p_job.resource_a].description;
	for (uint32_t mip = 0; mip < src_desc.mipCount; mip++) {
		RD::get_singleton()->texture_copy(src, dst, Vector3(0, 0, 0), Vector3(0, 0, 0), Vector3(MAX(src_desc.width >> mip, 1u), MAX(src_desc.height >> mip, 1u), src_desc.depth), mip, mip, 0, 0);
	}
	return FFX_OK;
}

// The RID a binding reads: the resource, or for one mip of an image with several, a view of that mip.
static RID binding_rid(FSR3Scratch &p_scratch, const FSR3Job::Binding &p_binding) {
	const RID rid = p_scratch.resources.rids[p_binding.resource];
	if (p_binding.kind != FSR3Job::BINDING_IMAGE) {
		return rid;
	}
	const uint32_t mip_count = p_scratch.resources.descriptions[p_binding.resource].description.mipCount;
	if (mip_count <= 1) {
		return rid;
	}
	LocalVector<RID> &slices = p_scratch.resources.mip_slice_rids[p_binding.resource];
	if (slices.is_empty()) {
		slices.resize(mip_count);
	}
	// Frame interpolation's inpainting pyramid binds 13 mips whatever the chain's length; the downsampler writes only as
	// many as the image has, so the ones past its end alias its last.
	const uint32_t mip = MIN(p_binding.mip, slices.size() - 1);
	if (slices[mip].is_null()) {
		slices[mip] = RD::get_singleton()->texture_create_shared_from_slice(RD::TextureView(), rid, 0, mip);
	}
	return slices[mip];
}

static FfxErrorCode execute_compute_rd(FSR3Scratch &p_scratch, const FSR3Job &p_job) {
	RD *rd = RD::get_singleton();
	ERR_FAIL_COND_V(p_job.shader == nullptr || p_job.pipeline == nullptr, FFX_ERROR_INVALID_ARGUMENT);
	const RID shader_rid = *p_job.shader;
	const RID pipeline_rid = *p_job.pipeline;
	ERR_FAIL_COND_V(shader_rid.is_null() || pipeline_rid.is_null(), FFX_ERROR_INVALID_ARGUMENT);

	// The n-th dispatch of this frame, counted per context and component.
	const uint64_t frame = rd->get_frames_drawn();
	if (p_scratch.dispatch_frame != frame) {
		p_scratch.dispatch_frame = frame;
		p_scratch.dispatch_index = 0;
	}
	const uint32_t index = p_scratch.dispatch_index++;
	if (index >= p_scratch.dispatch_slots.size()) {
		p_scratch.dispatch_slots.resize(index + 1);
	}
	FSR3DispatchSlot &slot = p_scratch.dispatch_slots[index];

	// The constants: each block in this dispatch's own buffer, uploaded only when it changed.
	for (uint32_t i = 0; i < p_job.constant_count; i++) {
		const FfxConstantBuffer &cb = p_job.constants[i];
		const uint32_t size = cb.num32BitEntries * sizeof(uint32_t);
		ERR_FAIL_COND_V(size > FFX_BUFFER_SIZE, FFX_ERROR_OUT_OF_RANGE);
		if (slot.constant_buffers[i].is_null()) {
			slot.constant_buffers[i] = rd->uniform_buffer_create(FFX_BUFFER_SIZE);
			ERR_FAIL_COND_V(slot.constant_buffers[i].is_null(), FFX_ERROR_BACKEND_API_ERROR);
			slot.constant_shadow[i].clear();
		}
		LocalVector<uint32_t> &shadow = slot.constant_shadow[i];
		if (shadow.size() != cb.num32BitEntries || memcmp(shadow.ptr(), cb.data, size) != 0) {
			rd->buffer_update(slot.constant_buffers[i], 0, size, cb.data);
			shadow.resize(cb.num32BitEntries);
			memcpy(shadow.ptr(), cb.data, size);
		}
	}

	// The set: last frame's when the same shader reads the same resources.
	uint64_t key[FSR3_MAX_JOB_BINDINGS];
	for (uint32_t i = 0; i < p_job.binding_count; i++) {
		const RID rid = binding_rid(p_scratch, p_job.bindings[i]);
		ERR_FAIL_COND_V(rid.is_null(), FFX_ERROR_BACKEND_API_ERROR);
		key[i] = rid.get_id();
	}
	const bool same = slot.uniform_set.is_valid() && slot.shader == shader_rid && slot.key_size == p_job.binding_count && memcmp(slot.key, key, p_job.binding_count * sizeof(uint64_t)) == 0 && rd->uniform_set_is_valid(slot.uniform_set);
	if (!same) {
		UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
		ERR_FAIL_NULL_V(uniform_set_cache, FFX_ERROR_BACKEND_API_ERROR);
		thread_local LocalVector<RD::Uniform> uniforms;
		uniforms.clear();
		for (uint32_t i = 0; i < p_job.binding_count; i++) {
			const FSR3Job::Binding &b = p_job.bindings[i];
			const RID rid = RID::from_uint64(key[i]);
			switch (b.kind) {
				case FSR3Job::BINDING_TEXTURE: {
					uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, b.slot, rid));
				} break;
				case FSR3Job::BINDING_IMAGE: {
					uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, b.slot, rid));
				} break;
				case FSR3Job::BINDING_BUFFER: {
					uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, b.slot, rid));
				} break;
			}
		}
		for (uint32_t i = 0; i < p_job.constant_count; i++) {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, p_job.constant_slots[i], slot.constant_buffers[i]));
		}
		// The samplers sit at 100 and 101 in the vendored shaders (the SDK's 1000 and 1001).
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER, 100, p_scratch.device->point_clamp_sampler));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER, 101, p_scratch.device->linear_clamp_sampler));

		slot.uniform_set = uniform_set_cache->get_cache_vec(shader_rid, 0, uniforms);
		ERR_FAIL_COND_V(slot.uniform_set.is_null(), FFX_ERROR_BACKEND_API_ERROR);
		slot.shader = shader_rid;
		slot.key_size = p_job.binding_count;
		memcpy(slot.key, key, p_job.binding_count * sizeof(uint64_t));
	}

	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, pipeline_rid);
	rd->compute_list_bind_uniform_set(compute_list, slot.uniform_set, 0);
	rd->compute_list_dispatch(compute_list, p_job.dimensions[0], p_job.dimensions[1], p_job.dimensions[2]);
	rd->compute_list_end();

	return FFX_OK;
}

static FfxErrorCode execute_gpu_jobs_rd(FfxInterface *p_interface, FfxCommandList p_command_list, FfxUInt32 p_effect_context_id) {
	FSR3Scratch &scratch = scratch_of(p_interface);
	FfxErrorCode error_code = FFX_OK;
	for (uint32_t i = 0; i < scratch.gpu_job_count; i++) {
		const FSR3Job &job = scratch.gpu_jobs[i];
		if (!job.valid) {
			// schedule_gpu_job_rd() said why.
			error_code = FFX_ERROR_INVALID_ARGUMENT;
			break;
		}
		switch (job.type) {
			case FFX_GPU_JOB_CLEAR_FLOAT: {
				error_code = execute_clear_rd(scratch, job);
			} break;
			case FFX_GPU_JOB_COPY: {
				error_code = execute_copy_rd(scratch, job);
			} break;
			case FFX_GPU_JOB_COMPUTE: {
				error_code = execute_compute_rd(scratch, job);
			} break;
			default: {
				error_code = FFX_ERROR_INVALID_ARGUMENT;
			} break;
		}
		if (error_code != FFX_OK) {
			break;
		}
	}
	scratch.gpu_job_count = 0;
	return error_code;
}

static FfxErrorCode stage_constant_buffer_data_rd(FfxInterface *p_interface, void *p_data, FfxUInt32 p_size, FfxConstantBuffer *p_constant_buffer) {
	ERR_FAIL_NULL_V(p_data, FFX_ERROR_INVALID_POINTER);
	ERR_FAIL_NULL_V(p_constant_buffer, FFX_ERROR_INVALID_POINTER);
	FSR3Scratch &scratch = scratch_of(p_interface);
	const size_t aligned = (size_t(p_size) + 255) & ~size_t(255);
	if (scratch.staging_base + aligned >= FSR3_STAGING_SIZE) {
		scratch.staging_base = 0;
	}
	uint8_t *dst = scratch.staging + scratch.staging_base;
	memcpy(dst, p_data, p_size);
	p_constant_buffer->data = (uint32_t *)dst;
	p_constant_buffer->num32BitEntries = p_size / sizeof(uint32_t);
	scratch.staging_base += aligned;
	return FFX_OK;
}

static FfxResource make_resource_rd(RID *p_rid, const wchar_t *p_name) {
	FfxResource res = {};
	if (p_rid->is_null()) {
		return res;
	}
	wcscpy_s(res.name, p_name);
	RD::TextureFormat texture_format = RD::get_singleton()->texture_get_format(*p_rid);
	res.description.type = rd_type_to_ffx(texture_format.texture_type);
	res.description.format = rd_format_to_ffx(texture_format.format);
	res.description.width = texture_format.width;
	res.description.height = texture_format.height;
	res.description.depth = texture_format.depth;
	res.description.mipCount = texture_format.mipmaps;
	res.description.flags = FFX_RESOURCE_FLAGS_NONE;
	res.resource = reinterpret_cast<void *>(p_rid);
	return res;
}

static void fsr3_message(FfxMsgType p_type, const wchar_t *p_message) {
#ifdef DEV_ENABLED
	if (p_type == FFX_MESSAGE_TYPE_ERROR) {
		ERR_PRINT(String(p_message));
	} else if (p_type == FFX_MESSAGE_TYPE_WARNING) {
		WARN_PRINT(String(p_message));
	}
#endif
}

static RID create_clamp_sampler(RD::SamplerFilter p_filter) {
	RD::SamplerState state;
	state.mag_filter = p_filter;
	state.min_filter = p_filter;
	state.repeat_u = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	state.repeat_v = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	state.repeat_w = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	state.min_lod = -1000.0f;
	state.max_lod = 1000.0f;
	state.anisotropy_max = 1.0;
	return RD::get_singleton()->sampler_create(state);
}

// ---------------------------------------------------------------------------------------------------------------------

FSR3Effect::FSR3Effect() {
	impl = memnew(Impl);
	FSR3Device &device = impl->device;

	// The options the SDK's own build compiles each pass with (CMakeCompileFSR3UpscalerShaders.txt), fixed to what Godot
	// feeds the upscaler: HDR colour at render resolution, reversed depth, motion vectors at render resolution built
	// from the unjittered cameras.
	const String general_defines =
			"\n#define FFX_GPU 1\n"
			"\n#define FFX_GLSL 1\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF 0\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF 0\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF 1\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF 0\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE 2\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE 0\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS 1\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT 1\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_JITTERED_MOTION_VECTORS 0\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH 1\n"
			"\n#define FFX_FSR3UPSCALER_OPTION_GODOT_REACTIVE_MASK_FROM_ALPHA 1\n";

	// Every variant sits in one group that needs 32 bit image atomics, so the WebGPU shader baker (which has none, and
	// has no use for these) never bakes them and no device without them compiles them.
	Vector<ShaderRD::VariantDefine> modes_single;
	modes_single.push_back(ShaderRD::VariantDefine(0, "", true));
	Vector<ShaderRD::VariantDefine> modes_accumulate;
	modes_accumulate.push_back(ShaderRD::VariantDefine(0, "\n#define FFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING 0\n", true));
	modes_accumulate.push_back(ShaderRD::VariantDefine(0, "\n#define FFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING 1\n", true));

	// The SDK finds a pass's bindings from the names of its shader's resources, and nothing here has reflection, so each
	// pass lists them by hand from the FSR3UPSCALER_BIND_* defines at the top of its GLSL file in thirdparty/amd-fsr3.
	// They must follow the SDK when it is updated; a mismatch shows up as a validation error.
	auto binding = [](uint32_t p_slot, const wchar_t *p_name) {
		FSR3Binding b;
		b.binding.slotIndex = p_slot;
		wcscpy_s(b.binding.name, p_name);
		return b;
	};
	auto setup = [&](FfxFsr3UpscalerPass p_pass, ShaderRD *p_shader, const Vector<ShaderRD::VariantDefine> &p_modes, Vector<FSR3Binding> p_srv, Vector<FSR3Binding> p_uav, Vector<FSR3Binding> p_cb) {
		FSR3Pass &pass = device.passes[p_pass];
		pass.shader = p_shader;
		pass.shader->initialize(p_modes, general_defines);
		pass.shader->set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_IMAGE_ATOMICS);
		pass.shader_version = pass.shader->version_create();
		pass.shader_variant = 0;
		pass.sampled_bindings = p_srv;
		pass.storage_bindings = p_uav;
		pass.uniform_bindings = p_cb;
	};

	setup(FFX_FSR3UPSCALER_PASS_PREPARE_INPUTS, &impl->shaders.prepare_inputs, modes_single,
			{ binding(0, L"r_input_motion_vectors"), binding(1, L"r_input_depth"), binding(2, L"r_input_color_jittered") },
			{ binding(3, L"rw_dilated_motion_vectors"), binding(4, L"rw_dilated_depth"), binding(5, L"rw_reconstructed_previous_nearest_depth"), binding(6, L"rw_farthest_depth"), binding(7, L"rw_current_luma") },
			{ binding(8, L"cbFSR3Upscaler") });

	setup(FFX_FSR3UPSCALER_PASS_LUMA_PYRAMID, &impl->shaders.luma_pyramid, modes_single,
			{ binding(0, L"r_current_luma"), binding(1, L"r_farthest_depth") },
			{ binding(2, L"rw_spd_global_atomic"), binding(3, L"rw_frame_info"), binding(4, L"rw_spd_mip0"), binding(5, L"rw_spd_mip1"), binding(6, L"rw_spd_mip2"), binding(7, L"rw_spd_mip3"), binding(8, L"rw_spd_mip4"), binding(9, L"rw_spd_mip5"), binding(10, L"rw_farthest_depth_mip1") },
			{ binding(11, L"cbFSR3Upscaler"), binding(12, L"cbSPD") });

	setup(FFX_FSR3UPSCALER_PASS_SHADING_CHANGE_PYRAMID, &impl->shaders.shading_change_pyramid, modes_single,
			{ binding(0, L"r_current_luma"), binding(1, L"r_previous_luma"), binding(2, L"r_dilated_motion_vectors"), binding(3, L"r_input_exposure") },
			{ binding(4, L"rw_spd_global_atomic"), binding(5, L"rw_spd_mip0"), binding(6, L"rw_spd_mip1"), binding(7, L"rw_spd_mip2"), binding(8, L"rw_spd_mip3"), binding(9, L"rw_spd_mip4"), binding(10, L"rw_spd_mip5") },
			{ binding(11, L"cbFSR3Upscaler"), binding(12, L"cbSPD") });

	setup(FFX_FSR3UPSCALER_PASS_SHADING_CHANGE, &impl->shaders.shading_change, modes_single,
			{ binding(0, L"r_spd_mips") },
			{ binding(1, L"rw_shading_change") },
			{ binding(2, L"cbFSR3Upscaler") });

	setup(FFX_FSR3UPSCALER_PASS_PREPARE_REACTIVITY, &impl->shaders.prepare_reactivity, modes_single,
			{ binding(0, L"r_reconstructed_previous_nearest_depth"), binding(1, L"r_dilated_motion_vectors"), binding(2, L"r_dilated_depth"), binding(3, L"r_reactive_mask"), binding(4, L"r_transparency_and_composition_mask"), binding(5, L"r_accumulation"), binding(6, L"r_shading_change"), binding(7, L"r_current_luma"), binding(8, L"r_input_exposure") },
			{ binding(9, L"rw_dilated_reactive_masks"), binding(10, L"rw_new_locks"), binding(11, L"rw_accumulation") },
			{ binding(12, L"cbFSR3Upscaler") });

	setup(FFX_FSR3UPSCALER_PASS_LUMA_INSTABILITY, &impl->shaders.luma_instability, modes_single,
			{ binding(0, L"r_input_exposure"), binding(1, L"r_dilated_reactive_masks"), binding(2, L"r_dilated_motion_vectors"), binding(3, L"r_frame_info"), binding(4, L"r_luma_history"), binding(5, L"r_farthest_depth_mip1"), binding(6, L"r_current_luma") },
			{ binding(7, L"rw_luma_history"), binding(8, L"rw_luma_instability") },
			{ binding(9, L"cbFSR3Upscaler") });

	// The accumulation's two permutations are two variants of one shader: with and without the sharpening it hands to RCAS.
	setup(FFX_FSR3UPSCALER_PASS_ACCUMULATE, &impl->shaders.accumulate, modes_accumulate,
			{ binding(0, L"r_input_exposure"), binding(1, L"r_dilated_reactive_masks"), binding(2, L"r_dilated_motion_vectors"), binding(3, L"r_internal_upscaled_color"), binding(4, L"r_lanczos_lut"), binding(5, L"r_farthest_depth_mip1"), binding(6, L"r_current_luma"), binding(7, L"r_luma_instability"), binding(8, L"r_input_color_jittered") },
			{ binding(9, L"rw_internal_upscaled_color"), binding(10, L"rw_upscaled_output"), binding(11, L"rw_new_locks") },
			{ binding(12, L"cbFSR3Upscaler") });
	device.passes[FFX_FSR3UPSCALER_PASS_ACCUMULATE_SHARPEN] = device.passes[FFX_FSR3UPSCALER_PASS_ACCUMULATE];

	setup(FFX_FSR3UPSCALER_PASS_RCAS, &impl->shaders.rcas, modes_single,
			{ binding(0, L"r_input_exposure"), binding(1, L"r_rcas_input") },
			{ binding(2, L"rw_upscaled_output") },
			{ binding(3, L"cbFSR3Upscaler"), binding(4, L"cbRCAS") });

	setup(FFX_FSR3UPSCALER_PASS_DEBUG_VIEW, &impl->shaders.debug_view, modes_single,
			{ binding(0, L"r_dilated_reactive_masks"), binding(1, L"r_dilated_motion_vectors"), binding(2, L"r_dilated_depth"), binding(3, L"r_internal_upscaled_color"), binding(4, L"r_input_exposure") },
			{ binding(5, L"rw_upscaled_output") },
			{ binding(6, L"cbFSR3Upscaler") });

	// The SDK lists the shader's third storage image (the automatic composition mask) nowhere, so neither do we.
	setup(FFX_FSR3UPSCALER_PASS_GENERATE_REACTIVE, &impl->shaders.autogen_reactive, modes_single,
			{ binding(0, L"r_input_opaque_only"), binding(1, L"r_input_color_jittered") },
			{ binding(2, L"rw_output_autoreactive") },
			{ binding(4, L"cbFSR3Upscaler"), binding(5, L"cbGenerateReactive") });
	device.linear_clamp_sampler = create_clamp_sampler(RD::SAMPLER_FILTER_LINEAR);
	device.point_clamp_sampler = create_clamp_sampler(RD::SAMPLER_FILTER_NEAREST);
}

FSR3Effect::~FSR3Effect() {
	RD *rd = RD::get_singleton();
	FSR3Device &device = impl->device;
	rd->free_rid(device.point_clamp_sampler);
	rd->free_rid(device.linear_clamp_sampler);

	for (uint32_t i = 0; i < FFX_FSR3UPSCALER_PASS_COUNT; i++) {
		FSR3Pass &pass = device.passes[i];
		if (pass.shader == nullptr) {
			continue;
		}
		if (pass.pipeline_rid.is_valid()) {
			rd->free_rid(pass.pipeline_rid);
			pass.pipeline_rid = RID();
		}
	}
	// Every pipeline first: freeing a shader frees the pipelines made from it, and two passes share the accumulation's.
	for (uint32_t i = 0; i < FFX_FSR3UPSCALER_PASS_COUNT; i++) {
		FSR3Pass &pass = device.passes[i];
		// The sharpening accumulation is a copy of the accumulation's pass: one shader version, freed once.
		if (pass.shader != nullptr && i != FFX_FSR3UPSCALER_PASS_ACCUMULATE_SHARPEN && pass.shader_version.is_valid()) {
			pass.shader->version_free(pass.shader_version);
		}
	}
	memdelete(impl);
}

FSR3Context *FSR3Effect::create_context(Size2i p_max_render_size, Size2i p_display_size) {
	FSR3Context *context = memnew(FSR3Context);
	context->max_render_size = p_max_render_size;
	context->display_size = p_display_size;

	context->fsr_desc.flags = FFX_FSR3UPSCALER_ENABLE_HIGH_DYNAMIC_RANGE | FFX_FSR3UPSCALER_ENABLE_DEPTH_INVERTED;
	context->fsr_desc.maxRenderSize.width = p_max_render_size.x;
	context->fsr_desc.maxRenderSize.height = p_max_render_size.y;
	context->fsr_desc.maxUpscaleSize.width = p_display_size.x;
	context->fsr_desc.maxUpscaleSize.height = p_display_size.y;
	context->fsr_desc.fpMessage = fsr3_message;

	FfxInterface &functions = context->fsr_desc.backendInterface;
	functions.fpGetSDKVersion = get_sdk_version_rd;
	functions.fpCreateBackendContext = create_backend_context_rd;
	functions.fpGetDeviceCapabilities = get_device_capabilities_rd;
	functions.fpDestroyBackendContext = destroy_backend_context_rd;
	functions.fpCreateResource = create_resource_rd;
	functions.fpRegisterResource = register_resource_rd;
	functions.fpUnregisterResources = unregister_resources_rd;
	functions.fpGetResourceDescription = get_resource_description_rd;
	functions.fpDestroyResource = destroy_resource_rd;
	functions.fpCreatePipeline = create_pipeline_rd;
	functions.fpDestroyPipeline = destroy_pipeline_rd;
	functions.fpScheduleGpuJob = schedule_gpu_job_rd;
	functions.fpExecuteGpuJobs = execute_gpu_jobs_rd;
	functions.fpStageConstantBufferDataFunc = stage_constant_buffer_data_rd;
	functions.scratchBuffer = &context->scratch;
	functions.scratchBufferSize = sizeof(context->scratch);
	functions.device = &impl->device;
	FfxErrorCode result = ffxFsr3UpscalerContextCreate(&context->fsr_context, &context->fsr_desc);
	if (result != FFX_OK) {
		ERR_PRINT(vformat("FSR 3: the upscaler's context could not be created (error %d).", (int)result));
		memdelete(context);
		return nullptr;
	}
	context->created = true;

	FfxFsr3UpscalerSharedResourceDescriptions shared = {};
	ffxFsr3UpscalerGetSharedResourceDescriptions(&context->fsr_context, &shared);
	if (functions.fpCreateResource(&functions, &shared.reconstructedPrevNearestDepth, uint32_t(-1), &context->reconstructed_prev_nearest_depth) != FFX_OK ||
			functions.fpCreateResource(&functions, &shared.dilatedDepth, uint32_t(-1), &context->dilated_depth) != FFX_OK ||
			functions.fpCreateResource(&functions, &shared.dilatedMotionVectors, uint32_t(-1), &context->dilated_motion_vectors) != FFX_OK) {
		ERR_PRINT("FSR 3: the upscaler's shared resources could not be created.");
		memdelete(context);
		return nullptr;
	}
	return context;
}

void FSR3Effect::destroy_context(FSR3Context *p_context) {
	if (p_context) {
		memdelete(p_context);
	}
}

Size2i FSR3Effect::get_max_render_size(const FSR3Context *p_context) {
	return p_context->max_render_size;
}

Size2i FSR3Effect::get_display_size(const FSR3Context *p_context) {
	return p_context->display_size;
}

bool FSR3Effect::upscale(const Parameters &p_params) {
	FSR3Context *context = p_params.context;
	ERR_FAIL_NULL_V(context, false);
	FSR3Scratch &scratch = context->scratch;

	RID color = p_params.color;
	RID reactive = p_params.reactive;
	RID depth = p_params.depth;
	RID velocity = p_params.velocity;
	RID exposure = p_params.exposure;
	RID output = p_params.output;
	RID reconstructed_prev_nearest_depth = scratch.resources.rids[context->reconstructed_prev_nearest_depth.internalIndex];
	RID dilated_depth = scratch.resources.rids[context->dilated_depth.internalIndex];
	RID dilated_motion_vectors = scratch.resources.rids[context->dilated_motion_vectors.internalIndex];

	FfxFsr3UpscalerDispatchDescription dispatch = {};
	dispatch.commandList = nullptr;
	dispatch.color = make_resource_rd(&color, L"color");
	dispatch.depth = make_resource_rd(&depth, L"depth");
	dispatch.motionVectors = make_resource_rd(&velocity, L"velocity");
	dispatch.exposure = make_resource_rd(&exposure, L"exposure");
	dispatch.reactive = make_resource_rd(&reactive, L"reactive");
	dispatch.transparencyAndComposition = {};
	dispatch.dilatedDepth = make_resource_rd(&dilated_depth, L"dilated_depth");
	dispatch.dilatedMotionVectors = make_resource_rd(&dilated_motion_vectors, L"dilated_motion_vectors");
	dispatch.reconstructedPrevNearestDepth = make_resource_rd(&reconstructed_prev_nearest_depth, L"reconstructed_prev_nearest_depth");
	dispatch.output = make_resource_rd(&output, L"output");
	dispatch.jitterOffset.x = p_params.jitter.x;
	dispatch.jitterOffset.y = p_params.jitter.y;
	dispatch.motionVectorScale.x = float(p_params.internal_size.width);
	dispatch.motionVectorScale.y = float(p_params.internal_size.height);
	dispatch.renderSize.width = p_params.internal_size.width;
	dispatch.renderSize.height = p_params.internal_size.height;
	dispatch.upscaleSize.width = p_params.target_size.width;
	dispatch.upscaleSize.height = p_params.target_size.height;
	dispatch.enableSharpening = p_params.sharpness > 1e-6f;
	dispatch.sharpness = p_params.sharpness;
	dispatch.frameTimeDelta = p_params.delta_time * 1000.0f; // The SDK takes milliseconds.
	dispatch.preExposure = 1.0f;
	dispatch.reset = p_params.reset_accumulation;
	dispatch.cameraNear = p_params.z_near;
	dispatch.cameraFar = p_params.z_far;
	dispatch.cameraFovAngleVertical = p_params.fovy;
	dispatch.viewSpaceToMetersFactor = 1.0f;

	// Test switches, to prove the checks in webgpu_notes/TASKS.md section 2.87 can fail: GODOT_FSR3_TEST=nomotion zeroes
	// the motion vectors' scale, flipmotion reverses it, nojitter hands the upscaler no jitter. Never needed in use.
	static const String test_switch = OS::get_singleton()->get_environment("GODOT_FSR3_TEST");
	if (test_switch == "nomotion") {
		dispatch.motionVectorScale = { 0.0f, 0.0f };
	} else if (test_switch == "flipmotion") {
		dispatch.motionVectorScale = { -dispatch.motionVectorScale.x, -dispatch.motionVectorScale.y };
	} else if (test_switch == "nojitter") {
		dispatch.jitterOffset = { 0.0f, 0.0f };
	}
	// Two of FSR 3.1's tuning constants (ffx_fsr3upscaler.h, FfxFsr3UpscalerConfigureKey), from the project settings.
	// The reactiveness default is the SDK's own, the accumulation one is not (see rendering_server.cpp).
	float reactiveness_scale = GLOBAL_GET_CACHED(float, "rendering/scaling_3d/fsr3_reactiveness_scale");
	float accumulation_added = GLOBAL_GET_CACHED(float, "rendering/scaling_3d/fsr3_accumulation_added_per_frame");
	ffxFsr3UpscalerSetConstant(&context->fsr_context, FFX_FSR3UPSCALER_CONFIGURE_UPSCALE_KEY_FREACTIVENESSSCALE, &reactiveness_scale);
	ffxFsr3UpscalerSetConstant(&context->fsr_context, FFX_FSR3UPSCALER_CONFIGURE_UPSCALE_KEY_FACCUMULATIONADDEDPERFRAME, &accumulation_added);
	const FfxErrorCode result = ffxFsr3UpscalerContextDispatch(&context->fsr_context, &dispatch);
	ERR_FAIL_COND_V_MSG(result != FFX_OK, false, vformat("FSR 3: the dispatch failed (error %d).", (int)result));
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Frame interpolation and optical flow.

namespace RendererRD {

class FSR3FrameInterpolationContext {
public:
	// One backend interface each, as each component makes and frees its backend context.
	FSR3Scratch fi_scratch;
	FSR3Scratch of_scratch;
	FfxFrameInterpolationContext fi_context = {};
	FfxFrameInterpolationContextDescription fi_desc = {};
	FfxOpticalflowContext of_context = {};
	FfxOpticalflowContextDescription of_desc = {};
	bool fi_created = false;
	bool of_created = false;

	// The caller owns these: the preparation writes them, the interpolation reads them.
	FfxResourceInternal dilated_depth = { -1 };
	FfxResourceInternal dilated_motion_vectors = { -1 };
	FfxResourceInternal reconstructed_prev_depth = { -1 };
	// The optical flow's result, which the interpolation reads.
	FfxResourceInternal optical_flow_vector = { -1 };
	FfxResourceInternal optical_flow_scd = { -1 };

	Size2i max_render_size;
	Size2i display_size;
	uint64_t frame_id = 0;

	~FSR3FrameInterpolationContext() {
		FfxInterface &fi = fi_desc.backendInterface;
		FfxInterface &of = of_desc.backendInterface;
		if (fi_created) {
			fi.fpDestroyResource(&fi, dilated_depth, uint32_t(-1));
			fi.fpDestroyResource(&fi, dilated_motion_vectors, uint32_t(-1));
			fi.fpDestroyResource(&fi, reconstructed_prev_depth, uint32_t(-1));
			ffxFrameInterpolationContextDestroy(&fi_context);
		} else if (fi.fpDestroyBackendContext) {
			fi.fpDestroyBackendContext(&fi, 0);
		}
		if (of_created) {
			of.fpDestroyResource(&of, optical_flow_vector, uint32_t(-1));
			of.fpDestroyResource(&of, optical_flow_scd, uint32_t(-1));
			ffxOpticalflowContextDestroy(&of_context);
		} else if (of.fpDestroyBackendContext) {
			of.fpDestroyBackendContext(&of, 0);
		}
	}
};

struct FSR3FrameInterpolationEffect::Impl {
	struct {
		Fsr3FiReconstructAndDilatePassShaderRD reconstruct_and_dilate;
		Fsr3FiSetupPassShaderRD setup;
		Fsr3FiReconstructPreviousDepthPassShaderRD reconstruct_previous_depth;
		Fsr3FiGameMotionVectorFieldPassShaderRD game_motion_vector_field;
		Fsr3FiOpticalFlowVectorFieldPassShaderRD optical_flow_vector_field;
		Fsr3FiDisocclusionMaskPassShaderRD disocclusion_mask;
		Fsr3FiInterpolationPassShaderRD interpolation;
		Fsr3FiComputeInpaintingPyramidPassShaderRD inpainting_pyramid;
		Fsr3FiInpaintingPassShaderRD inpainting;
		Fsr3FiComputeGameVectorFieldInpaintingPyramidPassShaderRD game_vector_field_inpainting_pyramid;
		Fsr3FiDebugViewPassShaderRD debug_view;
		Fsr3OfPrepareLumaPassShaderRD prepare_luma;
		Fsr3OfComputeLuminancePyramidPassShaderRD luminance_pyramid;
		Fsr3OfGenerateScdHistogramPassShaderRD scd_histogram;
		Fsr3OfComputeScdDivergencePassShaderRD scd_divergence;
		Fsr3OfComputeOpticalFlowAdvancedPassV5ShaderRD optical_flow;
		Fsr3OfFilterOpticalFlowPassV5ShaderRD filter_optical_flow;
		Fsr3OfScaleOpticalFlowAdvancedPassV5ShaderRD scale_optical_flow;
	} shaders;

	FSR3Device device;
};

} // namespace RendererRD

static void fill_backend_interface(FfxInterface &r_functions, FSR3Scratch *p_scratch, FSR3Device *p_device) {
	r_functions.fpGetSDKVersion = get_sdk_version_rd;
	r_functions.fpCreateBackendContext = create_backend_context_rd;
	r_functions.fpGetDeviceCapabilities = get_device_capabilities_rd;
	r_functions.fpDestroyBackendContext = destroy_backend_context_rd;
	r_functions.fpCreateResource = create_resource_rd;
	r_functions.fpRegisterResource = register_resource_rd;
	r_functions.fpUnregisterResources = unregister_resources_rd;
	r_functions.fpGetResourceDescription = get_resource_description_rd;
	r_functions.fpDestroyResource = destroy_resource_rd;
	r_functions.fpCreatePipeline = create_pipeline_rd;
	r_functions.fpDestroyPipeline = destroy_pipeline_rd;
	r_functions.fpScheduleGpuJob = schedule_gpu_job_rd;
	r_functions.fpExecuteGpuJobs = execute_gpu_jobs_rd;
	r_functions.fpStageConstantBufferDataFunc = stage_constant_buffer_data_rd;
	r_functions.scratchBuffer = p_scratch;
	r_functions.scratchBufferSize = sizeof(FSR3Scratch);
	r_functions.device = p_device;
}

FSR3FrameInterpolationEffect::FSR3FrameInterpolationEffect() {
	impl = memnew(Impl);
	FSR3Device &device = impl->device;

	// The options the SDK's own build compiles the passes with (CMakeCompileFrameinterpolationShaders.txt), fixed to what
	// Godot feeds them: reversed depth, unjittered motion vectors at render resolution. The colour's transfer function (sRGB or
	// scRGB for HDR 2D) is a per dispatch constant, not an option.
	const String fi_defines =
			"\n#define FFX_GPU 1\n"
			"\n#define FFX_GLSL 1\n"
			"\n#define FFX_FRAMEINTERPOLATION_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF 0\n"
			"\n#define FFX_FRAMEINTERPOLATION_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF 0\n"
			"\n#define FFX_FRAMEINTERPOLATION_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF 1\n"
			"\n#define FFX_FRAMEINTERPOLATION_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF 0\n"
			"\n#define FFX_FRAMEINTERPOLATION_OPTION_UPSAMPLE_USE_LANCZOS_TYPE 2\n"
			"\n#define FFX_FRAMEINTERPOLATION_OPTION_LOW_RES_MOTION_VECTORS 1\n"
			"\n#define FFX_FRAMEINTERPOLATION_OPTION_JITTER_MOTION_VECTORS 0\n"
			"\n#define FFX_FRAMEINTERPOLATION_OPTION_JITTERED_MOTION_VECTORS 0\n"
			"\n#define FFX_FRAMEINTERPOLATION_OPTION_INVERTED_DEPTH 1\n";
	const String of_defines =
			"\n#define FFX_GPU 1\n"
			"\n#define FFX_GLSL 1\n"
			"\n#define FFX_OPTICALFLOW_OPTION_HDR_COLOR_INPUT 0\n";

	// As the upscaler's: one group that needs 32 bit image atomics, so neither the WebGPU baker nor a device without
	// them ever compiles these.
	Vector<ShaderRD::VariantDefine> modes_single;
	modes_single.push_back(ShaderRD::VariantDefine(0, "", true));

	// Each pass's bindings, by hand from the *_BIND_* defines at the top of its GLSL file in thirdparty/amd-fsr3 (the
	// SDK maps them to its resources by name). They must follow the SDK when it is updated.
	auto binding = [](uint32_t p_slot, const wchar_t *p_name) {
		FSR3Binding b;
		b.binding.slotIndex = p_slot;
		wcscpy_s(b.binding.name, p_name);
		return b;
	};
	auto setup = [&](FSR3Pass &r_pass, ShaderRD *p_shader, const String &p_defines, Vector<FSR3Binding> p_srv, Vector<FSR3Binding> p_uav, Vector<FSR3Binding> p_cb, Vector<FSR3Binding> p_srv_buffers, Vector<FSR3Binding> p_uav_buffers) {
		r_pass.shader = p_shader;
		r_pass.shader->initialize(modes_single, p_defines);
		r_pass.shader->set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_IMAGE_ATOMICS);
		r_pass.shader_version = r_pass.shader->version_create();
		r_pass.shader_variant = 0;
		r_pass.sampled_bindings = p_srv;
		r_pass.storage_bindings = p_uav;
		r_pass.uniform_bindings = p_cb;
		r_pass.sampled_buffer_bindings = p_srv_buffers;
		r_pass.storage_buffer_bindings = p_uav_buffers;
	};
	auto pyramid = [&](uint32_t p_first) {
		Vector<FSR3Binding> mips;
		static const wchar_t *names[13] = { L"rw_inpainting_pyramid0", L"rw_inpainting_pyramid1", L"rw_inpainting_pyramid2", L"rw_inpainting_pyramid3", L"rw_inpainting_pyramid4", L"rw_inpainting_pyramid5", L"rw_inpainting_pyramid6", L"rw_inpainting_pyramid7", L"rw_inpainting_pyramid8", L"rw_inpainting_pyramid9", L"rw_inpainting_pyramid10", L"rw_inpainting_pyramid11", L"rw_inpainting_pyramid12" };
		for (uint32_t i = 0; i < 13; i++) {
			mips.push_back(binding(p_first + i, names[i]));
		}
		return mips;
	};
	const Vector<FSR3Binding> none;

	FSR3Pass *fi = device.frame_interpolation_passes;
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_RECONSTRUCT_AND_DILATE], &impl->shaders.reconstruct_and_dilate, fi_defines,
			{ binding(0, L"r_input_motion_vectors"), binding(1, L"r_input_depth") },
			{ binding(2, L"rw_reconstructed_depth_previous_frame"), binding(3, L"rw_dilated_motion_vectors"), binding(4, L"rw_dilated_depth") },
			{ binding(5, L"cbFI") }, none, none);
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_SETUP], &impl->shaders.setup, fi_defines,
			{ binding(0, L"r_optical_flow_scd") },
			{ binding(1, L"rw_game_motion_vector_field_x"), binding(2, L"rw_game_motion_vector_field_y"), binding(3, L"rw_optical_flow_motion_vector_field_x"), binding(4, L"rw_optical_flow_motion_vector_field_y"), binding(5, L"rw_disocclusion_mask") },
			{ binding(7, L"cbFI") }, none, { binding(6, L"rw_counters") });
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_RECONSTRUCT_PREV_DEPTH], &impl->shaders.reconstruct_previous_depth, fi_defines,
			{ binding(0, L"r_dilated_motion_vectors"), binding(1, L"r_dilated_depth"), binding(2, L"r_current_interpolation_source"), binding(3, L"r_input_distortion_field") },
			{ binding(4, L"rw_reconstructed_depth_interpolated_frame") },
			{ binding(5, L"cbFI") }, none, none);
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_GAME_MOTION_VECTOR_FIELD], &impl->shaders.game_motion_vector_field, fi_defines,
			{ binding(0, L"r_dilated_motion_vectors"), binding(1, L"r_dilated_depth"), binding(2, L"r_previous_interpolation_source"), binding(3, L"r_current_interpolation_source"), binding(4, L"r_input_distortion_field") },
			{ binding(5, L"rw_game_motion_vector_field_x"), binding(6, L"rw_game_motion_vector_field_y") },
			{ binding(7, L"cbFI") }, none, none);
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_OPTICAL_FLOW_VECTOR_FIELD], &impl->shaders.optical_flow_vector_field, fi_defines,
			{ binding(0, L"r_optical_flow"), binding(1, L"r_optical_flow_confidence"), binding(2, L"r_dilated_depth"), binding(3, L"r_previous_interpolation_source"), binding(4, L"r_current_interpolation_source") },
			{ binding(6, L"rw_optical_flow_motion_vector_field_x"), binding(7, L"rw_optical_flow_motion_vector_field_y") },
			{ binding(8, L"cbFI") }, none, none);
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_DISOCCLUSION_MASK], &impl->shaders.disocclusion_mask, fi_defines,
			{ binding(0, L"r_game_motion_vector_field_x"), binding(1, L"r_game_motion_vector_field_y"), binding(2, L"r_reconstructed_depth_previous_frame"), binding(3, L"r_dilated_depth"), binding(4, L"r_reconstructed_depth_interpolated_frame"), binding(5, L"r_inpainting_pyramid"), binding(6, L"r_input_distortion_field") },
			{ binding(7, L"rw_disocclusion_mask") },
			{ binding(8, L"cbFI") }, none, none);
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_INTERPOLATION], &impl->shaders.interpolation, fi_defines,
			{ binding(0, L"r_game_motion_vector_field_x"), binding(1, L"r_game_motion_vector_field_y"), binding(2, L"r_optical_flow_motion_vector_field_x"), binding(3, L"r_optical_flow_motion_vector_field_y"), binding(4, L"r_previous_interpolation_source"), binding(5, L"r_current_interpolation_source"), binding(6, L"r_disocclusion_mask"), binding(7, L"r_inpainting_pyramid") },
			{ binding(9, L"rw_output") },
			{ binding(10, L"cbFI") }, { binding(8, L"r_counters") }, none);
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_INPAINTING_PYRAMID], &impl->shaders.inpainting_pyramid, fi_defines,
			{ binding(0, L"r_output") }, pyramid(2),
			{ binding(15, L"cbFI"), binding(16, L"cbInpaintingPyramid") }, none, { binding(1, L"rw_counters") });
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_INPAINTING], &impl->shaders.inpainting, fi_defines,
			{ binding(0, L"r_optical_flow_scd"), binding(1, L"r_inpainting_pyramid"), binding(2, L"r_present_backbuffer"), binding(3, L"r_current_interpolation_source") },
			{ binding(7, L"rw_output") },
			{ binding(8, L"cbFI") }, none, none);
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_GAME_VECTOR_FIELD_INPAINTING_PYRAMID], &impl->shaders.game_vector_field_inpainting_pyramid, fi_defines,
			{ binding(0, L"r_game_motion_vector_field_x"), binding(1, L"r_game_motion_vector_field_y") }, pyramid(3),
			{ binding(16, L"cbFI"), binding(17, L"cbInpaintingPyramid") }, none, { binding(2, L"rw_counters") });
	setup(fi[FFX_FRAMEINTERPOLATION_PASS_DEBUG_VIEW], &impl->shaders.debug_view, fi_defines,
			{ binding(0, L"r_game_motion_vector_field_x"), binding(1, L"r_game_motion_vector_field_y"), binding(2, L"r_optical_flow_motion_vector_field_x"), binding(3, L"r_optical_flow_motion_vector_field_y"), binding(4, L"r_disocclusion_mask"), binding(5, L"r_present_backbuffer"), binding(6, L"r_inpainting_pyramid"), binding(7, L"r_current_interpolation_source"), binding(8, L"r_input_distortion_field") },
			{ binding(9, L"rw_output") },
			{ binding(10, L"cbFI") }, none, none);

	FSR3Pass *of = device.optical_flow_passes;
	setup(of[FFX_OPTICALFLOW_PASS_PREPARE_LUMA], &impl->shaders.prepare_luma, of_defines,
			{ binding(0, L"r_input_color") },
			{ binding(1, L"rw_optical_flow_input") },
			{ binding(2, L"cbOF") }, none, none);
	setup(of[FFX_OPTICALFLOW_PASS_GENERATE_OPTICAL_FLOW_INPUT_PYRAMID], &impl->shaders.luminance_pyramid, of_defines,
			none,
			{ binding(0, L"rw_optical_flow_input"), binding(1, L"rw_optical_flow_input_level_1"), binding(2, L"rw_optical_flow_input_level_2"), binding(3, L"rw_optical_flow_input_level_3"), binding(4, L"rw_optical_flow_input_level_4"), binding(5, L"rw_optical_flow_input_level_5"), binding(6, L"rw_optical_flow_input_level_6") },
			{ binding(7, L"cbOF"), binding(8, L"cbOF_SPD") }, none, none);
	setup(of[FFX_OPTICALFLOW_PASS_GENERATE_SCD_HISTOGRAM], &impl->shaders.scd_histogram, of_defines,
			{ binding(0, L"r_optical_flow_input") },
			{ binding(1, L"rw_optical_flow_scd_histogram") },
			{ binding(2, L"cbOF") }, none, none);
	setup(of[FFX_OPTICALFLOW_PASS_COMPUTE_SCD_DIVERGENCE], &impl->shaders.scd_divergence, of_defines,
			none,
			{ binding(0, L"rw_optical_flow_scd_histogram"), binding(1, L"rw_optical_flow_scd_previous_histogram"), binding(2, L"rw_optical_flow_scd_temp"), binding(3, L"rw_optical_flow_scd_output") },
			{ binding(4, L"cbOF") }, none, none);
	setup(of[FFX_OPTICALFLOW_PASS_COMPUTE_OPTICAL_FLOW_ADVANCED_V5], &impl->shaders.optical_flow, of_defines,
			{ binding(0, L"r_optical_flow_input"), binding(1, L"r_optical_flow_previous_input") },
			{ binding(2, L"rw_optical_flow"), binding(3, L"rw_optical_flow_scd_output") },
			{ binding(4, L"cbOF") }, none, none);
	setup(of[FFX_OPTICALFLOW_PASS_FILTER_OPTICAL_FLOW_V5], &impl->shaders.filter_optical_flow, of_defines,
			{ binding(0, L"r_optical_flow_previous") },
			{ binding(1, L"rw_optical_flow") },
			{ binding(2, L"cbOF") }, none, none);
	setup(of[FFX_OPTICALFLOW_PASS_SCALE_OPTICAL_FLOW_ADVANCED_V5], &impl->shaders.scale_optical_flow, of_defines,
			{ binding(0, L"r_optical_flow_input"), binding(1, L"r_optical_flow_previous_input"), binding(2, L"r_optical_flow") },
			{ binding(3, L"rw_optical_flow_next_level"), binding(4, L"rw_optical_flow_scd_output") },
			{ binding(5, L"cbOF") }, none, none);

	device.linear_clamp_sampler = create_clamp_sampler(RD::SAMPLER_FILTER_LINEAR);
	device.point_clamp_sampler = create_clamp_sampler(RD::SAMPLER_FILTER_NEAREST);
}

FSR3FrameInterpolationEffect::~FSR3FrameInterpolationEffect() {
	RD *rd = RD::get_singleton();
	FSR3Device &device = impl->device;
	rd->free_rid(device.point_clamp_sampler);
	rd->free_rid(device.linear_clamp_sampler);
	FSR3Pass *tables[2] = { device.frame_interpolation_passes, device.optical_flow_passes };
	const uint32_t counts[2] = { FFX_FRAMEINTERPOLATION_PASS_COUNT, FFX_OPTICALFLOW_PASS_COUNT };
	for (uint32_t t = 0; t < 2; t++) {
		for (uint32_t i = 0; i < counts[t]; i++) {
			FSR3Pass &pass = tables[t][i];
			if (pass.pipeline_rid.is_valid()) {
				rd->free_rid(pass.pipeline_rid);
				pass.pipeline_rid = RID();
			}
			if (pass.shader != nullptr && pass.shader_version.is_valid()) {
				pass.shader->version_free(pass.shader_version);
			}
		}
	}
	memdelete(impl);
}

FSR3FrameInterpolationContext *FSR3FrameInterpolationEffect::create_context(Size2i p_max_render_size, Size2i p_display_size, int p_hudless_format) {
	const FfxSurfaceFormat format = rd_format_to_ffx(RD::DataFormat(p_hudless_format));
	ERR_FAIL_COND_V_MSG(format == FFX_SURFACE_FORMAT_UNKNOWN, nullptr, "FSR 3 frame interpolation: the image's format is not one it reads.");
	FSR3FrameInterpolationContext *context = memnew(FSR3FrameInterpolationContext);
	context->max_render_size = p_max_render_size;
	context->display_size = p_display_size;

	fill_backend_interface(context->of_desc.backendInterface, &context->of_scratch, &impl->device);
	context->of_desc.resolution.width = p_display_size.x;
	context->of_desc.resolution.height = p_display_size.y;
	FfxErrorCode result = ffxOpticalflowContextCreate(&context->of_context, &context->of_desc);
	if (result != FFX_OK) {
		ERR_PRINT(vformat("FSR 3: the optical flow's context could not be created (error %d).", (int)result));
		memdelete(context);
		return nullptr;
	}
	context->of_created = true;

	fill_backend_interface(context->fi_desc.backendInterface, &context->fi_scratch, &impl->device);
	context->fi_desc.flags = FFX_FRAMEINTERPOLATION_ENABLE_DEPTH_INVERTED;
	if (format == FFX_SURFACE_FORMAT_R16G16B16A16_FLOAT) {
		// HDR 2D. The SDK 1.1.4 keeps the flag without reading it (the transfer function per dispatch decides), but it is
		// what the images are.
		context->fi_desc.flags |= FFX_FRAMEINTERPOLATION_ENABLE_HDR_COLOR_INPUT;
	}
	context->fi_desc.maxRenderSize.width = p_max_render_size.x;
	context->fi_desc.maxRenderSize.height = p_max_render_size.y;
	context->fi_desc.displaySize.width = p_display_size.x;
	context->fi_desc.displaySize.height = p_display_size.y;
	context->fi_desc.backBufferFormat = format;
	context->fi_desc.previousInterpolationSourceFormat = format;
	result = ffxFrameInterpolationContextCreate(&context->fi_context, &context->fi_desc);
	if (result != FFX_OK) {
		ERR_PRINT(vformat("FSR 3: the frame interpolation's context could not be created (error %d).", (int)result));
		memdelete(context);
		return nullptr;
	}
	context->fi_created = true;

	FfxInterface &fi = context->fi_desc.backendInterface;
	FfxFrameInterpolationSharedResourceDescriptions fi_shared = {};
	ffxFrameInterpolationGetSharedResourceDescriptions(&context->fi_context, &fi_shared);
	FfxInterface &of = context->of_desc.backendInterface;
	FfxOpticalflowSharedResourceDescriptions of_shared = {};
	ffxOpticalflowGetSharedResourceDescriptions(&context->of_context, &of_shared);
	if (fi.fpCreateResource(&fi, &fi_shared.dilatedDepth, uint32_t(-1), &context->dilated_depth) != FFX_OK ||
			fi.fpCreateResource(&fi, &fi_shared.dilatedMotionVectors, uint32_t(-1), &context->dilated_motion_vectors) != FFX_OK ||
			fi.fpCreateResource(&fi, &fi_shared.reconstructedPrevNearestDepth, uint32_t(-1), &context->reconstructed_prev_depth) != FFX_OK ||
			of.fpCreateResource(&of, &of_shared.opticalFlowVector, uint32_t(-1), &context->optical_flow_vector) != FFX_OK ||
			of.fpCreateResource(&of, &of_shared.opticalFlowSCD, uint32_t(-1), &context->optical_flow_scd) != FFX_OK) {
		ERR_PRINT("FSR 3: the frame interpolation's shared resources could not be created.");
		memdelete(context);
		return nullptr;
	}
	return context;
}

void FSR3FrameInterpolationEffect::destroy_context(FSR3FrameInterpolationContext *p_context) {
	if (p_context) {
		memdelete(p_context);
	}
}

Size2i FSR3FrameInterpolationEffect::get_max_render_size(const FSR3FrameInterpolationContext *p_context) {
	return p_context->max_render_size;
}

Size2i FSR3FrameInterpolationEffect::get_display_size(const FSR3FrameInterpolationContext *p_context) {
	return p_context->display_size;
}

bool FSR3FrameInterpolationEffect::interpolate(const Parameters &p_params) {
	FSR3FrameInterpolationContext *context = p_params.context;
	ERR_FAIL_NULL_V(context, false);

	RID depth = p_params.depth;
	RID velocity = p_params.velocity;
	RID present = p_params.present;
	RID hudless = p_params.hudless.is_valid() ? p_params.hudless : p_params.present;
	RID output = p_params.output;
	RID dilated_depth = context->fi_scratch.resources.rids[context->dilated_depth.internalIndex];
	RID dilated_motion_vectors = context->fi_scratch.resources.rids[context->dilated_motion_vectors.internalIndex];
	RID reconstructed_prev_depth = context->fi_scratch.resources.rids[context->reconstructed_prev_depth.internalIndex];
	RID optical_flow_vector = context->of_scratch.resources.rids[context->optical_flow_vector.internalIndex];
	RID optical_flow_scd = context->of_scratch.resources.rids[context->optical_flow_scd.internalIndex];

	// The SDK takes a skipped frame number as a reset: consecutive calls are consecutive frames.
	context->frame_id++;
	// The optical flow insists on a command list; the backend records through RenderingDevice and ignores it.
	FfxCommandList command_list = reinterpret_cast<FfxCommandList>(context);
	const float frame_time_ms = p_params.delta_time * 1000.0f;
	// How the SDK turns the images into linear light and luminance. sRGB: as stored. HDR 2D: linear Rec. 709 with 1.0 as
	// SDR white, which is scRGB at 80 nits a unit; the luminance range maps the peak to 1.0, which the optical flow's 8 bit
	// luma and the interpolation's perceptual weights expect (patch 0010 clamps what lies above).
	const bool hdr = p_params.hdr_max_value > 0.0f;
	const FfxBackbufferTransferFunction transfer_function = hdr ? FFX_BACKBUFFER_TRANSFER_FUNCTION_SCRGB : FFX_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
	const float max_luminance = hdr ? 80.0f * p_params.hdr_max_value : 1.0f;

	FfxFrameInterpolationPrepareDescription prepare = {};
	prepare.commandList = command_list;
	prepare.renderSize.width = p_params.render_size.width;
	prepare.renderSize.height = p_params.render_size.height;
	prepare.jitterOffset.x = p_params.jitter.x;
	prepare.jitterOffset.y = p_params.jitter.y;
	// The velocity buffer holds previous - current in UV units: render pixels once scaled, as the upscaler reads them.
	prepare.motionVectorScale.x = float(p_params.render_size.width);
	prepare.motionVectorScale.y = float(p_params.render_size.height);
	prepare.frameTimeDelta = frame_time_ms;
	prepare.cameraNear = p_params.z_near;
	prepare.cameraFar = p_params.z_far;
	prepare.viewSpaceToMetersFactor = 1.0f;
	prepare.cameraFovAngleVertical = p_params.fovy;
	prepare.depth = make_resource_rd(&depth, L"depth");
	prepare.motionVectors = make_resource_rd(&velocity, L"velocity");
	prepare.frameID = context->frame_id;
	prepare.dilatedDepth = make_resource_rd(&dilated_depth, L"dilated_depth");
	prepare.dilatedMotionVectors = make_resource_rd(&dilated_motion_vectors, L"dilated_motion_vectors");
	prepare.reconstructedPrevDepth = make_resource_rd(&reconstructed_prev_depth, L"reconstructed_prev_depth");
	FfxErrorCode result = ffxFrameInterpolationPrepare(&context->fi_context, &prepare);
	ERR_FAIL_COND_V_MSG(result != FFX_OK, false, vformat("FSR 3: the frame interpolation's preparation failed (error %d).", (int)result));

	FfxOpticalflowDispatchDescription flow = {};
	flow.commandList = command_list;
	flow.color = make_resource_rd(&hudless, L"hudless");
	flow.opticalFlowVector = make_resource_rd(&optical_flow_vector, L"optical_flow_vector");
	flow.opticalFlowSCD = make_resource_rd(&optical_flow_scd, L"optical_flow_scd");
	flow.reset = p_params.reset;
	flow.backbufferTransferFunction = transfer_function;
	flow.minMaxLuminance.x = 0.0f;
	flow.minMaxLuminance.y = max_luminance;
	result = ffxOpticalflowContextDispatch(&context->of_context, &flow);
	ERR_FAIL_COND_V_MSG(result != FFX_OK, false, vformat("FSR 3: the optical flow failed (error %d).", (int)result));

	FfxFrameInterpolationDispatchDescription dispatch = {};
	dispatch.commandList = command_list;
	dispatch.displaySize.width = context->display_size.width;
	dispatch.displaySize.height = context->display_size.height;
	dispatch.renderSize.width = p_params.render_size.width;
	dispatch.renderSize.height = p_params.render_size.height;
	dispatch.currentBackBuffer = make_resource_rd(&present, L"present");
	dispatch.currentBackBuffer_HUDLess = make_resource_rd(&hudless, L"hudless");
	dispatch.output = make_resource_rd(&output, L"output");
	dispatch.interpolationRect.left = 0;
	dispatch.interpolationRect.top = 0;
	dispatch.interpolationRect.width = context->display_size.width;
	dispatch.interpolationRect.height = context->display_size.height;
	dispatch.opticalFlowVector = make_resource_rd(&optical_flow_vector, L"optical_flow_vector");
	dispatch.opticalFlowSceneChangeDetection = make_resource_rd(&optical_flow_scd, L"optical_flow_scd");
	dispatch.opticalFlowBlockSize = 8;
	dispatch.opticalFlowScale.x = 1.0f / float(context->display_size.width);
	dispatch.opticalFlowScale.y = 1.0f / float(context->display_size.height);
	dispatch.cameraNear = p_params.z_near;
	dispatch.cameraFar = p_params.z_far;
	dispatch.cameraFovAngleVertical = p_params.fovy;
	dispatch.viewSpaceToMetersFactor = 1.0f;
	dispatch.frameTimeDelta = frame_time_ms;
	dispatch.reset = p_params.reset;
	dispatch.backBufferTransferFunction = transfer_function;
	dispatch.minMaxLuminance[0] = 0.0f;
	dispatch.minMaxLuminance[1] = max_luminance;
	dispatch.frameID = context->frame_id;
	dispatch.dilatedDepth = make_resource_rd(&dilated_depth, L"dilated_depth");
	dispatch.dilatedMotionVectors = make_resource_rd(&dilated_motion_vectors, L"dilated_motion_vectors");
	dispatch.reconstructedPrevDepth = make_resource_rd(&reconstructed_prev_depth, L"reconstructed_prev_depth");
	result = ffxFrameInterpolationDispatch(&context->fi_context, &dispatch);
	ERR_FAIL_COND_V_MSG(result != FFX_OK, false, vformat("FSR 3: the frame interpolation failed (error %d).", (int)result));
	return true;
}
