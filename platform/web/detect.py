import hashlib
import importlib.util
import os
import subprocess
import sys
from pathlib import Path
from typing import TYPE_CHECKING

from emscripten_helpers import (
    add_js_externs,
    add_js_libraries,
    add_js_post,
    add_js_pre,
    create_engine_file,
    create_template_zip,
    get_template_zip_path,
    run_closure_compiler,
)
from SCons.Util import WhereIs

from methods import get_compiler_version, print_error, print_info, print_warning
from platform_methods import validate_arch

if TYPE_CHECKING:
    from SCons.Script.SConscript import SConsEnvironment


def get_name():
    return "Web"


def can_build():
    return WhereIs("emcc") is not None


def get_tools(env: "SConsEnvironment"):
    # Use generic POSIX build toolchain for Emscripten.
    return ["cc", "c++", "ar", "link", "textfile", "zip"]


def get_opts():
    from SCons.Variables import BoolVariable, EnumVariable

    return [
        ("initial_memory", "Initial WASM memory (in MiB)", 32),
        # Matches default values from before Emscripten 3.1.27. New defaults are too low for Godot.
        ("stack_size", "WASM stack size (in KiB)", 5120),
        ("default_pthread_stack_size", "WASM pthread default stack size (in KiB)", 2048),
        EnumVariable(
            "use_assertions", "Use Emscripten runtime assertions", "auto", ["auto", "no", "yes", "extra"], ignorecase=2
        ),
        BoolVariable("use_ubsan", "Use Emscripten undefined behavior sanitizer (UBSAN)", False),
        BoolVariable("use_asan", "Use Emscripten address sanitizer (ASAN)", False),
        BoolVariable("use_lsan", "Use Emscripten leak sanitizer (LSAN)", False),
        BoolVariable("use_safe_heap", "Use Emscripten SAFE_HEAP sanitizer", False),
        # eval() can be a security concern, so it can be disabled.
        BoolVariable("javascript_eval", "Enable JavaScript eval interface", True),
        BoolVariable(
            "dlink_enabled", "Enable WebAssembly dynamic linking (GDExtension support). Produces bigger binaries", False
        ),
        BoolVariable("use_closure_compiler", "Use closure compiler to minimize JavaScript code", False),
        BoolVariable(
            "proxy_to_pthread",
            "Use Emscripten PROXY_TO_PTHREAD option to run the main application code to a separate thread",
            False,
        ),
        BoolVariable("wasm_simd", "Use WebAssembly SIMD to improve CPU performance", True),
    ]


def get_doc_classes():
    return [
        "EditorExportPlatformWeb",
    ]


def get_doc_path():
    return "doc_classes"


def _emsdk_patched_files(em_root):
    """Toolchain files named by misc/emsdk_patches/emsdk_patch.py's PATCHES table.

    Imported by path so this keeps working from any working directory and does
    not depend on the patch directory being importable as a package. Any failure
    degrades to "track nothing extra" -- the explicit list in the caller still
    covers both current patches, so a missing table cannot break a build.
    """
    # parents: [0] platform/web, [1] platform, [2] repo root.
    table = Path(__file__).resolve().parents[2] / "misc" / "emsdk_patches" / "emsdk_patch.py"
    try:
        spec = importlib.util.spec_from_file_location("_godot_emsdk_patch", table)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return [em_root / h["file"] for patch in module.PATCHES for h in patch["hunks"]]
    except Exception as e:
        # Loud, not silent: the whole point of reading the table is that a patched
        # file missing from the hash reintroduces the stale-relink bug, whose only
        # symptom is "the patch did nothing". A quiet fallback here would hide
        # exactly what this is guarding.
        print_warning(
            f"Could not read {table} to hash the patched toolchain files ({e}). A toolchain patch may not trigger a relink."
        )
        return []


def _emsdk_patches_applied():
    apply_sh = os.path.join("misc", "emsdk_patches", "apply.sh")
    try:
        return subprocess.run([apply_sh, "--check"], capture_output=True).returncode == 0
    except OSError:
        return False  # Can't run it (Windows without bash, not executable, ...).


def get_toolchain_js_fingerprint():
    """Content hash of the toolchain files that shape the generated JS glue.

    scons only relinks when its own inputs change, and the Emscripten tree is not
    one of them, so patching the toolchain (or an `emsdk install` silently
    reverting a patch) leaves a stale bin/godot*.js in place and the next build is
    a no-op. That is how the dylink+pthread ASM_CONSTS race came back *after*
    misc/emsdk_patches was applied: the release template relinked and picked the
    fix up, the debug one did not, and the debug export kept crashing on a bug
    that was already fixed on disk. Depending on this hash makes the toolchain an
    actual build input, so no one has to remember to delete the target by hand.

    Returns "" when the toolchain can't be located, which just restores the old
    behavior rather than failing the build.
    """
    emcc = WhereIs("emcc")
    if not emcc:
        return ""
    em_root = Path(os.path.realpath(emcc)).parent
    # Only the files that end up in, or generate, the JS glue -- not the whole
    # tree, which would hash tens of thousands of files on every build.
    tracked = [
        em_root / "emscripten-version.txt",
        em_root / "tools" / "emscripten.py",
        em_root / "tools" / "acorn-optimizer.mjs",
        em_root / "src" / "modules.mjs",
        em_root / "src" / "runtime_common.js",
        em_root / "src" / "lib" / "libdylink.js",
        em_root / "src" / "lib" / "libpthread.js",
    ]
    # Plus every file misc/emsdk_patches actually patches, read from its own
    # table rather than duplicated here. Without this, adding a patch that
    # touches a file the list above happens to miss would silently reintroduce
    # the stale-relink bug this function exists to prevent -- which is not a
    # mistake anyone would catch, because the symptom is "the patch did nothing".
    tracked += _emsdk_patched_files(em_root)
    digest = hashlib.sha256()
    for f in tracked:
        try:
            digest.update(f.read_bytes())
        except OSError:
            digest.update(b"<missing>")  # Still a state change worth relinking on.
        digest.update(b"\0")
    return digest.hexdigest()


def get_flags():
    return {
        "arch": "wasm32",
        "target": "template_debug",
        "builtin_pcre2_with_jit": False,
        # Upstream's default for web; `webgpu=yes` flips it back on in SConstruct, since
        # this fork's whole purpose is a RenderingDevice driver for the browser.
        "rendering_device": False,
        # 4.7.2 set this here directly. 4.8 relies on SConstruct's
        # `not env["rendering_device"]` cascade to turn the three API drivers off instead,
        # and that cascade no longer fires for a `webgpu=yes` web build -- so keep saying
        # it, or drivers/SCsub tries to compile the Vulkan driver into the web template.
        "vulkan": False,
        # Upstream leaves Embree out of web builds (GH-70621, size and memory). This fork includes it, so
        # occlusion culling works on the web: about +1.0 MiB of wasm (+0.17 MiB brotli), no measured heap or
        # load-time cost (webgpu_notes/TASKS.md 2.45). The Web export option rendering/occlusion_culling turns
        # culling off per export; `module_raycast_enabled=no` (build-linux.sh --no-web-raycast) leaves it out.
        "module_raycast_enabled": True,
        # Use -Os to prioritize optimizing for reduced file size. This is
        # particularly valuable for the web platform because it directly
        # decreases download time.
        # -Os reduces file size by around 5 MiB over -O3. -Oz only saves about
        # 100 KiB over -Os, which does not justify the negative impact on
        # run-time performance.
        # Note that this overrides the "auto" behavior for target/dev_build.
        "optimize": "size",
        "supported": ["webgpu"],
    }


def library_emitter(target, source, env):
    # Make every source file dependent on the compiler version.
    # This makes sure that when emscripten is updated, that the cached files
    # aren't used and are recompiled instead.
    env.Depends(source, env.Value(get_compiler_version(env)))
    return target, source


def configure(env: "SConsEnvironment"):
    env["CC"] = "emcc"
    env["CXX"] = "em++"

    env["AR"] = "emar"
    env["RANLIB"] = "emranlib"

    # Get version info for checks below.
    cc_version = get_compiler_version(env)
    cc_semver = (cc_version["major"], cc_version["minor"], cc_version["patch"])

    # Minimum emscripten requirements.
    if cc_semver < (6, 0, 1):
        print_error("Godot requires Emscripten 6.0.1+. Detected: {}.{}.{}".format(*cc_semver))
        sys.exit(255)
    if env["dlink_enabled"] and env["threads"] and cc_semver < (6, 0, 12):
        print_error("Godot with dlink+threads requires Emscripten 6.0.12+. Detected: {}.{}.{}".format(*cc_semver))
        sys.exit(255)

    env.Append(LIBEMITTER=[library_emitter])

    env["EXPORTED_FUNCTIONS"] = ["_main"]
    env["EXPORTED_RUNTIME_METHODS"] = []

    # Validate arch.
    supported_arches = ["wasm32", "wasm64"]
    validate_arch(env["arch"], get_name(), supported_arches)

    try:
        env["initial_memory"] = int(env["initial_memory"])
    except Exception:
        print_error("Initial memory must be a valid integer")
        sys.exit(255)

    # Add Emscripten to the included paths (for compile_commands.json completion)
    emcc_path = Path(str(WhereIs("emcc")))
    while emcc_path.is_symlink():
        # For some reason, mypy trips on `Path.readlink` not being defined, somehow.
        emcc_path = emcc_path.readlink()  # type: ignore[attr-defined]
    emscripten_include_path = emcc_path.parent.joinpath("cache", "sysroot", "include")
    env.Append(CPPPATH=[emscripten_include_path])

    ## Configure assertions.
    if env["use_assertions"] == "auto":
        env["use_assertions"] = "yes" if env.debug_features else "no"
    if env["use_assertions"] == "yes":
        print_info("Building with runtime assertions.")
        env.Append(LINKFLAGS=["-sASSERTIONS=1"])
    elif env["use_assertions"] == "extra":
        print_info("Building with runtime assertions with extra tests.")
        env.Append(LINKFLAGS=["-sASSERTIONS=2"])

    if env["debug_symbols"]:
        # Retain function names for backtraces at the cost of file size.
        env.Append(LINKFLAGS=["--profiling-funcs"])

    # Binaryen's inliner folds every function that has one caller into it, however big, and an orchestrator such as
    # HtmlView::_update_once grew to 100 KB of wasm that way. The browser compiles a WebAssembly function whole on its
    # first call (about 3.5 ms per 100 KB), so one that holds the code of everything it calls pays for all of it, used or
    # not: with this limit the first HtmlView update of Tuckr's menu takes about 30% less time (board task 521).
    # The number is in Binaryen's own size units (expressions): 500 keeps small one-caller functions inlined and the
    # steady layout and style cost where it was (300 saved a little more, but cost about 6% on a cold page of the perf_wasm
    # game scene, 1000 saved less). The code grows by 0.03%.
    env.Append(LINKFLAGS=["-sBINARYEN_EXTRA_PASSES=--one-caller-inline-max-function-size=500"])

    if env.editor_build and env["initial_memory"] < 64:
        print_info("Forcing `initial_memory=64` as it is required for the web editor.")
        env["initial_memory"] = 64

    env.Append(LINKFLAGS=[f"-sINITIAL_MEMORY={env['initial_memory']}MB"])

    ## Copy env variables.
    env["ENV"] = os.environ

    # LTO
    if env["lto"] == "auto":  # Enable LTO for production.
        env["lto"] = "thin"

    if env["lto"] != "none":
        if env["lto"] == "thin":
            env.Append(CCFLAGS=["-flto=thin"])
            env.Append(LINKFLAGS=["-flto=thin"])
        else:
            env.Append(CCFLAGS=["-flto"])
            env.Append(LINKFLAGS=["-flto"])

    # Sanitizers
    if env["use_ubsan"]:
        env.Append(CPPDEFINES=["UBSAN_ENABLED"])
        env.Append(CCFLAGS=["-fsanitize=undefined"])
        env.Append(LINKFLAGS=["-fsanitize=undefined"])
    if env["use_asan"]:
        env.Append(CPPDEFINES=["ASAN_ENABLED"])
        env.Append(CCFLAGS=["-fsanitize=address"])
        env.Append(LINKFLAGS=["-fsanitize=address"])
    if env["use_lsan"]:
        env.Append(CPPDEFINES=["LSAN_ENABLED"])
        env.Append(CCFLAGS=["-fsanitize=leak"])
        env.Append(LINKFLAGS=["-fsanitize=leak"])
    if env["use_safe_heap"]:
        env.Append(LINKFLAGS=["-sSAFE_HEAP=1"])

    # Closure compiler
    if env["use_closure_compiler"]:
        # For emscripten support code.
        env.Append(LINKFLAGS=["--closure", "1"])
        # Register builder for our Engine files
        jscc = env.Builder(generator=run_closure_compiler, suffix=".cc.js", src_suffix=".js")
        env.Append(BUILDERS={"BuildJS": jscc})

    # Add helper method for adding libraries, externs, pre-js, post-js.
    env["JS_LIBS"] = []
    env["JS_PRE"] = []
    env["JS_POST"] = []
    env["JS_EXTERNS"] = []
    env.AddMethod(add_js_libraries, "AddJSLibraries")
    env.AddMethod(add_js_pre, "AddJSPre")
    env.AddMethod(add_js_post, "AddJSPost")
    env.AddMethod(add_js_externs, "AddJSExterns")

    # Add method that joins/compiles our Engine files.
    env.AddMethod(create_engine_file, "CreateEngineFile")

    # Add method for getting the final zip path
    env.AddMethod(get_template_zip_path, "GetTemplateZipPath")

    # Add method for creating the final zip file
    env.AddMethod(create_template_zip, "CreateTemplateZip")

    # Use TempFileMunge since some AR invocations are too long for cmd.exe.
    # Use POSIX-style paths, required with TempFileMunge.
    env["ARCOM_POSIX"] = env["ARCOM"].replace("$TARGET", "$TARGET.posix").replace("$SOURCES", "$SOURCES.posix")
    env["ARCOM"] = "${TEMPFILE('$ARCOM_POSIX','$ARCOMSTR')}"

    # All intermediate files are just object files.
    env["OBJPREFIX"] = ""
    env["OBJSUFFIX"] = ".o"
    env["PROGPREFIX"] = ""
    # Program() output consists of multiple files, so specify suffixes manually at builder.
    env["PROGSUFFIX"] = ""
    env["LIBPREFIX"] = "lib"
    env["LIBSUFFIX"] = ".a"
    env["LIBPREFIXES"] = ["$LIBPREFIX"]
    env["LIBSUFFIXES"] = ["$LIBSUFFIX"]

    env.Prepend(CPPPATH=["#platform/web"])
    env.Append(CPPDEFINES=["WEB_ENABLED", "UNIX_ENABLED", "UNIX_SOCKET_UNAVAILABLE"])

    if not env["webgpu"]:
        # A WebGL 2 build (`webgpu=no opengl3=yes`): the export option "WebGL 2 (Compatibility)" and the
        # fallback half of "WebGPU with WebGL 2 fallback" use it (webgpu_notes/TASKS.md 4.130). It has its
        # own suffix so its objects, binaries and template zip sit beside the WebGPU variant's in one bin/.
        if not env["opengl3"]:
            print_error("A web build needs a renderer: set webgpu=yes (WebGPU) or opengl3=yes (WebGL 2).")
            sys.exit(255)
        env.extra_suffix = ".webgl" + env.extra_suffix

    if env["opengl3"]:
        env.AppendUnique(CPPDEFINES=["GLES3_ENABLED"])
        # WebGL 2 only: the engine asks for nothing else, and the minimum drops the WebGL 1 copies of the upload and
        # uniform wrappers from the glue, their per-call version test and their small temporary arrays.
        env.Append(LINKFLAGS=["-sMIN_WEBGL_VERSION=2", "-sMAX_WEBGL_VERSION=2", "-sGL_POOL_TEMP_BUFFERS=0"])
        if env["threads"]:
            # Allow use to take control of swapping WebGL buffers. Without threads the browser presents the canvas
            # itself, which saves the two full-canvas copies this costs every frame.
            env.Append(LINKFLAGS=["-sOFFSCREEN_FRAMEBUFFER=1"])
        # Disables the use of *glGetProcAddress() which is inefficient.
        # See https://emscripten.org/docs/tools_reference/settings_reference.html#gl-enable-get-proc-address
        env.Append(LINKFLAGS=["-sGL_ENABLE_GET_PROC_ADDRESS=0"])

    if env["webgpu"]:
        # emdawnwebgpu requires Emscripten 4.0.10+; older versions don't have the
        # port at all and fail later with a much more cryptic "--use-port=emdawnwebgpu
        # not found" error instead of this clear one.
        if cc_semver < (4, 0, 10):
            print_error(
                "webgpu=yes requires Emscripten 4.0.10 or newer (detected {}.{}.{}) for the emdawnwebgpu port.".format(
                    *cc_semver
                )
            )
            sys.exit(255)
        env.AppendUnique(CPPDEFINES=["WEBGPU_ENABLED", "RD_ENABLED"])
        # Emscripten 4.0.10+ uses the emdawnwebgpu port; -sUSE_WEBGPU=1 was removed in 5.0.
        # Pass --use-port=emdawnwebgpu to both CCFLAGS (for headers) and LINKFLAGS (for JS glue).
        env.Append(CCFLAGS=["--use-port=emdawnwebgpu"])
        env.Append(LINKFLAGS=["--use-port=emdawnwebgpu"])
        # SPIRV-Cross throws on unsupported shaders; its TUs are built with wasm exceptions (drivers/webgpu/SCsub).
        env.Append(LINKFLAGS=["-fwasm-exceptions"])

    if env["javascript_eval"]:
        env.Append(CPPDEFINES=["JAVASCRIPT_EVAL_ENABLED"])

    env.Append(LINKFLAGS=[f"-sSTACK_SIZE={env['stack_size']}KB"])

    if env["threads"]:
        # Thread support (via SharedArrayBuffer).
        env.Append(CPPDEFINES=["PTHREAD_NO_RENAME"])
        if env["webgpu"]:
            # The separate render thread (thread_model=Separate) owns the canvas as an OffscreenCanvas
            # transferred to its pthread (webgpu_notes/TASKS.md 2.5).
            env.Append(LINKFLAGS=["-sOFFSCREENCANVAS_SUPPORT=1"])
        env.Append(CCFLAGS=["-pthread"])
        env.Append(LINKFLAGS=["-pthread"])
        env.Append(LINKFLAGS=[f"-sDEFAULT_PTHREAD_STACK_SIZE={env['default_pthread_stack_size']}KB"])
        env.Append(LINKFLAGS=["-sPTHREAD_POOL_SIZE=\"Module['emscriptenPoolSize']||8\""])
        env.Append(LINKFLAGS=["-sMAXIMUM_MEMORY=2048MB"])

    elif env["proxy_to_pthread"]:
        print_warning('"threads=no" support requires "proxy_to_pthread=no", disabling proxy to pthread.')
        env["proxy_to_pthread"] = False

    if env["lto"] != "none":
        # Workaround https://github.com/emscripten-core/emscripten/issues/16836.
        env.Append(LINKFLAGS=["-Wl,-u,_emscripten_run_callback_on_thread"])

    if env["dlink_enabled"]:
        if env["proxy_to_pthread"]:
            print_warning("GDExtension support requires proxy_to_pthread=no, disabling proxy to pthread.")
            env["proxy_to_pthread"] = False

        env.Append(CPPDEFINES=["WEB_DLINK_ENABLED"])
        env.Append(CCFLAGS=["-sSIDE_MODULE=2"])
        env.Append(LINKFLAGS=["-sSIDE_MODULE=2"])
        env.Append(CCFLAGS=["-fvisibility=hidden"])
        env.Append(LINKFLAGS=["-fvisibility=hidden"])
        env.extra_suffix = ".dlink" + env.extra_suffix

        # No patch is needed from Emscripten 6.0.12 on, where `--check` passes and this
        # stays quiet (TASKS.md §4.112). Below it:
        # A dlink build needs this fork's Emscripten toolchain patch (it is about a
        # -sSIDE_MODULE code path that only a dlink build takes) -- see
        # misc/emsdk_patches/ and webgpu_notes/TASKS.md Task 12 bug #2. How much it
        # hurts depends on `threads`:
        #   threads=yes -- the export does not boot at all (0001: an ASM_CONSTS
        #                  initialization race in Emscripten's dylink+pthread glue).
        #   threads=no  -- it cannot fire (it needs a pthread worker), so this is
        #                  cosmetic, but the patch is still correct.
        #
        # This warns rather than fails because the toolchain is outside the repo
        # and may legitimately be patched by other means. It is loud because
        # `emsdk install` overwrites the toolchain tree and silently reverts the
        # patches -- without this, the next person rediscovers a crash that was
        # already diagnosed and fixed, which is the same silent-failure shape
        # Task 36's version-hash mismatch had.
        apply_sh = os.path.join("misc", "emsdk_patches", "apply.sh")
        if not _emsdk_patches_applied():
            if env["threads"]:
                print_warning(
                    "Building with threads=yes and dlink_enabled=yes, but the Emscripten toolchain "
                    "does not have this fork's patch applied. The resulting export will most "
                    f"likely fail to start. Run '{apply_sh}' --apply, then rebuild."
                )
            else:
                print_info(
                    "The Emscripten toolchain does not have this fork's patch applied "
                    f"('{apply_sh}' --apply). Harmless for threads=no, but required as soon as "
                    "threads=yes is combined with dlink_enabled=yes."
                )

    # Make the toolchain's JS glue a real build input, so applying or reverting an
    # emsdk patch relinks instead of leaving a stale bin/godot*.js behind.
    env["JS_TOOLCHAIN_FINGERPRINT"] = get_toolchain_js_fingerprint()

    # WASM_BIGINT is on by default for wasm output (only ever implicitly disabled by
    # -sWASM=0); setting it explicitly is deprecated as of Emscripten 4.x.
    # For 64-bit memory, Emscripten now wants -m64 instead of -sMEMORY64; wasm32 (the
    # default) needs no flag at all since that's already the default codegen target.
    if env["arch"] == "wasm64":
        env.Append(CCFLAGS=["-m64"])
        env.Append(LINKFLAGS=["-m64"])

    # Run the main application in a web worker
    if env["proxy_to_pthread"]:
        env.Append(LINKFLAGS=["-sPROXY_TO_PTHREAD=1"])
        env.Append(CPPDEFINES=["PROXY_TO_PTHREAD_ENABLED"])

    # Enable WebAssembly SIMD
    if env["wasm_simd"]:
        env.Append(CCFLAGS=["-msimd128"])

    # Reduce code size by generating less support code (e.g. skip NodeJS support).
    env.Append(LINKFLAGS=["-sENVIRONMENT=web,worker"])

    # Wrap the JavaScript support code around a closure named Godot. This only applies
    # to the final JS-generating link, not e.g. the SIDE_MODULE .wasm build (dlink_enabled),
    # so it's added directly to the JS-producing env in platform/web/SCsub instead of here.

    # Force long jump mode to 'wasm'
    env.Append(CCFLAGS=["-sSUPPORT_LONGJMP='wasm'"])
    env.Append(LINKFLAGS=["-sSUPPORT_LONGJMP='wasm'"])

    # Allow increasing memory buffer size during runtime. This is efficient
    # when using WebAssembly (in comparison to asm.js) and works well for
    # us since we don't know requirements at compile-time.
    env.Append(LINKFLAGS=["-sALLOW_MEMORY_GROWTH=1"])

    # Ensure malloc returns NULL on failure instead of aborting. Emscripten
    # sets this automatically when ALLOW_MEMORY_GROWTH=1, but being explicit
    # prevents regressions if the default ever changes and documents intent.
    env.Append(LINKFLAGS=["-sABORTING_MALLOC=0"])

    # Do not call main immediately when the support code is ready.
    env.Append(LINKFLAGS=["-sINVOKE_RUN=0"])

    # callMain for manual start, cwrap for the mono version.
    # Make sure also to have those memory-related functions available.
    heap_arrays = [f"HEAP{heap_type}{heap_size}" for heap_size in [8, 16, 32, 64] for heap_type in ["", "U"]] + [
        "HEAPF32",
        "HEAPF64",
    ]
    env["EXPORTED_RUNTIME_METHODS"] += ["callMain", "cwrap"] + heap_arrays
    env["EXPORTED_FUNCTIONS"] += ["_malloc", "_free"]

    # Add code that allow exiting runtime.
    env.Append(LINKFLAGS=["-sEXIT_RUNTIME=1"])

    # This workaround creates a closure that prevents the garbage collector from freeing the WebGL context.
    # We also only use WebGL2, and changing context version is not widely supported anyway.
    env.Append(LINKFLAGS=["-sGL_WORKAROUND_SAFARI_GETCONTEXT_BUG=0"])

    # Disable GDScript LSP (as the Web platform is not compatible with TCP).
    env.Append(CPPDEFINES=["GDSCRIPT_NO_LSP"])
