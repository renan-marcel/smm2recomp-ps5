// The startup splash's logo: one quad (runtime/nvn/vulkan/splash_screen.c).
//   glslangValidator -V --target-env vulkan1.3 --vn SPLASH_VERT_SPV -o splash_vert_spv.h splash.vert
#version 450
layout(push_constant) uniform Push { vec4 rect; float opacity; } push;  // rect: left, top, right, bottom in clip space
layout(location = 0) out vec2 uv;
void main() {
    uv = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    gl_Position = vec4(mix(push.rect.xy, push.rect.zw, uv), 0.0, 1.0);
}
