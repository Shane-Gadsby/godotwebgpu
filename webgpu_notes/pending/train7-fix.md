# train 7: fallback_llvmpipe failed only on the merged branch

- **Trap (§3):** `__GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1` in a job script puts a "no GPU" Chrome on
  `xvfb-run` (no `--use-angle`) on the NVIDIA card, not llvmpipe, so a software-GL check reports `software_gl=false`. It
  looks like a regression in software detection (tasks 835/837 were suspected; neither was at fault). Before blaming code,
  compare the environment of the passing and failing runs, or read `UNMASKED_RENDERER_WEBGL`.
  `web_renderer_modes/run_modes.mjs` now drops both variables for its `webglOnGpu: false` scenarios.
