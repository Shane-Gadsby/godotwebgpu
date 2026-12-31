/**************************************************************************/
/*  shader_rd.h                                                           */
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

#include "core/io/file_access.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"
#include "core/templates/rid_owner.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_types.h"

class StringBuilder;

class ShaderRD {
	static constexpr uint64_t STALE_CACHE_GROUP_SECONDS = 24 * 60 * 60; // A cache group untouched this long is pruned.

public:
	struct VariantDefine {
		int group = 0;
		CharString text;
		bool default_enabled = true;
		VariantDefine() {}
		VariantDefine(int p_group, const String &p_text, bool p_default_enabled) {
			group = p_group;
			default_enabled = p_default_enabled;
			text = p_text.utf8();
		}
	};

	typedef Pair<ShaderRD *, RID> ShaderVersionPair;
	// Declared here rather than beside its accessors because the private member
	// list below refers to it.
	typedef void (*GeneralDefinesRefreshCallback)();
	typedef HashSet<ShaderVersionPair> ShaderVersionPairSet;

private:
	//versions
	CharString general_defines;
	Vector<VariantDefine> variant_defines;
	Vector<bool> variants_enabled;
	Vector<uint32_t> variant_to_group;
	HashMap<int, LocalVector<int>> group_to_variant_map;
	Vector<bool> group_enabled;
	Vector<uint32_t> group_bake_requirements;

	Vector<RD::PipelineImmutableSampler> immutable_samplers;
	Vector<uint64_t> dynamic_buffers;

	struct Version {
		Mutex *mutex = nullptr;
		CharString uniforms;
		CharString vertex_globals;
		CharString compute_globals;
		CharString fragment_globals;
		CharString raygen_globals;
		CharString any_hit_globals;
		CharString closest_hit_globals;
		CharString miss_globals;
		CharString intersection_globals;
		HashMap<StringName, CharString> code_sections;
		Vector<CharString> custom_defines;
		Vector<WorkerThreadPool::GroupID> group_compilation_tasks;
		Vector<bool> group_loaded_from_cache;
		// Whether each group's last compile or cache load produced every enabled variant. The version is valid only
		// when every enabled group is (upstream PR #123884).
		Vector<bool> group_compilation_valid;

		Vector<Vector<uint8_t>> variant_data;
		Vector<RID> variants;

		bool valid;
		bool dirty;
		bool initialize_needed;
		bool embedded;
	};

	struct CompileData {
		Version *version;
		int group = 0;
	};

	// Vector will have the size of SHADER_STAGE_MAX and unused stages will have empty strings.
	void _compile_variant(uint32_t p_variant, CompileData p_data);

	void _initialize_version(Version *p_version);
	void _clear_version(Version *p_version);
	static bool _must_compile_on_this_thread();
	void _compile_version_start(Version *p_version, int p_group);
	void _compile_version_end(Version *p_version, int p_group);
	void _compile_version_finish(Version *p_version, int p_group);
	void _compile_ensure_finished(Version *p_version);
	void _compile_all_versions_ensure_finished();
	void _allocate_placeholders(Version *p_version, int p_group);

	RID_Owner<Version, true> version_owner;
	Mutex versions_mutex;
	HashMap<RID, Mutex *> version_mutexes;

	struct StageTemplate {
		struct Chunk {
			enum Type {
				TYPE_VERSION_DEFINES,
				TYPE_MATERIAL_UNIFORMS,
				TYPE_VERTEX_GLOBALS,
				TYPE_FRAGMENT_GLOBALS,
				TYPE_COMPUTE_GLOBALS,
				TYPE_RAYGEN_GLOBALS,
				TYPE_ANY_HIT_GLOBALS,
				TYPE_CLOSEST_HIT_GLOBALS,
				TYPE_MISS_GLOBALS,
				TYPE_INTERSECTION_GLOBALS,
				TYPE_CODE,
				TYPE_TEXT
			};

			Type type;
			StringName code;
			CharString text;
		};
		LocalVector<Chunk> chunks;
	};

	RD::PipelineType pipeline_type = RD::PIPELINE_TYPE_RASTERIZATION;

	String name;

	CharString base_compute_defines;

	String base_sha256;
	LocalVector<String> group_sha256;

	static inline ShaderVersionPairSet shader_versions_embedded_set;
	static inline Mutex shader_versions_embedded_set_mutex;

	static String shader_cache_user_dir;
	static String shader_cache_res_dir;

	// Shader cache extras: baked cache files an export deferred out of the startup
	// shaders, in one archive the platform delivers after the game has started
	// (the web shell fetches it in the background). Read through this index
	// rather than mounted as a pack, because PackedData is not safe to extend
	// while other threads are opening files. See build_shader_cache_extras().
	struct ExtrasEntry {
		uint64_t offset = 0;
		uint64_t size = 0;
	};
	static String shader_cache_extras_path;
	static Mutex shader_cache_extras_mutex;
	static bool shader_cache_extras_indexed;
	static HashMap<String, ExtrasEntry> shader_cache_extras_index;
	// What the extras hold, known before they arrive: the export writes the extras archive's header and index
	// (build_shader_cache_extras() with p_index_only) into the startup shaders as extras_index.bin, so a cache
	// miss can tell "this shader is in the extras" from "this shader is nowhere" without the extras. Read on the
	// first miss.
	static HashMap<String, ExtrasEntry> shader_cache_extras_listing;
	static bool shader_cache_extras_listing_read;
	static bool shader_cache_extras_listing_present;
	static bool shader_cache_extras_requested;
	// How long a shader group whose shaders are in the extras waits for them before it compiles from source, and when
	// the first such wait began (0: none yet). See enable_group_when_available().
	static uint64_t shader_cache_extras_wait_msec;
	static uint64_t shader_cache_extras_wait_start;
	// Reads the listing the export wrote, once. Call with shader_cache_extras_mutex held.
	static void _read_extras_listing();
	static void (*shader_cache_extras_request_callback)();
	static void _read_extras_index(Ref<FileAccess> p_file, HashMap<String, ExtrasEntry> &r_index);
	// Opens the cache file at p_relative_path from the extras, positioned at its
	// first byte, or returns null when the extras have not arrived or lack it.
	static Ref<FileAccess> _open_from_extras(const String &p_relative_path);
	static LocalVector<GeneralDefinesRefreshCallback> general_defines_refresh_callbacks;
	static bool shader_cache_cleanup_on_start;
	static bool shader_cache_save_compressed;
	static bool shader_cache_save_compressed_zstd;
	static bool shader_cache_save_debug;
	bool shader_cache_user_dir_valid = false;
	// Whether prepare_user_cache() has made the user cache's folders for this shader's current groups.
	bool shader_cache_user_dir_ready = false;
	Mutex shader_cache_user_setup_mutex;
	// Every shader's group hashes, by name, so that a stale group is told from a live one of another instance of the same
	// shader, and the sweep of stale groups can be made for all the shaders in one listing (remove_stale_user_cache_groups()).
	struct UserCacheName {
		HashSet<String> groups;
		bool swept = false;
	};
	static Mutex shader_cache_user_names_mutex;
	static HashMap<String, UserCacheName> shader_cache_user_names;
	static void _remove_stale_cache_groups(const String &p_name, const HashSet<String> &p_live_groups);
	bool shader_cache_res_dir_valid = false;

	enum StageType {
		STAGE_TYPE_VERTEX,
		STAGE_TYPE_FRAGMENT,
		STAGE_TYPE_COMPUTE,
		STAGE_TYPE_RAYGEN,
		STAGE_TYPE_ANY_HIT,
		STAGE_TYPE_CLOSEST_HIT,
		STAGE_TYPE_MISS,
		STAGE_TYPE_INTERSECTION,
		STAGE_TYPE_MAX,
	};

	StageTemplate stage_templates[STAGE_TYPE_MAX];

	void _build_variant_code(StringBuilder &p_builder, uint32_t p_variant, const Version *p_version, const StageTemplate &p_template);
	Vector<String> _build_variant_stage_sources(uint32_t p_variant, CompileData p_data);

	void _add_stage(const char *p_code, StageType p_stage_type);

	String _version_get_sha1(Version *p_version) const;
	String _version_get_debug_fingerprint(Version *p_version) const;
	String _get_cache_file_relative_path(Version *p_version, int p_group, const String &p_api_name);
	String _get_cache_file_path(Version *p_version, int p_group, const String &p_api_name, bool p_user_dir);
	void _release_group_bytecode(Version *p_version, int p_group);
	void _load_variant_from_cache(uint32_t p_variant, CompileData p_data);
	bool _load_from_cache(Version *p_version, int p_group);
	void _save_to_cache(Version *p_version, int p_group);
	void _initialize_cache();
	void _version_set(Version *p_version, const HashMap<String, String> &p_code, const Vector<String> &p_custom_defines);

protected:
	ShaderRD();
	// Decompresses the shader code embedded in the headers generated by `glsl_builders.py`.
	static CharString _decompress_code(const uint8_t *p_compressed, int p_compressed_size, int p_size);
	void setup(const char *p_vertex_code, const char *p_fragment_code, const char *p_compute_code, const char *p_name);
	void setup_raytracing(const char *p_raygen_code, const char *p_any_hit_code, const char *p_closest_hit_code, const char *p_miss_code, const char *p_intersection_code, const char *p_name);

public:
	RID version_create(bool p_embedded = true);

	void version_set_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_vertex_globals, const String &p_fragment_globals, const Vector<String> &p_custom_defines);
	void version_set_compute_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_compute_globals, const Vector<String> &p_custom_defines);
	void version_set_raytracing_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_raygen_globals, const String &p_any_hit_globals, const String &p_closest_hit_globals, const String &p_miss_globals, const String &p_intersection_globals, const Vector<String> &p_custom_defines);

	_FORCE_INLINE_ RID version_get_shader(RID p_version, int p_variant) {
		ERR_FAIL_INDEX_V(p_variant, variant_defines.size(), RID());
		ERR_FAIL_COND_V(!variants_enabled[p_variant], RID());

		Version *version = version_owner.get_or_null(p_version);
		ERR_FAIL_NULL_V(version, RID());

		MutexLock lock(*version->mutex);

		if (version->dirty) {
			_initialize_version(version);
			for (int i = 0; i < group_enabled.size(); i++) {
				if (!group_enabled[i]) {
					_allocate_placeholders(version, i);
					continue;
				}
				_compile_version_start(version, i);
			}
		}

		uint32_t group = variant_to_group[p_variant];
		if (version->group_compilation_tasks[group] != 0) {
			_compile_version_end(version, group);
		}

		// Per group: a failed group has no variants, while other groups may still hold theirs. A disabled group's
		// variants are placeholders, returned as they are.
		if (group_enabled[group] && !version->group_compilation_valid[group]) {
			return RID();
		}

		return version->variants[p_variant];
	}

	bool version_is_valid(RID p_version);

	bool version_free(RID p_version);

	// Enable/disable variants for things that you know won't be used at engine initialization time .
	void set_variant_enabled(int p_variant, bool p_enabled);
	bool is_variant_enabled(int p_variant) const;
	int64_t get_variant_count() const;
	int get_variant_to_group(int p_variant) const;

	// Enable/disable groups for things that might be enabled at run time.
	void enable_group(int p_group);
	// enable_group(), but while the extras that hold this group's baked shaders are still on their way it does nothing
	// and returns false (it asks for them if nothing has yet), so that the caller can draw without what needs the group
	// and ask again next frame, instead of compiling every version from source. Returns true once the group is enabled:
	// at once when there is nothing to wait for (no extras, an export without a listing, a group the listing does not
	// have), when the extras have arrived, and after set_shader_cache_extras_wait_msec() without them.
	bool enable_group_when_available(int p_group);
	bool is_group_enabled(int p_group) const;
	int64_t get_group_count() const;
	const LocalVector<int> &get_group_to_variants(int p_group) const;

	// What a group needs before an exported game can ever enable it, for the
	// shader baker's variant pruning. A group whose requirements the exported
	// project cannot meet is left out of the baked cache; if the game enables it
	// anyway, the cache misses and the group compiles from source at that point,
	// exactly as an unbaked export would. Only lazily enabled groups should carry
	// a requirement: a group enabled at startup is always reachable. See
	// webgpu_notes/TASKS.md §2.27.
	//
	// The first two depend on the project; the rest on what the target device
	// reports, so a group the target can never select (the FP16 scene shaders
	// on a device without half floats, say) is never baked for it.
	enum GroupBakeRequirement {
		GROUP_BAKE_REQUIRES_XR = 1 << 0, // Multiview: only reachable with xr/shaders/enabled.
		GROUP_BAKE_REQUIRES_ADVANCED = 1 << 1, // Forward+ advanced passes: motion vectors, separate specular, lightmaps, VoxelGI, SDFGI.
		GROUP_BAKE_REQUIRES_HALF_FLOAT = 1 << 2,
		GROUP_BAKE_REQUIRES_NO_HALF_FLOAT = 1 << 3,
		GROUP_BAKE_REQUIRES_VRS = 1 << 4,
		GROUP_BAKE_REQUIRES_IMAGE_ATOMICS = 1 << 5,
		GROUP_BAKE_REQUIRES_NO_IMAGE_ATOMICS = 1 << 6,
		GROUP_BAKE_REQUIRES_VULKAN_MEMORY_MODEL = 1 << 7,
		GROUP_BAKE_REQUIRES_NO_VULKAN_MEMORY_MODEL = 1 << 8,
		GROUP_BAKE_REQUIRES_DRAW_INDIRECT_COUNT = 1 << 9, // Virtual geometry (native Vulkan only).
		GROUP_BAKE_REQUIRES_RAY_QUERY = 1 << 10, // Hardware ray queries (VK_KHR_ray_query): the native Vulkan ray tracing effects.
		GROUP_BAKE_REQUIRES_ATMOSPHERE_AERIAL = 1 << 11, // The atmosphere's aerial perspective passes (native drivers only, never a web target; its sky passes carry no requirement).
		GROUP_BAKE_REQUIRES_WATER = 1 << 12, // The FFT ocean of modules/water (every driver whose compute limits fit the FFT, web targets included).
		GROUP_BAKE_REQUIRES_PARTICLE_LIGHTS = 1 << 13, // GPUParticles3D lights: compute only, so no target leaves it unmet today (web included).
		GROUP_BAKE_REQUIRES_VOLUMETRIC_CLOUDS = 1 << 14, // Volumetric clouds (every native driver; a web target only for a project that uses them).
	};
	void set_group_bake_requirements(int p_group, uint32_t p_requirements);
	uint32_t get_group_bake_requirements(int p_group) const;
	// The group's directory name in the shader cache (its hash), which is how a
	// cache file path names its group.
	String get_group_cache_dir_name(int p_group) const;

	const String &get_name() const;

	const Vector<uint64_t> &get_dynamic_buffers() const;

	// Rebuilds general_defines from the current device capabilities and refreshes
	// the cache hashes derived from it. Only meaningful while a shader-bake
	// capability override is installed (see
	// RenderingDevice::shader_bake_feature_override_set()); outside that it
	// recomputes exactly what is already there.
	//
	// Safe to call on a live shader: it touches only the strings the *source
	// builder* and the *cache key* read, never an already-compiled Version, so
	// the editor keeps rendering with the shaders it already has while the baker
	// builds target-flavoured sources from the same objects. That works because
	// the baker does not reuse compiled versions -- it calls
	// version_build_variant_stage_sources() and compiles them itself.
	void set_general_defines(const String &p_general_defines);
	String get_general_defines() const;

	// Same idea as set_general_defines(), for a single variant whose own define
	// text depends on device capabilities (scene_forward_clustered's SDF variant
	// picks NO_IMAGE_ATOMICS / NEEDS_DUMMY_COLOR_ATTACHMENT that way). The group
	// hash covers variant define texts too, so this refreshes it as well.
	void set_variant_define_text(int p_variant, const String &p_text);

	// Subsystems whose general_defines depend on device capabilities register a
	// callback here, so the baker can ask every one of them to recompute without
	// knowing they exist. Keeping each formula next to the shader it belongs to
	// is the point: the alternative (a table of capability -> define in the
	// exporter) is a second source of truth that silently drifts.
	static void add_general_defines_refresh_callback(GeneralDefinesRefreshCallback p_callback);
	static void refresh_all_general_defines();

	static void shaders_embedded_set_lock();
	static const ShaderVersionPairSet &shaders_embedded_set_get();
	static void shaders_embedded_set_unlock();

	// Removes the cache groups under the user cache that no shader created so far asks for any more and nothing has written
	// for a day. Each shader does this for itself when it first uses the user cache; this does it for all of them at once.
	static void remove_stale_user_cache_groups();
	// Makes the user cache's folders for this shader's groups, if that has not been done since its groups were last
	// computed, and sweeps its stale groups. The shader's cache reads and writes call it; it is public for the tests.
	// Returns whether the user cache can be used.
	bool prepare_user_cache();
	// Whether prepare_user_cache() has run for the shader's current groups.
	bool is_user_cache_prepared() const { return shader_cache_user_dir_ready; }
	static void set_shader_cache_user_dir(const String &p_dir);
	static const String &get_shader_cache_user_dir();
	static void set_shader_cache_res_dir(const String &p_dir);
	static const String &get_shader_cache_res_dir();
	// Where the platform puts the shader cache extras once they arrive. Looked
	// up again on every cache miss until the file exists.
	static void set_shader_cache_extras_path(const String &p_path);
	static bool are_shader_cache_extras_loaded();
	// Called once, the first time a cache miss names a file the extras hold (or, for an export without a
	// listing, the first miss at all) while the extras have not arrived: the platform starts fetching them then
	// and writes them to the extras path. Never called with the mutex held. It must not block.
	static void set_shader_cache_extras_request_callback(void (*p_callback)());
	static void set_shader_cache_extras_wait_msec(uint64_t p_msec);
	// The cache file at p_relative_path from the extras, or null (not arrived, or not in them); asks the platform
	// for the extras when this is the first miss that needs them. Public for the tests.
	static Ref<FileAccess> open_shader_cache_extras_file(const String &p_relative_path) { return _open_from_extras(p_relative_path); }
	// The listing file's name in the shader cache folder, and where it is written.
	static String get_shader_cache_extras_index_name() { return "extras_index.bin"; }
	// The extras archive: "GDSX", a version, an entry count, then per entry the
	// relative cache path and its offset and size in the file, then the data.
	// p_files maps relative cache paths (as version_get_cache_file_relative_path()
	// returns them) to cache file bytes.
	// With p_index_only only the header and index come back (the offsets are those of the full archive): the
	// listing the startup shaders carry.
	static PackedByteArray build_shader_cache_extras(const Vector<Pair<String, Vector<uint8_t>>> &p_files, bool p_index_only = false);
	static void set_shader_cache_save_compressed(bool p_enable);
	static void set_shader_cache_save_compressed_zstd(bool p_enable);
	static void set_shader_cache_save_debug(bool p_enable);

	static Vector<RD::ShaderStageSPIRVData> compile_stages(const Vector<String> &p_stage_sources, const Vector<uint64_t> &p_dynamic_buffers, const String &p_shader_name = String());
	static PackedByteArray save_shader_cache_bytes(const LocalVector<int> &p_variants, const Vector<Vector<uint8_t>> &p_variant_data);
	// Wraps the bytes of a cache file in one Zstandard frame; _load_from_cache() reads either form. For containers that
	// are not compressed themselves (WebGPU's WGSL), whose variants repeat nearly all of each other's text. Returns the
	// input when compressing does not make it smaller.
	static PackedByteArray compress_shader_cache_bytes(const PackedByteArray &p_bytes);
	// Reads a compressed cache file from right after its magic. Empty when it is damaged.
	static PackedByteArray decompress_shader_cache_file(const Ref<FileAccess> &p_file);

	Vector<String> version_build_variant_stage_sources(RID p_version, int p_variant);
	RenderingServerTypes::ShaderNativeSourceCode version_get_native_source_code(RID p_version);
	String version_get_cache_file_relative_path(RID p_version, int p_group, const String &p_api_name);

	// A short, human-readable descriptor of what a version *is* (which material's
	// generated code it holds), for diagnosing a bake gap. A version is identified
	// everywhere else only by a SHA1 of its code, which says nothing about which
	// material produced it -- so a version present at runtime but missing from the
	// bake cannot otherwise be named. Verbose-only. See TASKS.md Task 34.
	String version_get_debug_fingerprint(RID p_version);

	// Every version this shader currently holds, including the non-embedded ones
	// (material versions are created with version_create(false)). The shader baker
	// uses this to bake variants the engine has built but that no exported resource
	// or scene leads back to. See webgpu_notes/TASKS.md Task 34.
	LocalVector<RID> get_all_versions() const;

	struct DynamicBuffer {
		static uint64_t encode(uint32_t p_set_id, uint32_t p_binding) {
			return uint64_t(p_set_id) << 32ul | uint64_t(p_binding);
		}
	};

	// Dynamic Buffers specifies Which buffers will be persistent/dynamic when used.
	// See DynamicBuffer::encode. We need this argument because SPIR-V does not distinguish between a
	// uniform buffer and a dynamic uniform buffer. At shader level they're the same thing, but the PSO
	// is created slightly differently and they're bound differently.
	// On D3D12 the Root Layout is also different.
	void initialize(const Vector<String> &p_variant_defines, const String &p_general_defines = "", const Vector<RD::PipelineImmutableSampler> &p_immutable_samplers = Vector<RD::PipelineImmutableSampler>(), const Vector<uint64_t> &p_dynamic_buffers = Vector<uint64_t>());
	void initialize(const Vector<VariantDefine> &p_variant_defines, const String &p_general_defines = "", const Vector<RD::PipelineImmutableSampler> &p_immutable_samplers = Vector<RD::PipelineImmutableSampler>(), const Vector<uint64_t> &p_dynamic_buffers = Vector<uint64_t>());

	virtual ~ShaderRD();
};
