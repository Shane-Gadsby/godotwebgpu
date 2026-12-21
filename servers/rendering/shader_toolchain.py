#!/usr/bin/env python3
"""The shader toolchain fingerprint: what a baked shader depends on besides its own source.

A baked shader cache entry is keyed on the shader's text (ShaderRD::setup() and _version_get_sha1()) plus this
fingerprint, which both the editor that bakes and the export template that loads compute at build time from the same
files. It used to be GODOT_VERSION_HASH, the commit, so a template built from any other commit, even one that only
touched the editor, could load none of the shaders the editor baked (webgpu_notes/TASKS.md §2.69).

INPUTS lists everything that can change the bytes a bake produces or what they mean when read back:
the GLSL -> SPIR-V compiler, the shader container formats and their reflection, the SPIR-V -> WGSL converter,
ShaderRD's source assembly and cache file format, and the baker. Missing an input is the one way this goes wrong
(a stale shader loads), so when unsure, add it: the cost of an extra input is only an unneeded rebuild of the
templates. webgpu_tests/bake_key/run.sh checks the list against a real bake.

Run it to print the fingerprint (--list prints the files hashed).
"""

import hashlib
import os
import sys

# Paths relative to the repository root; a directory means every file under it.
INPUTS = [
    # GLSL -> SPIR-V.
    "modules/glslang",
    "thirdparty/glslang",
    "servers/rendering/shader_include_db.cpp",
    "servers/rendering/shader_include_db.h",
    # ShaderRD: how a variant's source is assembled, the cache file format.
    "servers/rendering/renderer_rd/shader_rd.cpp",
    "servers/rendering/renderer_rd/shader_rd.h",
    # The shader compile cache (shader_compile_cache.h): a baked export reads the editor's compile results instead of compiling, so
    # what the compile does (the parser, the GLSL it writes, the canvas renderer's identifier tables) is part of the key.
    "servers/rendering/shader_compile_cache.cpp",
    "servers/rendering/shader_compile_cache.h",
    "servers/rendering/shader_compiler.cpp",
    "servers/rendering/shader_compiler.h",
    "servers/rendering/shader_language.cpp",
    "servers/rendering/shader_language.h",
    "servers/rendering/shader_types.cpp",
    "servers/rendering/shader_types.h",
    "servers/rendering/renderer_rd/renderer_canvas_render_rd.cpp",
    # Shader containers, their reflection and the enums they store.
    "servers/rendering/rendering_shader_container.cpp",
    "servers/rendering/rendering_shader_container.h",
    "servers/rendering/rendering_device_commons.h",
    "thirdparty/spirv-reflect",
    "drivers/vulkan/rendering_shader_container_vulkan.cpp",
    "drivers/vulkan/rendering_shader_container_vulkan.h",
    "drivers/d3d12/rendering_shader_container_d3d12.cpp",
    "drivers/d3d12/rendering_shader_container_d3d12.h",
    "misc/scripts/install_d3d12_sdk_windows.py",  # pins the Mesa NIR/DXIL compiler D3D12 bakes with
    "drivers/metal/rendering_shader_container_metal.cpp",
    "drivers/metal/rendering_shader_container_metal.h",
    "drivers/metal/metal_device_profile.cpp",
    "drivers/metal/metal_device_profile.h",
    "thirdparty/spirv-cross",
    # SPIR-V -> WGSL, at run time and in wgsl_convert_cli.
    "drivers/webgpu/rendering_shader_container_webgpu.cpp",
    "drivers/webgpu/rendering_shader_container_webgpu.h",
    "drivers/webgpu/spirv_binding_layout.h",
    "drivers/webgpu/spirv_cross_wrapper.cpp",
    "drivers/webgpu/spirv_cross_wrapper.h",
    "drivers/webgpu/spirv_lite_reflect.cpp",
    "drivers/webgpu/spirv_lite_reflect.h",
    "drivers/webgpu/spirv_opt_passes.cpp",
    "drivers/webgpu/spirv_opt_passes.h",
    "drivers/webgpu/spirv_preprocess.cpp",
    "drivers/webgpu/spirv_preprocess.h",
    "drivers/webgpu/spirv_spec_constants.cpp",
    "drivers/webgpu/spirv_spec_constants.h",
    "drivers/webgpu/spirv_to_wgsl.cpp",
    "drivers/webgpu/spirv_to_wgsl.h",
    "drivers/webgpu/wgsl_bake_subprocess.cpp",
    "drivers/webgpu/wgsl_bake_subprocess.h",
    "drivers/webgpu/wgsl_text_scan.cpp",
    "drivers/webgpu/wgsl_text_scan.h",
    "drivers/webgpu/wgsl_cli",
    "thirdparty/spirv-cross-wgsl",
    "thirdparty/spirv-tools",
    "thirdparty/spirv-headers",
    # The baker: which variants, in which flavor, packed how.
    "editor/export/shader_baker",
    "editor/shader/shader_baker",
    # This list.
    "servers/rendering/shader_toolchain.py",
]

# Build products and caches that live inside input directories.
_SKIP_DIRS = {".build", "__pycache__", ".git"}
_SKIP_SUFFIXES = (".gen.h", ".gen.cpp", ".gen.inc", ".o", ".obj", ".a", ".lib", ".pyc", ".os")


def input_files(root):
    files = []
    for entry in INPUTS:
        path = os.path.join(root, entry)
        if os.path.isfile(path):
            files.append(entry)
        elif os.path.isdir(path):
            for dirpath, dirnames, filenames in os.walk(path):
                dirnames[:] = [d for d in dirnames if d not in _SKIP_DIRS]
                for name in filenames:
                    if name.endswith(_SKIP_SUFFIXES):
                        continue
                    files.append(os.path.relpath(os.path.join(dirpath, name), root).replace(os.sep, "/"))
        # A missing input (a platform's driver removed, say) hashes as absent, below.
    return sorted(set(files))


def fingerprint(root):
    h = hashlib.sha256()
    for entry in INPUTS:
        h.update(("[input]" + entry + ("" if os.path.exists(os.path.join(root, entry)) else " absent")).encode())
    for rel in input_files(root):
        with open(os.path.join(root, rel), "rb") as f:
            data = f.read()
        # A Windows checkout may have CRLF where the Linux one has LF; the same commit must give the same
        # fingerprint on every builder, or the release's editor and templates disagree.
        data = data.replace(b"\r\n", b"\n")
        h.update(b"[file]" + rel.encode() + b"\0" + str(len(data)).encode() + b"\0")
        h.update(data)
    return h.hexdigest()


if __name__ == "__main__":
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    if "--list" in sys.argv:
        print("\n".join(input_files(root)))
    else:
        print(fingerprint(root))
