# Load-ramp benchmark: content carried at 20.0 fps

- date: 2026-12-22 01:52 AEST
- machine: CHI, AMD Ryzen 9 7900X 12-Core Processor, 61 GB RAM
- gpu: NVIDIA GeForce RTX 4080 SUPER, 16376 MiB, driver 620.73.04
- os: Zorin OS 18.2, kernel 7.0.0-44-generic, 1920x1080 @ 60.00
- chrome: Google Chrome 159.0.8154.112
- firefox: Playwright Firefox build 1555 (157.0)
- engine: 4.8.stable.webgpu.custom_build.4a388120b (native legs, WebGPU export)
- webgl: official 4.8.stable template, exported with 4.8.stable.official.6b1d9928d
- tree: 4a388120b7a webgpu-4.8
- settings: target_fps=20 max_s=180 mem_mb=1400 repeat=2 capped=0 legs=native_vulkan_fp,native_compat,webgl,webgpu_mobile,webgpu_fp,firefox_webgpu_fp ramps=all

N = the amount of content at which the frame rate falls to 20.0 fps (mean frame time over a 2 s window after a 1 s settle, a below-target window confirmed by a second one; crossing interpolated in log space between the last N above and the first N below). Higher is better. `>=` = a lower bound: the leg hit the N or time cap without falling to the target. `(mem)` = stopped by the memory budget (mem_mb, the web heap is 2 GB): memory-limited, not a frame-rate crossing. `(failed)` = the run died (device lost, crash, stall; reason in the per-run table): the last N measured above the target.

## N per leg

Median of the runs; every run's N is in the repeatability table.

| ramp | one unit of N | native Vulkan F+ | native Compat (GL) | WebGL (official) | WebGPU Mobile | WebGPU F+ | Firefox WebGPU |
|---|---|---:|---:|---:|---:|---:|---:|
| draws | 1 MeshInstance3D, own material, 12 tris (draw-call CPU) | >=85,440 (mem) | 47,138 | 29,053 | 53,564 | 45,412 | 26,560 |
| nodes | draws unit + 1 GDScript transform update/frame | 48,890 | 31,449 | 21,467 | 35,562 | 32,743 | 21,439 |
| fill | 1 full-screen blended quad, 64-iteration ALU shader | 1,080 | 1,071 | 1,077 | 764 | 734 | 701 |
| lit | 1 PBR sphere (9.2k tris) under 7 shadowed lights | 27,070 | 7,047 | 4,349 | 34,366 | 26,596 | 21,389 |
| particles | 1 GPUParticles3D emitter of 2048 particles | 6,517 | 1,547 | 1,490 | 2,314 | 2,222 | 621 |

## Ratios

a / b = N_a / N_b: "WebGPU F+ / WebGL = 3.20x (+220%)" means WebGPU Forward+ carried 3.2 times the load WebGL did at 20.0 fps on that ramp.

| ramp | WebGPU F+ / WebGL | WebGPU Mobile / WebGL | WebGPU F+ / native Vulkan | WebGL / native Compat | F+ / Mobile (web) | Firefox / Chrome WebGPU |
|---|---:|---:|---:|---:|---:|---:|
| draws | 1.56x (+56%) | 1.84x (+84%) | <=0.53x (-47%) | 0.62x (-38%) | 0.85x (-15%) | 0.58x (-42%) |
| nodes | 1.53x (+53%) | 1.66x (+66%) | 0.67x (-33%) | 0.68x (-32%) | 0.92x (-8%) | 0.65x (-35%) |
| fill | 0.68x (-32%) | 0.71x (-29%) | 0.68x (-32%) | 1.01x (+1%) | 0.96x (-4%) | 0.96x (-4%) |
| lit | 6.12x (+512%) | 7.90x (+690%) | 0.98x (-2%) | 0.62x (-38%) | 0.77x (-23%) | 0.80x (-20%) |
| particles | 1.49x (+49%) | 1.55x (+55%) | 0.34x (-66%) | 0.96x (-4%) | 0.96x (-4%) | 0.28x (-72%) |

## Repeatability

Every run's N (with its status when it is not a frame-rate crossing), the median, and the spread.

| leg | ramp | runs | N per run | median | spread (max-min)/median |
|---|---|---:|---|---:|---:|
| native Vulkan F+ | draws | 2 | 85,482 (mem_cap), 85,398 (mem_cap) | >=85,440 (mem) | 0.1% |
| native Vulkan F+ | nodes | 2 | 48,677, 49,102 | 48,890 | 0.9% |
| native Vulkan F+ | fill | 2 | 1,081, 1,078 | 1,080 | 0.3% |
| native Vulkan F+ | lit | 2 | 27,067, 27,074 | 27,070 | 0.0% |
| native Vulkan F+ | particles | 2 | 6,484, 6,549 | 6,517 | 1.0% |
| native Compat (GL) | draws | 2 | 46,603, 47,673 | 47,138 | 2.3% |
| native Compat (GL) | nodes | 2 | 31,136, 31,761 | 31,449 | 2.0% |
| native Compat (GL) | fill | 2 | 1,071, 1,071 | 1,071 | 0.0% |
| native Compat (GL) | lit | 2 | 6,895, 7,200 | 7,047 | 4.3% |
| native Compat (GL) | particles | 2 | 1,548, 1,545 | 1,547 | 0.2% |
| WebGL (official) | draws | 2 | 28,838, 29,268 | 29,053 | 1.5% |
| WebGL (official) | nodes | 2 | 21,445, 21,488 | 21,467 | 0.2% |
| WebGL (official) | fill | 2 | 1,077, 1,077 | 1,077 | 0.0% |
| WebGL (official) | lit | 2 | 4,322, 4,376 | 4,349 | 1.2% |
| WebGL (official) | particles | 2 | 1,490, 1,491 | 1,490 | 0.1% |
| WebGPU Mobile | draws | 2 | 53,415, 53,713 | 53,564 | 0.6% |
| WebGPU Mobile | nodes | 2 | 37,392, 33,733 | 35,562 | 10.3% |
| WebGPU Mobile | fill | 2 | 764, 764 | 764 | 0.0% |
| WebGPU Mobile | lit | 2 | 34,372, 34,360 | 34,366 | 0.0% |
| WebGPU Mobile | particles | 2 | 2,309, 2,319 | 2,314 | 0.4% |
| WebGPU F+ | draws | 2 | 45,156, 45,667 | 45,412 | 1.1% |
| WebGPU F+ | nodes | 2 | 32,963, 32,522 | 32,743 | 1.3% |
| WebGPU F+ | fill | 2 | 734, 734 | 734 | 0.0% |
| WebGPU F+ | lit | 2 | 26,597, 26,594 | 26,596 | 0.0% |
| WebGPU F+ | particles | 2 | 2,205, 2,240 | 2,222 | 1.6% |
| Firefox WebGPU | draws | 2 | 26,476, 26,643 | 26,560 | 0.6% |
| Firefox WebGPU | nodes | 2 | 21,782, 21,096 | 21,439 | 3.2% |
| Firefox WebGPU | fill | 2 | 693, 710 | 701 | 2.5% |
| Firefox WebGPU | lit | 2 | 21,445, 21,334 | 21,389 | 0.5% |
| Firefox WebGPU | particles | 2 | 609, 632 | 621 | 3.8% |

## Legs

| leg | engine | renderer reported | driver | viewport | GPU | browser |
|---|---|---|---|---|---|---|
| native Vulkan F+ | 4.8-stable_(custom_build) | forward_plus | vulkan | 1280x720 | NVIDIA NVIDIA GeForce RTX 4080 SUPER | - |
| native Compat (GL) | 4.8-stable_(custom_build) | gl_compatibility | opengl3 | 1280x720 | NVIDIA NVIDIA GeForce RTX 4080 SUPER | - |
| WebGL (official) | 4.8-stable_(official) | gl_compatibility | opengl3 | 1280x720 | ANGLE (NVIDIA Corporation, NVIDIA GeForce RTX 4080 SUPER/PCI | chrome uncapped=1 canvas=1280x720 |
| WebGPU Mobile | 4.8-stable_(custom_build) | mobile | webgpu | 1280x720 | nvidia/lovelace/ | chrome uncapped=1 canvas=1280x720 |
| WebGPU F+ | 4.8-stable_(custom_build) | forward_plus | webgpu | 1280x720 | nvidia/lovelace/ | chrome uncapped=1 canvas=1280x720 |
| Firefox WebGPU | 4.8-stable_(custom_build) | forward_plus | webgpu | 1280x720 | ?/?/ | firefox uncapped=1 canvas=1280x720 |

Per-step detail: the `[RAMP]` lines in each log. Units of N and the method: `godot/load_ramp/ramp.gd`.
