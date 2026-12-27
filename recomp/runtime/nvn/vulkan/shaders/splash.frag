// The startup splash's logo: its own colours, its alpha times the fade (straight alpha).
//   glslangValidator -V --target-env vulkan1.3 --vn SPLASH_FRAG_SPV -o splash_frag_spv.h splash.frag
#version 450
layout(push_constant) uniform Push { vec4 rect; float opacity; } push;
layout(binding = 0) uniform sampler2D logo;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() {
    color = texture(logo, uv);
    color.a *= push.opacity;
}
