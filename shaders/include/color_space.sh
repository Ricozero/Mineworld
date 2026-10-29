#ifndef MINEWORLD_COLOR_SPACE_SH
#define MINEWORLD_COLOR_SPACE_SH

float srgbToLinear(float value)
{
    return value <= 0.04045 ? value / 12.92 : pow(max((value + 0.055) / 1.055, 0.0), 2.4);
}

vec3 srgbToLinear(vec3 color)
{
    return vec3(srgbToLinear(color.r), srgbToLinear(color.g), srgbToLinear(color.b));
}

#endif
