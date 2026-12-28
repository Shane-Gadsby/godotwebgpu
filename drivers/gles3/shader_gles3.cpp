/**************************************************************************/
/*  shader_gles3.cpp                                                      */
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

#include "shader_gles3.h"

#ifdef GLES3_ENABLED

#include "core/io/compression.h"
#include "core/io/dir_access.h"
#include "core/string/string_builder.h"
#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/shader_warmup_gles3.h"
#include "drivers/gles3/storage/config.h"
#include "servers/rendering/rendering_server_default.h"

#ifndef WEB_ENABLED
#include "core/io/file_access.h"
#endif

static String _mkid(const String &p_id) {
	String id = "m_" + p_id.replace("__", "_dus_");
	return id.replace("__", "_dus_"); //doubleunderscore is reserved in glsl
}

void ShaderGLES3::_add_stage(const char *p_code, StageType p_stage_type) {
	Vector<String> lines = String::utf8(p_code).split("\n");

	String text;

	for (int i = 0; i < lines.size(); i++) {
		const String &l = lines[i];
		bool push_chunk = false;

		StageTemplate::Chunk chunk;

		if (l.begins_with("#GLOBALS")) {
			switch (p_stage_type) {
				case STAGE_TYPE_VERTEX:
					chunk.type = StageTemplate::Chunk::TYPE_VERTEX_GLOBALS;
					break;
				case STAGE_TYPE_FRAGMENT:
					chunk.type = StageTemplate::Chunk::TYPE_FRAGMENT_GLOBALS;
					break;
				default: {
				}
			}

			push_chunk = true;
		} else if (l.begins_with("#MATERIAL_UNIFORMS")) {
			chunk.type = StageTemplate::Chunk::TYPE_MATERIAL_UNIFORMS;
			push_chunk = true;
		} else if (l.begins_with("#CODE")) {
			chunk.type = StageTemplate::Chunk::TYPE_CODE;
			push_chunk = true;
			chunk.code = l.replace_first("#CODE", String()).remove_char(':').strip_edges().to_upper();
		} else {
			text += l + "\n";
		}

		if (push_chunk) {
			if (text != String()) {
				StageTemplate::Chunk text_chunk;
				text_chunk.type = StageTemplate::Chunk::TYPE_TEXT;
				text_chunk.text = text.utf8();
				stage_templates[p_stage_type].chunks.push_back(text_chunk);
				text = String();
			}
			stage_templates[p_stage_type].chunks.push_back(chunk);
		}
	}

	if (text != String()) {
		StageTemplate::Chunk text_chunk;
		text_chunk.type = StageTemplate::Chunk::TYPE_TEXT;
		text_chunk.text = text.utf8();
		stage_templates[p_stage_type].chunks.push_back(text_chunk);
	}
}

CharString ShaderGLES3::_decompress_code(const uint8_t *p_compressed, int p_compressed_size, int p_size) {
	CharString code;
	code.resize_uninitialized(p_size);
	const int64_t ret = Compression::decompress((uint8_t *)code.ptrw(), p_size, p_compressed, p_compressed_size, Compression::MODE_DEFLATE);
	ERR_FAIL_COND_V_MSG(ret != p_size, CharString(), "Embedded shader code is corrupt.");
	return code;
}

void ShaderGLES3::_setup(const char *p_vertex_code, const char *p_fragment_code, const char *p_name, int p_uniform_count, const char **p_uniform_names, int p_ubo_count, const UBOPair *p_ubos, int p_feedback_count, const Feedback *p_feedback, int p_texture_count, const TexUnitPair *p_tex_units, int p_specialization_count, const Specialization *p_specializations, int p_variant_count, const char **p_variants) {
	name = p_name;

	if (p_vertex_code) {
		_add_stage(p_vertex_code, STAGE_TYPE_VERTEX);
	}
	if (p_fragment_code) {
		_add_stage(p_fragment_code, STAGE_TYPE_FRAGMENT);
	}

	uniform_names = p_uniform_names;
	uniform_count = p_uniform_count;
	ubo_pairs = p_ubos;
	ubo_count = p_ubo_count;
	texunit_pairs = p_tex_units;
	texunit_pair_count = p_texture_count;
	specializations = p_specializations;
	specialization_count = p_specialization_count;
	specialization_default_mask = 0;
	for (int i = 0; i < specialization_count; i++) {
		if (specializations[i].default_value) {
			specialization_default_mask |= (uint64_t(1) << uint64_t(i));
		}
	}
	variant_defines = p_variants;
	variant_count = p_variant_count;
	feedbacks = p_feedback;
	feedback_count = p_feedback_count;

	StringBuilder tohash;
	tohash.append("[Vertex]");
	tohash.append(p_vertex_code ? String::utf8(p_vertex_code) : "");
	tohash.append("[Fragment]");
	tohash.append(p_fragment_code ? String::utf8(p_fragment_code) : "");

	tohash.append("[gl_implementation]");
	const String &vendor = String::utf8((const char *)glGetString(GL_VENDOR));
	tohash.append(vendor.is_empty() ? "unknown" : vendor);
	const String &renderer = String::utf8((const char *)glGetString(GL_RENDERER));
	tohash.append(renderer.is_empty() ? "unknown" : renderer);
	const String &version = String::utf8((const char *)glGetString(GL_VERSION));
	tohash.append(version.is_empty() ? "unknown" : version);

	base_sha256 = tohash.as_string().sha256_text();
}

RID ShaderGLES3::version_create() {
	//initialize() was never called
	ERR_FAIL_COND_V(variant_count == 0, RID());

	Version version;
	return version_owner.make_rid(version);
}

void ShaderGLES3::_get_variant_source(SourcePieces &r_source, uint32_t p_variant, const Version *p_version, StageType p_stage_type, uint64_t p_specialization) {
	{
		String defines;
		if (RasterizerUtilGLES3::is_gles_over_gl()) {
			defines += "#version 330\n";
			defines += "#define USE_GLES_OVER_GL\n";
		} else {
			defines += "#version 300 es\n";
		}

		if (GLES3::Config::get_singleton()->polyfill_half2float) {
			defines += "#define USE_HALF2FLOAT\n";
		}

		for (int i = 0; i < specialization_count; i++) {
			if (p_specialization & (uint64_t(1) << uint64_t(i))) {
				defines += "#define " + String(specializations[i].name) + "\n";
			}
		}
		if (p_version->uniforms.size()) {
			defines += "#define MATERIAL_UNIFORMS_USED\n";
		}
		for (const KeyValue<StringName, CharString> &E : p_version->code_sections) {
			defines += String("#define ") + String(E.key) + "_CODE_USED\n";
		}

		defines += "\n"; //make sure defines begin at newline
		r_source.defines = defines.utf8();
		r_source.add(r_source.defines);
	}

	r_source.add(general_defines);
	r_source.add(variant_defines[p_variant], strlen(variant_defines[p_variant]));
	r_source.add("\n", 1);
	for (int j = 0; j < p_version->custom_defines.size(); j++) {
		r_source.add(p_version->custom_defines[j]);
	}

	{
		String prelude = "\n"; //make sure defines begin at newline

		// Optional support for external textures.
		if (GLES3::Config::get_singleton()->external_texture_supported) {
			prelude += "#extension GL_OES_EGL_image_external : enable\n";
			prelude += "#extension GL_OES_EGL_image_external_essl3 : enable\n";
		} else {
			prelude += "#define samplerExternalOES sampler2D\n";
		}

		// gl_DrawID for WEBGL_multi_draw. Only asked for where the extension was found.
		if (p_stage_type == StageType::STAGE_TYPE_VERTEX) {
			prelude += "#ifdef USE_MULTI_DRAW\n";
			prelude += "#extension GL_ANGLE_multi_draw : require\n";
			prelude += "#endif\n";
		}

		// Insert multiview extension loading, because it needs to appear before
		// any non-preprocessor code (like the "precision highp..." lines below).
		prelude += "#ifdef USE_MULTIVIEW\n";
		if (GLES3::Config::get_singleton()->multiview_supported) {
			prelude += "#if defined(GL_OVR_multiview2)\n";
			prelude += "#extension GL_OVR_multiview2 : require\n";
			prelude += "#elif defined(GL_OVR_multiview)\n";
			prelude += "#extension GL_OVR_multiview : require\n";
			prelude += "#endif\n";
			if (p_stage_type == StageType::STAGE_TYPE_VERTEX) {
				prelude += "layout(num_views=2) in;\n";
			}
			prelude += "#define ViewIndex gl_ViewID_OVR\n";
		} else {
			prelude += "#define EMULATE_MULTIVIEW\n";
		}
		prelude += "#define MAX_VIEWS 2\n";
		prelude += "#else\n";
		prelude += "#define ViewIndex uint(0)\n";
		prelude += "#define MAX_VIEWS 1\n";
		prelude += "#endif\n";

		// Default to highp precision unless specified otherwise.
		prelude += "precision highp float;\n";
		prelude += "precision highp int;\n";
		if (!RasterizerUtilGLES3::is_gles_over_gl()) {
			prelude += "precision highp sampler2D;\n";
			prelude += "precision highp samplerCube;\n";
			prelude += "precision highp sampler2DArray;\n";
			prelude += "precision highp sampler3D;\n";
		}
		r_source.prelude = prelude.utf8();
		r_source.add(r_source.prelude);
	}

	const StageTemplate &stage_template = stage_templates[p_stage_type];
	for (uint32_t i = 0; i < stage_template.chunks.size(); i++) {
		const StageTemplate::Chunk &chunk = stage_template.chunks[i];
		switch (chunk.type) {
			case StageTemplate::Chunk::TYPE_MATERIAL_UNIFORMS: {
				r_source.add(p_version->uniforms); //uniforms (same for vertex and fragment)
			} break;
			case StageTemplate::Chunk::TYPE_VERTEX_GLOBALS: {
				r_source.add(p_version->vertex_globals); // vertex globals
			} break;
			case StageTemplate::Chunk::TYPE_FRAGMENT_GLOBALS: {
				r_source.add(p_version->fragment_globals); // fragment globals
			} break;
			case StageTemplate::Chunk::TYPE_CODE: {
				const CharString *code = p_version->code_sections.getptr(chunk.code);
				if (code) {
					r_source.add(*code);
				}
			} break;
			case StageTemplate::Chunk::TYPE_TEXT: {
				r_source.add(chunk.text);
			} break;
		}
	}
}

void ShaderGLES3::_build_variant_code(StringBuilder &builder, uint32_t p_variant, const Version *p_version, StageType p_stage_type, uint64_t p_specialization) {
	SourcePieces source;
	_get_variant_source(source, p_variant, p_version, p_stage_type, p_specialization);
	for (uint32_t i = 0; i < source.strings.size(); i++) {
		builder.append(String::utf8(source.strings[i], source.lengths[i]));
	}
}

static void _display_error_with_code(const String &p_error, const String &p_code) {
	int line = 1;
	Vector<String> lines = p_code.split("\n");

	for (int j = 0; j < lines.size(); j++) {
		print_line(itos(line) + ": " + lines[j]);
		line++;
	}

	ERR_PRINT(p_error);
}

GLuint ShaderGLES3::current_program = 0;

void ShaderGLES3::_get_uniform_locations(Version::Specialization &spec, Version *p_version) {
	use_program(spec.id);

	spec.uniform_location.resize(uniform_count);
	spec.uniform_shadow.clear();
	spec.uniform_shadow.resize(uniform_count);
	for (int i = 0; i < uniform_count; i++) {
		spec.uniform_location[i] = glGetUniformLocation(spec.id, uniform_names[i]);
	}

	for (int i = 0; i < texunit_pair_count; i++) {
		GLint loc = glGetUniformLocation(spec.id, texunit_pairs[i].name);
		if (loc >= 0) {
			if (texunit_pairs[i].index < 0) {
				glUniform1i(loc, max_image_units + texunit_pairs[i].index);
			} else {
				glUniform1i(loc, texunit_pairs[i].index);
			}
		}
	}

	for (int i = 0; i < ubo_count; i++) {
		GLint loc = glGetUniformBlockIndex(spec.id, ubo_pairs[i].name);
		if (loc >= 0) {
			glUniformBlockBinding(spec.id, loc, ubo_pairs[i].index);
		}
	}
	// textures
	int texture_index = 0;
	for (uint32_t i = 0; i < p_version->texture_uniforms.size(); i++) {
		String native_uniform_name = _mkid(p_version->texture_uniforms[i].name);
		GLint location = glGetUniformLocation(spec.id, (native_uniform_name).ascii().get_data());
		Vector<int32_t> texture_uniform_bindings;
		int texture_count = p_version->texture_uniforms[i].array_size;
		for (int j = 0; j < texture_count; j++) {
			texture_uniform_bindings.append(texture_index + base_texture_index);
			texture_index++;
		}
		glUniform1iv(location, texture_uniform_bindings.size(), texture_uniform_bindings.ptr());
	}

	use_program(0);
}

void ShaderGLES3::_compile_specialization(Version::Specialization &spec, uint32_t p_variant, Version *p_version, uint64_t p_specialization) {
	_compile_begin(spec, p_variant, p_version, p_specialization);
	_compile_finish(spec, p_variant, p_version, p_specialization);
}

void ShaderGLES3::_compile_begin(Version::Specialization &spec, uint32_t p_variant, Version *p_version, uint64_t p_specialization) {
	spec.id = glCreateProgram();
	spec.ok = false;
	spec.pending = true;

	const StageType stages[2] = { STAGE_TYPE_VERTEX, STAGE_TYPE_FRAGMENT };
	for (int i = 0; i < 2; i++) {
		SourcePieces source;
		_get_variant_source(source, p_variant, p_version, stages[i], p_specialization);

		GLuint &shader_id = stages[i] == STAGE_TYPE_VERTEX ? spec.vert_id : spec.frag_id;
		shader_id = glCreateShader(stages[i] == STAGE_TYPE_VERTEX ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
		glShaderSource(shader_id, source.strings.size(), source.strings.ptr(), source.lengths.ptr());
		glCompileShader(shader_id);
	}

	glAttachShader(spec.id, spec.frag_id);
	glAttachShader(spec.id, spec.vert_id);

	// If feedback exists, set it up.

	if (feedback_count) {
		Vector<const char *> feedback;
		for (int i = 0; i < feedback_count; i++) {
			if (feedbacks[i].specialization == 0 || (feedbacks[i].specialization & p_specialization)) {
				// Specialization for this feedback is enabled
				feedback.push_back(feedbacks[i].name);
			}
		}

		if (feedback.size()) {
			glTransformFeedbackVaryings(spec.id, feedback.size(), feedback.ptr(), GL_INTERLEAVED_ATTRIBS);
		}
	}

	glLinkProgram(spec.id);
}

#ifndef GL_COMPLETION_STATUS_KHR
#define GL_COMPLETION_STATUS_KHR 0x91B1
#endif

bool ShaderGLES3::_compile_is_complete(const Version::Specialization &spec) const {
#ifdef WEB_ENABLED
	if (GLES3::Config::get_singleton()->parallel_shader_compile_supported) {
		GLint complete = 0;
		glGetProgramiv(spec.id, GL_COMPLETION_STATUS_KHR, &complete);
		return complete != 0;
	}
#endif
	return true;
}

void ShaderGLES3::_delete_specialization(Version::Specialization &spec) {
	if (spec.vert_id) {
		glDeleteShader(spec.vert_id);
	}
	if (spec.frag_id) {
		glDeleteShader(spec.frag_id);
	}
	if (spec.id) {
		// Chrome goes on asking a program it is linking whether it is done: deleted now, each question prints
		// "glGetProgramiv: Program object expected" and leaves a GL error.
		if (spec.pending && !_compile_is_complete(spec)) {
			linking_programs.push_back(spec.id);
		} else {
			glDeleteProgram(spec.id);
		}
	}
	spec.id = 0;
	spec.vert_id = 0;
	spec.frag_id = 0;
	spec.ok = false;
	spec.pending = false;
}

void ShaderGLES3::delete_linked_programs() {
#ifdef WEB_ENABLED
	for (uint32_t i = 0; i < linking_programs.size();) {
		GLint complete = 0;
		glGetProgramiv(linking_programs[i], GL_COMPLETION_STATUS_KHR, &complete);
		if (complete) {
			glDeleteProgram(linking_programs[i]);
			linking_programs.remove_at_unordered(i);
		} else {
			i++;
		}
	}
#endif
}

void ShaderGLES3::_compile_finish(Version::Specialization &spec, uint32_t p_variant, Version *p_version, uint64_t p_specialization) {
	spec.pending = false;
	GLint status;

	// Only the link status is asked: a shader that does not compile does not link, and each status question of a shader
	// object waits for that object in a browser.
	glGetProgramiv(spec.id, GL_LINK_STATUS, &status);
	if (status == GL_FALSE) {
		const StageType stages[2] = { STAGE_TYPE_VERTEX, STAGE_TYPE_FRAGMENT };
		for (int i = 0; i < 2; i++) {
			const bool is_vertex = stages[i] == STAGE_TYPE_VERTEX;
			const GLuint shader_id = is_vertex ? spec.vert_id : spec.frag_id;
			glGetShaderiv(shader_id, GL_COMPILE_STATUS, &status);
			if (status != GL_FALSE) {
				continue;
			}

			GLsizei iloglen;
			glGetShaderiv(shader_id, GL_INFO_LOG_LENGTH, &iloglen);

			if (iloglen < 0) {
				_delete_specialization(spec);
				ERR_PRINT(is_vertex ? "No OpenGL vertex shader compiler log." : "No OpenGL fragment shader compiler log.");
			} else {
				if (iloglen == 0) {
					iloglen = 4096; // buggy driver (Adreno 220+)
				}

				char *ilogmem = (char *)Memory::alloc_static_zeroed(iloglen + 1);
				glGetShaderInfoLog(shader_id, iloglen, &iloglen, ilogmem);

				String err_string = name + (is_vertex ? ": Vertex shader compilation failed:\n" : ": Fragment shader compilation failed:\n");

				err_string += ilogmem;

				// The source is rebuilt for the message: only a failure needs it.
				StringBuilder builder;
				_build_variant_code(builder, p_variant, p_version, stages[i], p_specialization);
				_display_error_with_code(err_string, builder.as_string());

				Memory::free_static(ilogmem);
				_delete_specialization(spec);
			}

			ERR_FAIL();
		}

		GLsizei iloglen;
		glGetProgramiv(spec.id, GL_INFO_LOG_LENGTH, &iloglen);

		if (iloglen < 0) {
			_delete_specialization(spec);

			ERR_PRINT("No OpenGL program link log. Something is wrong.");
			ERR_FAIL();
		}

		if (iloglen == 0) {
			iloglen = 4096; // buggy driver (Adreno 220+)
		}

		char *ilogmem = (char *)Memory::alloc_static(iloglen + 1);
		ilogmem[iloglen] = '\0';
		glGetProgramInfoLog(spec.id, iloglen, &iloglen, ilogmem);

		String err_string = name + ": Program linking failed:\n";

		err_string += ilogmem;

		_display_error_with_code(err_string, String());

		Memory::free_static(ilogmem);
		_delete_specialization(spec);

		ERR_FAIL();
	}

	// A linked program no longer needs its shader objects, and a browser keeps each one's source and translation.
	glDetachShader(spec.id, spec.vert_id);
	glDetachShader(spec.id, spec.frag_id);
	glDeleteShader(spec.vert_id);
	glDeleteShader(spec.frag_id);
	spec.vert_id = 0;
	spec.frag_id = 0;

	_get_uniform_locations(spec, p_version);

	spec.ok = true;
}

RenderingServerTypes::ShaderNativeSourceCode ShaderGLES3::version_get_native_source_code(RID p_version) {
	Version *version = version_owner.get_or_null(p_version);
	RenderingServerTypes::ShaderNativeSourceCode source_code;
	ERR_FAIL_NULL_V(version, source_code);

	source_code.versions.resize(variant_count);

	for (int i = 0; i < source_code.versions.size(); i++) {
		//vertex stage

		{
			StringBuilder builder;
			_build_variant_code(builder, i, version, STAGE_TYPE_VERTEX, specialization_default_mask);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "vertex";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}

		//fragment stage
		{
			StringBuilder builder;
			_build_variant_code(builder, i, version, STAGE_TYPE_FRAGMENT, specialization_default_mask);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "fragment";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}
	}

	return source_code;
}

String ShaderGLES3::_version_get_sha1(Version *p_version) const {
	StringBuilder hash_build;

	hash_build.append("[uniforms]");
	hash_build.append(p_version->uniforms.get_data());
	hash_build.append("[vertex_globals]");
	hash_build.append(p_version->vertex_globals.get_data());
	hash_build.append("[fragment_globals]");
	hash_build.append(p_version->fragment_globals.get_data());

	Vector<StringName> code_sections;
	for (const KeyValue<StringName, CharString> &E : p_version->code_sections) {
		code_sections.push_back(E.key);
	}
	code_sections.sort_custom<StringName::AlphCompare>();

	for (int i = 0; i < code_sections.size(); i++) {
		hash_build.append(String("[code:") + String(code_sections[i]) + "]");
		hash_build.append(p_version->code_sections[code_sections[i]].get_data());
	}
	for (int i = 0; i < p_version->custom_defines.size(); i++) {
		hash_build.append("[custom_defines:" + itos(i) + "]");
		hash_build.append(p_version->custom_defines[i].get_data());
	}
	if (RasterizerUtilGLES3::is_gles_over_gl()) {
		hash_build.append("[gl]");
	} else {
		hash_build.append("[gles]");
	}

	return hash_build.as_string().sha1_text();
}

// What a version was built from, as a short text: the same code and defines give the same key in every run, on every
// machine, and the GL flavour is not part of it. ShaderWarmupGLES3 uses it to find the versions a list was made for.
String ShaderGLES3::_version_get_key(Version *p_version) {
	if (p_version->key_valid) {
		return p_version->key;
	}
	StringBuilder hash_build;

	hash_build.append("[uniforms]");
	hash_build.append(p_version->uniforms.get_data());
	hash_build.append("[vertex_globals]");
	hash_build.append(p_version->vertex_globals.get_data());
	hash_build.append("[fragment_globals]");
	hash_build.append(p_version->fragment_globals.get_data());

	Vector<StringName> code_sections;
	for (const KeyValue<StringName, CharString> &E : p_version->code_sections) {
		code_sections.push_back(E.key);
	}
	code_sections.sort_custom<StringName::AlphCompare>();

	for (int i = 0; i < code_sections.size(); i++) {
		hash_build.append(String("[code:") + String(code_sections[i]) + "]");
		hash_build.append(p_version->code_sections[code_sections[i]].get_data());
	}
	for (int i = 0; i < p_version->custom_defines.size(); i++) {
		hash_build.append("[custom_defines:" + itos(i) + "]");
		hash_build.append(p_version->custom_defines[i].get_data());
	}
	for (uint32_t i = 0; i < p_version->texture_uniforms.size(); i++) {
		hash_build.append("[texture:" + String(p_version->texture_uniforms[i].name) + ":" + itos(p_version->texture_uniforms[i].array_size) + "]");
	}

	p_version->key = hash_build.as_string().sha1_text();
	p_version->key_valid = true;
	return p_version->key;
}

void ShaderGLES3::_remember_bind(Version *p_version, uint32_t p_variant, uint64_t p_specialization) {
	ShaderWarmupGLES3::remember_bind(this, p_version, p_variant, p_specialization);
}

void ShaderGLES3::_record_bind(Version *p_version, uint32_t p_variant, uint64_t p_specialization) {
	ShaderWarmupGLES3::record_bind(this, p_version, p_variant, p_specialization);
}

uint64_t ShaderGLES3::_miss_begin(Version *p_version, uint32_t p_variant, uint64_t p_specialization) {
	return ShaderWarmupGLES3::miss_begin();
}

void ShaderGLES3::_miss_end(uint32_t p_variant, uint64_t p_specialization, uint64_t p_begin) {
	ShaderWarmupGLES3::miss_end(this, p_variant, p_specialization, p_begin);
}

#ifndef WEB_ENABLED // not supported in webgl
static const char *shader_file_header = "GLSC";
static const uint32_t cache_file_version = 3;
#endif

bool ShaderGLES3::_load_from_cache(Version *p_version) {
#ifdef WEB_ENABLED // not supported in webgl
	return false;
#else
#if !defined(ANDROID_ENABLED) && !defined(IOS_ENABLED)
	if (RasterizerUtilGLES3::is_gles_over_gl() && (glProgramBinary == nullptr)) { // ARB_get_program_binary extension not available.
		return false;
	}
#endif
	String sha1 = _version_get_sha1(p_version);
	String path = shader_cache_dir.path_join(name).path_join(base_sha256).path_join(sha1) + ".cache";

	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	if (f.is_null()) {
		return false;
	}

	char header[5] = {};
	f->get_buffer((uint8_t *)header, 4);
	ERR_FAIL_COND_V(header != String(shader_file_header), false);

	uint32_t file_version = f->get_32();
	if (file_version != cache_file_version) {
		return false; // wrong version
	}

	int cache_variant_count = static_cast<int>(f->get_32());
	ERR_FAIL_COND_V_MSG(cache_variant_count != variant_count, false, "shader cache variant count mismatch, expected " + itos(variant_count) + " got " + itos(cache_variant_count)); //should not happen but check

	LocalVector<AHashMap<uint64_t, Version::Specialization>> variants;
	// A file that fails part way (a driver update invalidates every binary at once) leaves no programs behind.
	const auto drop_loaded = [&variants](const AHashMap<uint64_t, Version::Specialization> &p_partial) {
		for (const KeyValue<uint64_t, Version::Specialization> &kv : p_partial) {
			glDeleteProgram(kv.value.id);
		}
		for (const AHashMap<uint64_t, Version::Specialization> &loaded : variants) {
			for (const KeyValue<uint64_t, Version::Specialization> &kv : loaded) {
				glDeleteProgram(kv.value.id);
			}
		}
		// The deleted programs' names can be given out again.
		current_program = 0;
		glUseProgram(0);
	};
	for (int i = 0; i < cache_variant_count; i++) {
		uint32_t cache_specialization_count = f->get_32();
		AHashMap<uint64_t, Version::Specialization> variant;
		for (uint32_t j = 0; j < cache_specialization_count; j++) {
			uint64_t specialization_key = f->get_64();
			uint32_t variant_size = f->get_32();
			if (variant_size == 0) {
				continue;
			}
			uint32_t variant_format = f->get_32();
			Vector<uint8_t> variant_bytes;
			variant_bytes.resize(variant_size);

			uint32_t br = f->get_buffer(variant_bytes.ptrw(), variant_size);

			if (br != variant_size) {
				drop_loaded(variant);
				ERR_FAIL_V(false);
			}

			Version::Specialization specialization;

			specialization.id = glCreateProgram();
			if (feedback_count) {
				Vector<const char *> feedback;
				for (int feedback_index = 0; feedback_index < feedback_count; feedback_index++) {
					if (feedbacks[feedback_index].specialization == 0 || (feedbacks[feedback_index].specialization & specialization_key)) {
						// Specialization for this feedback is enabled.
						feedback.push_back(feedbacks[feedback_index].name);
					}
				}

				if (!feedback.is_empty()) {
					glTransformFeedbackVaryings(specialization.id, feedback.size(), feedback.ptr(), GL_INTERLEAVED_ATTRIBS);
				}
			}
			glProgramBinary(specialization.id, variant_format, variant_bytes.ptr(), variant_bytes.size());

			GLint link_status = 0;
			glGetProgramiv(specialization.id, GL_LINK_STATUS, &link_status);
			if (link_status != GL_TRUE) {
				WARN_PRINT_ONCE("Failed to load cached shader, recompiling.");
				glDeleteProgram(specialization.id);
				drop_loaded(variant);
				return false;
			}

			_get_uniform_locations(specialization, p_version);

			specialization.ok = true;

			variant.insert(specialization_key, specialization);
		}
		variants.push_back(std::move(variant));
	}
	p_version->programs->variants = variants;

	return true;
#endif // WEB_ENABLED
}

void ShaderGLES3::_mark_cache_dirty(Version *p_version) {
	Version::Programs *programs = p_version->programs;
	if (programs->cache_dirty) {
		return;
	}
	if (programs->cache_sha1.is_empty()) {
		programs->cache_sha1 = _version_get_sha1(p_version);
		programs->cache_owner = this;
	}
	programs->cache_dirty = true;
	dirty_programs.push_back(programs);
}

void ShaderGLES3::flush_shader_cache() {
	for (Version::Programs *programs : dirty_programs) {
		programs->cache_dirty = false;
		programs->cache_owner->_save_to_cache(programs);
	}
	dirty_programs.clear();
}

void ShaderGLES3::_save_to_cache(Version::Programs *p_programs) {
#ifdef WEB_ENABLED // not supported in webgl
	return;
#else
	ERR_FAIL_COND(!shader_cache_dir_valid);
#if !defined(ANDROID_ENABLED) && !defined(IOS_ENABLED)
	if (RasterizerUtilGLES3::is_gles_over_gl() && (glGetProgramBinary == nullptr)) { // ARB_get_program_binary extension not available.
		return;
	}
#endif
	String path = shader_cache_dir.path_join(name).path_join(base_sha256).path_join(p_programs->cache_sha1) + ".cache";

	Error error;
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE, &error);
	ERR_FAIL_COND(f.is_null());
	f->store_buffer((const uint8_t *)shader_file_header, 4);
	f->store_32(cache_file_version);
	f->store_32(variant_count);

	for (int i = 0; i < variant_count; i++) {
		int cache_specialization_count = p_programs->variants[i].size();
		f->store_32(cache_specialization_count);

		for (KeyValue<uint64_t, ShaderGLES3::Version::Specialization> &kv : p_programs->variants[i]) {
			const uint64_t specialization_key = kv.key;
			f->store_64(specialization_key);

			const Version::Specialization *specialization = &kv.value;
			GLint program_size = 0;
			glGetProgramiv(specialization->id, GL_PROGRAM_BINARY_LENGTH, &program_size);
			if (program_size == 0) {
				f->store_32(0);
				continue;
			}
			PackedByteArray compiled_program;
			compiled_program.resize(program_size);
			GLenum binary_format = 0;
			glGetProgramBinary(specialization->id, program_size, nullptr, &binary_format, compiled_program.ptrw());
			if (program_size != compiled_program.size()) {
				f->store_32(0);
				continue;
			}
			f->store_32(program_size);
			f->store_32(binary_format);
			f->store_buffer(compiled_program.ptr(), compiled_program.size());
		}
	}
#endif // WEB_ENABLED
}

ShaderGLES3::Version::Programs *ShaderGLES3::_acquire_programs(Version *p_version) {
	if (p_version->programs) {
		return p_version->programs;
	}
	const String key = _version_get_key(p_version);
	HashMap<String, Version::Programs *>::Iterator it = shared_programs.find(key);
	if (it == shared_programs.end()) {
		Version::Programs *programs = memnew(Version::Programs);
		programs->key = key;
		it = shared_programs.insert(key, programs);
	}
	it->value->users++;
	p_version->programs = it->value;
	return p_version->programs;
}

// Lets go of the version's programs, and deletes them when no other version uses them.
void ShaderGLES3::_clear_version(Version *p_version) {
	Version::Programs *programs = p_version->programs;
	if (!programs) {
		return;
	}
	p_version->programs = nullptr;
	if (--programs->users > 0) {
		return;
	}

	if (programs->cache_dirty) {
		dirty_programs.erase(programs);
		_save_to_cache(programs);
	}

	for (AHashMap<uint64_t, Version::Specialization> &variant : programs->variants) {
		for (KeyValue<uint64_t, Version::Specialization> &kv : variant) {
			_delete_specialization(kv.value);
		}
	}

	shared_programs.erase(programs->key);
	memdelete(programs);
}

void ShaderGLES3::_initialize_version(Version *p_version) {
	Version::Programs *programs = _acquire_programs(p_version);
	if (!programs->variants.is_empty()) {
		return; // Built for another version with the same code.
	}
	bool use_cache = shader_cache_dir_valid && !(feedback_count > 0 && GLES3::Config::get_singleton()->disable_transform_feedback_shader_cache);
	if (use_cache && _load_from_cache(p_version)) {
		return;
	}
	// Only the tables: a program is built when a pass first binds it, or when `version_initialize()` or the warm-up asks
	// for that very one. Building every variant at the default specialization here made programs no pass ever bound.
	programs->variants.resize(variant_count);
}

void ShaderGLES3::version_set_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_vertex_globals, const String &p_fragment_globals, const Vector<String> &p_custom_defines, const LocalVector<ShaderGLES3::TextureUniformData> &p_texture_uniforms, bool p_initialize) {
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL(version);

	_clear_version(version); //clear if existing

	version->vertex_globals = p_vertex_globals.utf8();
	version->fragment_globals = p_fragment_globals.utf8();
	version->uniforms = p_uniforms.utf8();
	version->code_sections.clear();
	version->texture_uniforms = p_texture_uniforms;
	for (const KeyValue<String, String> &E : p_code) {
		version->code_sections[StringName(E.key.to_upper())] = E.value.utf8();
	}

	version->custom_defines.clear();
	for (int i = 0; i < p_custom_defines.size(); i++) {
		version->custom_defines.push_back(p_custom_defines[i].utf8());
	}

	version->key_valid = false; // `_clear_version()` above let the old code's programs go.
	if (ShaderWarmupGLES3::is_tracking()) {
		// Takes over programs compiled for these very sources while the game loaded.
		ShaderWarmupGLES3::version_set(this, version);
	}

	if (p_initialize) {
		_initialize_version(version);
	}

	// The code is known here, usually frames before the first draw: start what draws of other shaders used lately.
	if (compile_ahead && !version->code_sections.is_empty()) {
		for (const RecentProgram &recent : recent_programs) {
			if (hold_frame - recent.frame <= RECENT_FRAMES) {
				version_begin_compile(p_version, recent.variant, recent.specialization);
			}
		}
	}
}

void ShaderGLES3::_note_recent(uint32_t p_variant, uint64_t p_specialization) {
	uint32_t oldest = 0;
	for (uint32_t i = 0; i < recent_programs.size(); i++) {
		RecentProgram &recent = recent_programs[i];
		if (recent.variant == p_variant && recent.specialization == p_specialization) {
			recent.frame = hold_frame;
			return;
		}
		if (recent.frame < recent_programs[oldest].frame) {
			oldest = i;
		}
	}
	const RecentProgram added = { p_variant, p_specialization, hold_frame };
	if (recent_programs.size() < RECENT_PROGRAMS) {
		recent_programs.push_back(added);
	} else {
		recent_programs[oldest] = added;
	}
}

bool ShaderGLES3::_poll_program(Version *p_version, uint32_t p_variant, uint64_t p_specialization) {
	if (!p_version->programs || p_version->programs->variants.is_empty()) {
		_initialize_version(p_version);
	}
	AHashMap<uint64_t, Version::Specialization> &variant = p_version->programs->variants[p_variant];

	Version::Specialization *spec = variant.getptr(p_specialization);
	if (!spec) {
		Version::Specialization started;
		_compile_begin(started, p_variant, p_version, p_specialization);
		count_compilation(RSE::PIPELINE_SOURCE_SPECIALIZATION);
		// Not asked about before the next frame: the browser only answers once this one is over.
		started.unready_frame = hold_frame;
		variant.insert(p_specialization, started);
	} else if (!spec->pending) {
		return true; // Finished (or failed, which the bind reports).
	} else if (spec->unready_frame != hold_frame) {
		if (_compile_is_complete(*spec)) {
			return true;
		}
		spec->unready_frame = hold_frame;
	}

	// Frames go on being drawn until it is done, even in a game that draws nothing when nothing changes.
	RenderingServerDefault::redraw_request();
	return false;
}

bool ShaderGLES3::_find_stand_in(const Version *p_version, uint32_t p_variant, uint64_t &r_specialization, const Fallback *p_fallback) {
	if (!p_fallback) {
		return false;
	}
	uint64_t best = 0;
	int best_difference = 65;
	for (const KeyValue<uint64_t, Version::Specialization> &kv : p_version->programs->variants[p_variant]) {
		const uint64_t other = kv.key;
		if (!kv.value.ok || ((other ^ r_specialization) & p_fallback->must_match) != 0 || (other & ~r_specialization & p_fallback->not_added) != 0 || (r_specialization & ~other & p_fallback->not_removed) != 0) {
			continue;
		}
		int difference = 0;
		for (uint64_t bits = other ^ r_specialization; bits; bits &= bits - 1) {
			difference++;
		}
		if (difference < best_difference) {
			best_difference = difference;
			best = other;
		}
	}
	if (best_difference > 64) {
		return false;
	}
	r_specialization = best;
	return true;
}

bool ShaderGLES3::_find_ready(Version *p_version, uint32_t p_variant, uint64_t &r_specialization, const Fallback *p_fallback, uint32_t p_on_screen) {
	if (_poll_program(p_version, p_variant, r_specialization) || _find_stand_in(p_version, p_variant, r_specialization, p_fallback)) {
		return true;
	}
	if ((p_version->programs->drawn_variants & p_on_screen) && !(r_specialization & shadow_specializations)) {
		return true; // The bind waits.
	}
	held_count++;
	return false;
}

bool ShaderGLES3::version_has_failed(RID p_version, int p_variant, uint64_t p_specialization) {
	ERR_FAIL_INDEX_V(p_variant, variant_count, false);
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL_V(version, false);
	if (!version->programs || version->programs->variants.is_empty()) {
		return false;
	}
	const Version::Specialization *spec = version->programs->variants[p_variant].getptr(p_specialization);
	return spec && !spec->pending && !spec->ok;
}

bool ShaderGLES3::version_is_ready(RID p_version, int p_variant, uint64_t p_specialization, const Fallback *p_fallback) {
	ERR_FAIL_INDEX_V(p_variant, variant_count, false);
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL_V(version, false);
	return _poll_program(version, p_variant, p_specialization) || _find_stand_in(version, p_variant, p_specialization, p_fallback);
}

bool ShaderGLES3::version_can_draw(RID p_version, int p_variant, uint64_t p_specialization, const Fallback *p_fallback, uint32_t p_on_screen) {
	if (!hold_draws) {
		return true;
	}
	ERR_FAIL_INDEX_V(p_variant, variant_count, false);
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL_V(version, false);
	return _find_ready(version, p_variant, p_specialization, p_fallback, p_on_screen);
}

bool ShaderGLES3::version_bind_or_hold(RID p_version, int p_variant, uint64_t &r_specialization, const Fallback *p_fallback, uint32_t p_on_screen) {
	if (!hold_draws) {
		return _version_bind_shader(p_version, p_variant, r_specialization);
	}
	ERR_FAIL_INDEX_V(p_variant, variant_count, false);
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL_V(version, false);
	const uint64_t wanted = r_specialization;
	if (!_find_ready(version, p_variant, r_specialization, p_fallback, p_on_screen)) {
		return false;
	}
	if (!version->code_sections.is_empty() && !(wanted & shadow_specializations)) {
		_note_recent(p_variant, wanted);
	}
	return _version_bind_shader(p_version, p_variant, r_specialization);
}

void ShaderGLES3::version_begin_compile(RID p_version, int p_variant, uint64_t p_specialization) {
#ifdef WEB_ENABLED
	ERR_FAIL_INDEX(p_variant, variant_count);
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL(version);
	_initialize_version(version);
	AHashMap<uint64_t, Version::Specialization> &variant = version->programs->variants[p_variant];
	if (variant.has(p_specialization)) {
		return;
	}
	// Nothing is read here: the program stays `pending` until `_version_bind_shader()` (or a uniform lookup) needs it, so
	// it compiles in the browser's GPU process while the engine goes on with its start-up.
	Version::Specialization spec;
	_compile_begin(spec, p_variant, version, p_specialization);
	count_compilation(RSE::PIPELINE_SOURCE_SPECIALIZATION);
	variant.insert(p_specialization, spec);
#endif
}

void ShaderGLES3::version_initialize(RID p_version, int p_variant, uint64_t p_specialization) {
#ifdef WEB_ENABLED
	version_begin_compile(p_version, p_variant, p_specialization);
	Version *started = version_owner.get_or_null(p_version);
	if (started && started->programs && uint32_t(p_variant) < started->programs->variants.size()) {
		Version::Specialization *spec = started->programs->variants[p_variant].getptr(p_specialization);
		if (spec) {
			spec->listed = true; // Built at every start: nothing to remember.
		}
	}
#else
	ERR_FAIL_INDEX(p_variant, variant_count);
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL(version);
	_initialize_version(version);
	AHashMap<uint64_t, Version::Specialization> &variant = version->programs->variants[p_variant];
	if (!variant.has(p_specialization)) {
		// Built here rather than by the bind, which would count it as a program the warm-up missed.
		Version::Specialization spec;
		_compile_specialization(spec, p_variant, version, p_specialization);
		count_compilation(RSE::PIPELINE_SOURCE_SURFACE);
		variant.insert(p_specialization, spec);
		if (shader_cache_dir_valid) {
			_mark_cache_dirty(version);
		}
	}
	_version_bind_shader(p_version, p_variant, p_specialization);
#endif
}

bool ShaderGLES3::version_is_valid(RID p_version) {
	Version *version = version_owner.get_or_null(p_version);
	return version != nullptr;
}

bool ShaderGLES3::version_free(RID p_version) {
	if (version_owner.owns(p_version)) {
		Version *version = version_owner.get_or_null(p_version);
		_clear_version(version);
		version_owner.free(p_version);
	} else {
		return false;
	}

	return true;
}

bool ShaderGLES3::shader_cache_cleanup_on_start = false;

ShaderGLES3::ShaderGLES3() {
}

void ShaderGLES3::initialize(const String &p_general_defines, int p_base_texture_index) {
	general_defines = p_general_defines.utf8();
	base_texture_index = p_base_texture_index;

	_init();

	ShaderWarmupGLES3::shader_registered(this);

	if (shader_cache_dir != String()) {
		StringBuilder hash_build;

		hash_build.append("[base_hash]");
		hash_build.append(base_sha256);
		hash_build.append("[general_defines]");
		hash_build.append(general_defines.get_data());
		for (int i = 0; i < variant_count; i++) {
			hash_build.append("[variant_defines:" + itos(i) + "]");
			hash_build.append(variant_defines[i]);
		}

		base_sha256 = hash_build.as_string().sha256_text();

		Ref<DirAccess> d = DirAccess::open(shader_cache_dir);
		ERR_FAIL_COND(d.is_null());
		if (d->change_dir(name) != OK) {
			Error err = d->make_dir(name);
			ERR_FAIL_COND(err != OK);
			d->change_dir(name);
		}

		//erase other versions?
		if (shader_cache_cleanup_on_start) {
		}
		//
		if (d->change_dir(base_sha256) != OK) {
			Error err = d->make_dir(base_sha256);
			ERR_FAIL_COND(err != OK);
		}
		shader_cache_dir_valid = true;

		print_verbose("Shader '" + name + "' SHA256: " + base_sha256);
	}

	GLES3::Config *config = GLES3::Config::get_singleton();
	ERR_FAIL_NULL(config);
	max_image_units = config->renderer_texture_unit_end;
}

void ShaderGLES3::set_shader_cache_dir(const String &p_dir) {
	shader_cache_dir = p_dir;
}

void ShaderGLES3::set_shader_cache_save_compressed(bool p_enable) {
	shader_cache_save_compressed = p_enable;
}

void ShaderGLES3::set_shader_cache_save_compressed_zstd(bool p_enable) {
	shader_cache_save_compressed_zstd = p_enable;
}

void ShaderGLES3::set_shader_cache_save_debug(bool p_enable) {
	shader_cache_save_debug = p_enable;
}

String ShaderGLES3::shader_cache_dir;
bool ShaderGLES3::shader_cache_save_compressed = true;
bool ShaderGLES3::shader_cache_save_compressed_zstd = true;
bool ShaderGLES3::shader_cache_save_debug = true;

ShaderGLES3::~ShaderGLES3() {
	ShaderWarmupGLES3::shader_unregistered(this);
	LocalVector<RID> remaining = version_owner.get_owned_list();
	if (remaining.size()) {
		ERR_PRINT(itos(remaining.size()) + " shaders of type " + name + " were never freed");
		for (RID &rid : remaining) {
			version_free(rid);
		}
	}
}
#endif
