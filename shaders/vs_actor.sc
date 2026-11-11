$input a_position, a_color0, a_normal
$output v_color0

#include <bgfx/bgfx_shader.sh>
#include <world_lighting.sh>

void main()
{
    gl_Position = mul(u_modelViewProj, vec4(a_position, 1.0));
    v_color0 = vec4(a_color0.rgb * worldLighting(a_normal.xyz), a_color0.a);
}
