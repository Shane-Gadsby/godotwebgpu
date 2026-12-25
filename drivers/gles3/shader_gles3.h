/**************************************************************************/
/*  shader_gles3.h                                                        */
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

#ifdef GLES3_ENABLED

#include "core/templates/a_hash_map.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid_owner.h"
#include "servers/rendering/rendering_server_types.h"

#include <platform_gl.h>

class StringBuilder;

class ShaderGLES3 {
public:
	struct TextureUniformData {
		StringName name;
		int array_size;
	};

protected:
	struct TexUnitPair {
		const char *name;
		int index;
	};

	struct UBOPair {
		const char *name;
		int index;
	};

	struct Specialization {
		const char *name;
		bool default_value = false;
	};

	struct Feedback {
		const char *name;
		uint64_t specialization;
	};

	// Open to ShaderWarmupGLES3, which lists the programs a game compiles and compiles them ahead of it.
public:
	//versions
	CharString general_defines;

	// A version is a high-level construct which is a combination of built-in and user-defined shader code, Each user-created Shader makes one version
	// Variants use #ifdefs to toggle behavior on and off to change behavior of the shader
	// All variants are compiled each time a new version is created
	// Specializations use #ifdefs to toggle behavior on and off for performance, on supporting hardware, they will compile a version with everything enabled, and then compile more copies to improve performance
	// Use specializations to enable and disabled advanced features, use variants to toggle behavior when different data may be used (e.g. using a samplerArray vs a sampler, or doing a depth prepass vs a color pass)
	struct Version {
		LocalVector<TextureUniformData> texture_uniforms;
		CharString uniforms;
		CharString vertex_globals;
		CharString fragment_globals;
		HashMap<StringName, CharString> code_sections;
		Vector<CharString> custom_defines;

		struct Specialization {
			GLuint id;
			GLuint vert_id;
			GLuint frag_id;
			LocalVector<GLint> uniform_location;
			// What `version_set_uniform()` last wrote to each uniform of this program (a program keeps its uniform values), so
			// setting the value it already has costs no GL call. A uniform call is the most expensive per-draw call on WebGL:
			// the browser re-uploads the program's whole default uniform block when one changes.
			struct UniformShadow {
				uint32_t value[4];
				uint8_t count = 0; // Words held in `value`; 0 when nothing is known.
			};
			LocalVector<UniformShadow> uniform_shadow;
			LocalVector<GLint> texture_uniform_locations;
			bool build_queued = false;
			bool ok = false;
			// Compile and link were issued but their results have not been read yet (`_compile_begin()`).
			bool pending = false;
			Specialization() {
				id = 0;
				vert_id = 0;
				frag_id = 0;
			}
		};

		// The programs built from one piece of code. Versions with the same key (materials that differ only in render
		// state, which have their own Shader resources) share one set, which goes when its last version lets go.
		struct Programs {
			LocalVector<AHashMap<uint64_t, Specialization>> variants;
			String key;
			uint32_t users = 0;
			// The native program cache: the file's name, and whether programs were built since it was last written.
			String cache_sha1;
			ShaderGLES3 *cache_owner = nullptr;
			bool cache_dirty = false;
		};
		Programs *programs = nullptr; // Null until the version is first needed (`_acquire_programs()`).

		// Identity of the code this version was built from (`_version_get_key()`), computed on demand. Only compared
		// between runs by `ShaderWarmupGLES3`, which lists the shader variants a project uses.
		String key;
		bool key_valid = false;
	};

	// Every version's programs, by `_version_get_key()`.
	HashMap<String, Version::Programs *> shared_programs;
	Version::Programs *_acquire_programs(Version *p_version);

	void _get_uniform_locations(Version::Specialization &spec, Version *p_version);
	void _compile_specialization(Version::Specialization &spec, uint32_t p_variant, Version *p_version, uint64_t p_specialization);
	// A compile in two halves: `_compile_begin()` hands the sources to the driver and links without reading anything
	// back, `_compile_finish()` reads the results. Between them a browser can compile in parallel, and a caller can
	// start many programs before it waits for the first.
	void _compile_begin(Version::Specialization &spec, uint32_t p_variant, Version *p_version, uint64_t p_specialization);
	void _compile_finish(Version::Specialization &spec, uint32_t p_variant, Version *p_version, uint64_t p_specialization);
	// True once the driver is done with a begun program, so `_compile_finish()` will not wait (always true without
	// KHR_parallel_shader_compile).
	bool _compile_is_complete(const Version::Specialization &spec) const;
	void _delete_specialization(Version::Specialization &spec);
	String _version_get_key(Version *p_version);
	// Set while a run is recorded (`--gl-shader-record`): every program the game binds is listed.
	static inline bool record_binds = false;
	void _record_bind(Version *p_version, uint32_t p_variant, uint64_t p_specialization);
	// A program compiled on the spot because nothing warmed it: counted and timed.
	uint64_t _miss_begin(Version *p_version, uint32_t p_variant, uint64_t p_specialization);
	void _miss_end(uint32_t p_variant, uint64_t p_specialization, uint64_t p_begin);

	void _clear_version(Version *p_version);
	void _initialize_version(Version *p_version);

	RID_Owner<Version, true> version_owner;

	struct StageTemplate {
		struct Chunk {
			enum Type {
				TYPE_MATERIAL_UNIFORMS,
				TYPE_VERTEX_GLOBALS,
				TYPE_FRAGMENT_GLOBALS,
				TYPE_CODE,
				TYPE_TEXT
			};

			Type type;
			StringName code;
			CharString text;
		};
		LocalVector<Chunk> chunks;
	};

	String name;

	String base_sha256;

	static String shader_cache_dir;
	static bool shader_cache_cleanup_on_start;
	static bool shader_cache_save_compressed;
	static bool shader_cache_save_compressed_zstd;
	static bool shader_cache_save_debug;
	bool shader_cache_dir_valid = false;

	GLint max_image_units = 0;

	enum StageType {
		STAGE_TYPE_VERTEX,
		STAGE_TYPE_FRAGMENT,
		STAGE_TYPE_MAX,
	};

	StageTemplate stage_templates[STAGE_TYPE_MAX];

	// The source of one stage as the pieces `glShaderSource()` takes: what is stored is pointed at, not copied, and
	// only the few lines that depend on the program are written here.
	struct SourcePieces {
		CharString defines;
		CharString prelude;
		LocalVector<const char *> strings;
		LocalVector<GLint> lengths;

		void add(const char *p_string, int p_length) {
			if (p_length > 0) {
				strings.push_back(p_string);
				lengths.push_back(p_length);
			}
		}
		void add(const CharString &p_string) { add(p_string.get_data(), p_string.length()); }
	};
	void _get_variant_source(SourcePieces &r_source, uint32_t p_variant, const Version *p_version, StageType p_stage_type, uint64_t p_specialization);
	// The same source joined into one string, for error messages and `version_get_native_source_code()`.
	void _build_variant_code(StringBuilder &p_builder, uint32_t p_variant, const Version *p_version, StageType p_stage_type, uint64_t p_specialization);

	void _add_stage(const char *p_code, StageType p_stage_type);

	String _version_get_sha1(Version *p_version) const;
	bool _load_from_cache(Version *p_version);
	void _save_to_cache(Version::Programs *p_programs);
	void _mark_cache_dirty(Version *p_version);
	static inline LocalVector<Version::Programs *> dirty_programs;

	const char **uniform_names = nullptr;
	int uniform_count = 0;
	const UBOPair *ubo_pairs = nullptr;
	int ubo_count = 0;
	const Feedback *feedbacks;
	int feedback_count = 0;
	const TexUnitPair *texunit_pairs = nullptr;
	int texunit_pair_count = 0;
	int specialization_count = 0;
	const Specialization *specializations = nullptr;
	uint64_t specialization_default_mask = 0;
	const char **variant_defines = nullptr;
	int variant_count = 0;

	int base_texture_index = 0;
	Version::Specialization *current_shader = nullptr;

protected:
	ShaderGLES3();
	// Decompresses the shader code embedded in the headers generated by `gles3_builders.py`.
	static CharString _decompress_code(const uint8_t *p_compressed, int p_compressed_size, int p_size);
	void _setup(const char *p_vertex_code, const char *p_fragment_code, const char *p_name, int p_uniform_count, const char **p_uniform_names, int p_ubo_count, const UBOPair *p_ubos, int p_feedback_count, const Feedback *p_feedback, int p_texture_count, const TexUnitPair *p_tex_units, int p_specialization_count, const Specialization *p_specializations, int p_variant_count, const char **p_variants);

	_FORCE_INLINE_ bool _version_bind_shader(RID p_version, int p_variant, uint64_t p_specialization) {
		ERR_FAIL_INDEX_V(p_variant, variant_count, false);

		Version *version = version_owner.get_or_null(p_version);
		ERR_FAIL_NULL_V(version, false);

		if (!version->programs || version->programs->variants.is_empty()) {
			_initialize_version(version); //may lack initialization
		}
		LocalVector<AHashMap<uint64_t, Version::Specialization>> &variants = version->programs->variants;

		if (record_binds) {
			_record_bind(version, p_variant, p_specialization);
		}

		Version::Specialization *spec = variants[p_variant].getptr(p_specialization);
		if (!spec) {
			if (false) {
				// Queue load this specialization and use defaults in the meantime (TODO)

				spec = variants[p_variant].getptr(specialization_default_mask);
			} else {
				// Compile on the spot
				const uint64_t miss_begin = _miss_begin(version, p_variant, p_specialization);
				Version::Specialization s;
				_compile_specialization(s, p_variant, version, p_specialization);
				_miss_end(p_variant, p_specialization, miss_begin);
				variants[p_variant].insert(p_specialization, s);
				spec = variants[p_variant].getptr(p_specialization);
				if (shader_cache_dir_valid) {
					_mark_cache_dirty(version);
				}
			}
		} else if (spec->build_queued) {
			// Still queued, wait
			spec = variants[p_variant].getptr(specialization_default_mask);
			p_specialization = specialization_default_mask;
		}

		if (spec && spec->pending) {
			// Started when the version was initialized, read now that the program is needed.
			_compile_finish(*spec, p_variant, version, p_specialization);
		}

		if (!spec || !spec->ok) {
			WARN_PRINT_ONCE("shader failed to compile, unable to bind shader.");
			return false;
		}

		use_program(spec->id);
		current_shader = spec;
		return true;
	}

	// `glUseProgram()` for every program this class binds. Skips the call when the program is already current.
	static GLuint current_program;

public:
	static _FORCE_INLINE_ void use_program(GLuint p_program) {
		if (current_program != p_program) {
			current_program = p_program;
			glUseProgram(p_program);
		}
	}

protected:
	// The uniform's location, and the specialization that holds its shadow value. -1 if there is none.
	_FORCE_INLINE_ int _version_get_uniform_shadowed(int p_which, RID p_version, int p_variant, uint64_t p_specialization, Version::Specialization *&r_spec) {
		ERR_FAIL_INDEX_V(p_which, uniform_count, -1);
		Version *version = version_owner.get_or_null(p_version);
		ERR_FAIL_NULL_V(version, -1);
		ERR_FAIL_NULL_V(version->programs, -1);
		ERR_FAIL_INDEX_V(p_variant, int(version->programs->variants.size()), -1);
		Version::Specialization *spec = version->programs->variants[p_variant].getptr(p_specialization);
		ERR_FAIL_NULL_V(spec, -1);
		if (spec->pending) {
			_compile_finish(*spec, p_variant, version, p_specialization);
		}
		ERR_FAIL_INDEX_V(p_which, int(spec->uniform_location.size()), -1);
		r_spec = spec;
		return spec->uniform_location[p_which];
	}

	// True if the uniform already holds these words (nothing to send). Otherwise remembers them: the caller sends them.
	// Only when the program is the current one, which is where `glUniform*()` writes.
	static _FORCE_INLINE_ bool _uniform_unchanged(Version::Specialization *p_spec, int p_which, const uint32_t *p_words, int p_count) {
		if (p_spec->id != current_program || p_which >= int(p_spec->uniform_shadow.size())) {
			return false;
		}
		Version::Specialization::UniformShadow &shadow = p_spec->uniform_shadow[p_which];
		if (shadow.count == p_count && memcmp(shadow.value, p_words, p_count * sizeof(uint32_t)) == 0) {
			return true;
		}
		memcpy(shadow.value, p_words, p_count * sizeof(uint32_t));
		shadow.count = p_count;
		return false;
	}

	_FORCE_INLINE_ int _version_get_uniform(int p_which, RID p_version, int p_variant, uint64_t p_specialization) {
		ERR_FAIL_INDEX_V(p_which, uniform_count, -1);
		Version *version = version_owner.get_or_null(p_version);
		ERR_FAIL_NULL_V(version, -1);
		ERR_FAIL_NULL_V(version->programs, -1);
		ERR_FAIL_INDEX_V(p_variant, int(version->programs->variants.size()), -1);
		Version::Specialization *spec = version->programs->variants[p_variant].getptr(p_specialization);
		ERR_FAIL_NULL_V(spec, -1);
		if (spec->pending) {
			_compile_finish(*spec, p_variant, version, p_specialization);
		}
		ERR_FAIL_INDEX_V(p_which, int(spec->uniform_location.size()), -1);
		return spec->uniform_location[p_which];
	}

	virtual void _init() = 0;

public:
	RID version_create();

	void version_set_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_vertex_globals, const String &p_fragment_globals, const Vector<String> &p_custom_defines, const LocalVector<ShaderGLES3::TextureUniformData> &p_texture_uniforms, bool p_initialize = false);

	bool version_is_valid(RID p_version);

	// Hands every variant of a version to the driver now, for a program the game is sure to need. On the web the results are
	// not read here: each program is read when it is first bound (`_version_bind_shader()`), so the browser compiles them in
	// parallel while the engine goes on with its start-up. Elsewhere it compiles and reads them all, then binds `p_variant`,
	// as a plain `version_bind_shader()` does.
	void version_initialize(RID p_version, int p_variant = 0, uint64_t p_specialization = 0);
	// Starts the compiles of a version the game will probably use, early, so a browser compiles them while the engine
	// starts up. Nothing is read, and nothing happens off the web (where a version compiles at its first bind).
	void version_begin_compile(RID p_version);

	bool version_free(RID p_version);

	// Writes the program cache files of the versions that built programs since the last call (native builds).
	static void flush_shader_cache();
	static void set_shader_cache_dir(const String &p_dir);
	static void set_shader_cache_save_compressed(bool p_enable);
	static void set_shader_cache_save_compressed_zstd(bool p_enable);
	static void set_shader_cache_save_debug(bool p_enable);

	RenderingServerTypes::ShaderNativeSourceCode version_get_native_source_code(RID p_version);

	void initialize(const String &p_general_defines = "", int p_base_texture_index = 0);
	const String &get_name() const { return name; }
	virtual ~ShaderGLES3();
};

#endif // GLES3_ENABLED
