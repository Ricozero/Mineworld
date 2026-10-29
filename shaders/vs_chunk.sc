$input a_position, a_color0, a_texcoord0, a_texcoord1
$output v_color0, v_texcoord1

#include <bgfx/bgfx_shader.sh>

void main()
{
    vec3 blockPos = floor(a_position * 255.0 + 0.5);
    gl_Position = mul(u_modelViewProj, vec4(blockPos, 1.0));
    v_color0 = a_color0;
    vec2 uv = floor(a_texcoord0 * 255.0 + 0.5);
    float layer = floor(a_texcoord1 * 32767.0 + 0.5);
    v_texcoord1 = vec3(uv, layer);
}
