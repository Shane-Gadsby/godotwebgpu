# GCC sanitizer editor: the link ran out of 2 GB of PC-relative reach

## What was wrong

CI job "Editor with doubles and GCC sanitizers" (`dev_build=yes scu_build=yes precision=double use_asan=yes use_ubsan=yes
linker=lld`, GCC 13.3, lld 18.1.3, `-mcmodel=medium`) failed at the link with `relocation R_X86_64_PC32 out of range:
2453888023` against `__asan_option_detect_stack_use_after_return` and `__ubsan_vptr_type_cache`. lld stops at 20 errors, so
the log shows one object only.

I reproduced it with the CI flags and the same toolchain in a worktree (compile 36 minutes at -j6, then the link in 10 s,
so link experiments are cheap). The local link failed the same way, with different first victims (basisu code referencing
`.lbss`), which is what a bigger-than-2 GB image does. Linked with `--noinhibit-exec`, the layout was:

| section | size |
|---|---|
| `.text` | 854 MB |
| `.data` | 817 MB |
| `.ldata` | 773 MB |
| `.lbss` | 80 MB |
| `.rela.dyn` | 1.4 GB |

First `.text` byte to the end of `.lbss` is 2.45 GB, the CI figure exactly. `.ldata` is the ASan global descriptor table
(`.LASAN0`, 1083 of them, the biggest 30 MB). At -O0 UBSan emits a data record per check, and ASan instruments each record as
a global: a descriptor, a relocation and redzone padding. About 12 million globals. Nothing in the code model fixes this:
`-mcmodel=medium` already moves objects over 64 KB out of reach, and everything left (`.text`, `.data`, `.bss`) plus the
large sections must still sit within 2 GB of the code for references the compiler could not know were large.

## The fix

`ccflags=--param=asan-globals=0` on that one job in `.github/workflows/linux_builds.yml` (GCC only; the other jobs are
unchanged). Rebuilt everything with it:

| | before | after |
|---|---|---|
| binary | 4.4 GB | 1.9 GB |
| `.data` | 817 MB | 405 MB |
| `.ldata` | 773 MB | 0.5 MB |
| `.rela.dyn` | 1.4 GB | 0.54 GB |
| first `.text` to end of `.lbss` | 2.45 GB | 1.35 GB |

The link succeeds with no errors. The editor starts and `--test --test-case="*[String]*"` passes (98 cases). A small
program built with the same flags still reports heap and stack buffer overflows from ASan, and UBSan's `bounds` still
reports an out-of-range index into a global array.

## Trade-off

Given up, in this job only: ASan's global-buffer-overflow detection through pointers, and the init-order check on static
variables. Everything else in ASan (heap, stack, use-after-free, leaks) and every UBSan check stay on. The clang sanitizer
job still instruments globals.

Other options weighed: dropping `-mcmodel=medium` (makes it worse, the whole image must then be within 2 GB); reordering
`.ldata` after `.lbss` (needs a linker script, lld 18 has no `-z lrodata-after-bss`, and it leaves a 200 MB margin); dropping
UBSan checks such as `vptr`, `null` or `pointer-overflow` (loses more bug-finding than the globals do); `-O1` (the job
runs under `werror`, and GCC's flow-dependent warnings at -O1 would be a separate round of CI fixes).

## Residual risk

The margin is now about 800 MB under the 2 GiB limit, and the span grows with the code. The local binary was built from
`ff4b3547910`, not the exact commit CI failed on. The run on GitHub is the final check. If it grows again, the next step
is the linker script or dropping a UBSan check, and `ldata`/`data` are the sections to watch (`readelf -SW`).

## Docs

Nothing for the docs site or wiki.
