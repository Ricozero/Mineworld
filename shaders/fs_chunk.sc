$input v_color0, v_texcoord1

#include <bgfx/bgfx_shader.sh>

uniform vec4 u_chunkFade;
SAMPLER2DARRAY(s_blockTextures, 0);

float bayer2(vec2 pixel)
{
    vec2 bit = mod(pixel, 2.0);
    return 2.0 * bit.x + 3.0 * bit.y - 4.0 * bit.x * bit.y;
}

float bayer8(vec2 pixel)
{
    float rank = 16.0 * bayer2(pixel) + 4.0 * bayer2(floor(pixel * 0.5)) + bayer2(floor(pixel * 0.25));
    return (rank + 0.5) / 64.0;
}

void main()
{
    if (u_chunkFade.x < 1.0 && u_chunkFade.x <= bayer8(floor(gl_FragCoord.xy)))
    {
        discard;
    }
    gl_FragColor = texture2DArray(s_blockTextures, v_texcoord1) * v_color0;
}
