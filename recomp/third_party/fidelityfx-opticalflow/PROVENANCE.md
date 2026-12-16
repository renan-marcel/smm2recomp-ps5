# FidelityFX SDK: Optical Flow only

The optical-flow passes of AMD's FidelityFX SDK. The frame generator "FidelityFX Optical Flow" uses them to measure
the motion between two real frames, and then makes the in-between frame with its own interpolation
(`runtime/nvn/vulkan/fg_ffx_of.cpp`, `runtime/nvn/vulkan/shaders/fg_of_interp.comp`). Optical Flow alone makes no
image and is not FSR 3 Frame Generation. Plan: `docs/superpowers/plans/2026-12-16-ps5-framegen.md`, task 8.

- Upstream: https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK
- Version: v1.1.4 (Optical Flow 1.1.2), commit `c6efa6bf7f2027b3ec94f28578bb5965eabb9e55`
- Licence: MIT, in `LICENSE.txt`. Keep it with any distribution.
- Copied, unmodified, from PS5 Longshot Plus `c359be1e429bd16c615539ba42ba78aecdc44627` (GPL-3.0). The SDK files
  there come unmodified from the SDK revision above (its `third_party/fidelityfx-sdk/PROVENANCE.md`, tree-sha256
  `40998920…`).

| Here | What | From |
|---|---|---|
| `include/FidelityFX/gpu/ffx_*.h` | the GPU common core the passes include | SDK `sdk/include/FidelityFX/gpu/` |
| `include/FidelityFX/gpu/opticalflow/` | the passes' functions, resources and binding slots | SDK, the same path |
| `include/FidelityFX/gpu/spd/` | the single-pass downsampler the luminance pyramid uses | SDK, the same path |
| `shaders/*.glsl` | the seven passes, as the SDK's Vulkan backend compiles them | SDK `sdk/src/backends/vk/shaders/opticalflow/` |
| `spv/fsr3_of_*_comp_spv.h` | those seven passes as SPIR-V (`uint32_t FSR3_OF_<PASS>_COMP_SPV[]`) | Longshot `gpu/vk/shaders/`, compiled there by `scripts/shaders.py` with `glslangValidator -V --target-env vulkan1.3 -DFFX_GPU=1 -DFFX_GLSL=1 -I include/FidelityFX/gpu -I include/FidelityFX/gpu/opticalflow` (glslang 11.16.2 / 1116.2.0, the version the headers state) |

The pass order, binding lists, constant layout (`cbOF`, `cbOF_SPD`) and dispatch sizes `fg_ffx_of.cpp` uses are
AMD's (`sdk/src/components/opticalflow/ffx_opticalflow.cpp`), written out as Longshot's `gpu/vk/vk_fsr3fi.cpp` writes
them (GPL-3.0, the same licence as this project).
