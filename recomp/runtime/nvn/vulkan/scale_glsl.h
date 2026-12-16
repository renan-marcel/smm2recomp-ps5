// The scaling filter's pass (runtime/nvn/scale_filter.h; exec.c post_process runs it as "scale.frag", shaders.c serves
// it): one axis of a separable Catmull-Rom / Lanczos-3 resample, in linear light. The same loop as scale_filter.c
// scale_axis_f (its float mirror, tested against a double reference): p = o + (j + 0.5) r - 0.5, s = max(1, r), the
// samples i in (p - R s, p + R s], w = K((p - i) / s) / s, the index clamped to the active part after its weight is
// taken, normalised; a near-zero sum takes the nearest sample. At most 24 samples (Lanczos at a 4x reduction:
// scale_decide refuses more).
//   binding 0: the input, read with texelFetch (the other axis 1:1)
//   pc.a = (r = n / m, o, s, n)   on this pass's axis: ratio, the active part's origin and length in texels
//   pc.b = (axis 0 x / 1 y, kernel 1 Catmull-Rom / 2 Lanczos, decode_in, encode_out)
//   decode_in: the input is RGBA8 holding sRGB-encoded values -> linear (else: already linear, RGBA16F)
//   encode_out: the output is RGBA8: clamped to 0..1, sRGB-encoded (else: linear, RGBA16F keeps the negative lobes
//   between the axes)
// The image is opaque, as it is presented (present.frag writes rgb, 1): whatever alpha the game left is not used - a
// premultiplication by it would darken the picture - and 1 is written.
// Checked by tools/test_scale_glsl.sh (glslangValidator, spirv-val).
#pragma once

static const char k_scale_frag[] =
    "#version 450\n"
    "layout(set = 0, binding = 0) uniform sampler2D t;\n"
    "layout(push_constant) uniform P { vec4 a; vec4 b; } pc;\n"
    "layout(location = 0) out vec4 o;\n"
    "float sincf(float x) {\n"
    "  float px = 3.14159265358979 * x;\n"
    "  return px * px < 1e-8 ? 1.0 - px * px / 6.0 : sin(px) / px;\n"
    "}\n"
    "float kernel(float x) {\n"
    "  float u = abs(x);\n"
    "  if (pc.b.y < 1.5) {\n"
    "    if (u < 1.0) return (1.5 * u - 2.5) * u * u + 1.0;\n"
    "    if (u < 2.0) return ((-0.5 * u + 2.5) * u - 4.0) * u + 2.0;\n"
    "    return 0.0;\n"
    "  }\n"
    "  return u < 3.0 ? sincf(x) * sincf(x / 3.0) : 0.0;\n"
    "}\n"
    "vec3 to_linear(vec3 c) {\n"
    "  return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045)));\n"
    "}\n"
    "vec3 to_srgb(vec3 c) {\n"
    "  return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, greaterThan(c, vec3(0.0031308)));\n"
    "}\n"
    "vec4 fetch(int i, ivec2 at, bool on_y) {\n"
    "  vec4 c = texelFetch(t, on_y ? ivec2(at.x, i) : ivec2(i, at.y), 0);\n"
    "  if (pc.b.z > 0.5) c.rgb = to_linear(clamp(c.rgb, 0.0, 1.0));\n"
    "  c.a = 1.0;\n"
    "  return c;\n"
    "}\n"
    "void main() {\n"
    "  ivec2 at = ivec2(gl_FragCoord.xy);\n"
    "  bool on_y = pc.b.x > 0.5;\n"
    "  float r = pc.a.x, s = pc.a.z, R = (pc.b.y < 1.5 ? 2.0 : 3.0) * s;\n"
    "  int lo = int(pc.a.y), hi = int(pc.a.y + pc.a.w) - 1;\n"
    "  float j = float(on_y ? at.y : at.x);\n"
    "  float p = pc.a.y + (j + 0.5) * r - 0.5;\n"
    "  int first = int(floor(p - R)) + 1, last = int(floor(p + R));\n"
    "  vec4 acc = vec4(0.0);\n"
    "  float wsum = 0.0;\n"
    "  for (int k = 0; k < 24; k++) {\n"
    "    int i = first + k;\n"
    "    if (i > last) break;\n"
    "    float w = kernel((p - float(i)) / s) / s;\n"
    "    acc += fetch(clamp(i, lo, hi), at, on_y) * w;\n"
    "    wsum += w;\n"
    "  }\n"
    "  vec4 c = abs(wsum) < 1e-6 ? fetch(clamp(int(floor(p + 0.5)), lo, hi), at, on_y) : acc / wsum;\n"
    "  if (pc.b.w > 0.5) c.rgb = to_srgb(clamp(c.rgb, 0.0, 1.0));\n"
    "  o = vec4(c.rgb, 1.0);\n"
    "}\n";
