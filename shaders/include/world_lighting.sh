#ifndef WORLD_LIGHTING_SH
#define WORLD_LIGHTING_SH

uniform vec4 u_sunDirection;
uniform vec4 u_sunColor;
uniform vec4 u_moonColor;
uniform vec4 u_ambientColor;

vec3 worldLighting(vec3 packedNormal)
{
    vec3 normal = normalize(packedNormal * 255.0 - 128.0);
    float sunDiffuse = max(dot(normal, u_sunDirection.xyz), 0.0);
    float moonDiffuse = max(dot(normal, -u_sunDirection.xyz), 0.0);
    return u_ambientColor.rgb + u_sunColor.rgb * sunDiffuse + u_moonColor.rgb * moonDiffuse;
}

#endif
