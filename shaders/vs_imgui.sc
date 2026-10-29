$input a_position, a_color0, a_texcoord0
$output v_color0, v_texcoord0

#include <bgfx/bgfx_shader.sh>
#include "color_space.sh"

void main() {
    gl_Position = mul(u_modelViewProj, vec4(a_position.xy, 0.0, 1.0));
    v_color0 = vec4(srgbToLinear(a_color0.rgb), a_color0.a);
    v_texcoord0 = a_texcoord0;
}

