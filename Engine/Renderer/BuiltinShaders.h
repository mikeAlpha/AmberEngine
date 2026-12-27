#pragma once

namespace BuiltinShaders
{
    inline const char* LIT_VERTEX = R"glsl(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aUV;
layout (location = 3) in vec3 aColor;
layout (location = 4) in vec3 aInstanceOffset;

out vec3 vFragPos;
out vec3 vNormal;
out vec3 vColor;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform int uInstanced;

void main()
{
    vec4 worldPos = uModel * vec4(aPos + (uInstanced != 0 ? aInstanceOffset : vec3(0.0)), 1.0);
    vFragPos = worldPos.xyz;
    vNormal = normalize(mat3(transpose(inverse(uModel))) * aNormal);
    vColor = aColor;
    gl_Position = uProjection * uView * worldPos;
}
)glsl";

    inline const char* LIT_FRAGMENT = R"glsl(
#version 330 core
out vec4 FragColor;

in vec3 vFragPos;
in vec3 vNormal;
in vec3 vColor;

#define MAX_POINT_LIGHTS 16

struct PointLight
{
    vec3 position;
    vec3 color;
    float radius;
};

uniform vec3 uViewPos;
uniform vec3 uEmissive;
uniform float uRoughness;
uniform vec3 uDiffuse;
uniform float uDamageFlash;
uniform float uAmbient;

uniform int uFlashlightOn;
uniform vec3 uFlashPos;
uniform vec3 uFlashDir;
uniform float uFlashIntensity;

uniform int uNumLights;
uniform PointLight uLights[MAX_POINT_LIGHTS];

uniform vec3 uFogColor;
uniform float uFogDensity;

uniform int uInspectorMode;

void main()
{
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uViewPos - vFragPos);
    vec3 baseColor = vColor * uDiffuse;
    vec3 lit = baseColor * uAmbient;

    if (uInspectorMode != 0)
    {
        vec3 keyDir = normalize(vec3(0.55, 0.85, 0.65));
        vec3 fillDir = normalize(vec3(-0.7, 0.3, -0.5));
        float d1 = max(dot(N, keyDir), 0.0);
        float d2 = max(dot(N, fillDir), 0.0) * 0.35;
        vec3 H = normalize(keyDir + V);
        float spec = pow(max(dot(N, H), 0.0), mix(48.0, 8.0, uRoughness)) * 0.35;
        lit = baseColor * (0.28 + d1 * 0.82 + d2) + vec3(spec) + uEmissive * 0.9;
        FragColor = vec4(clamp(lit, 0.0, 1.0), 1.0);
        return;
    }

    if (uFlashlightOn != 0 && uFlashIntensity > 0.001)
    {
        vec3 toFrag = vFragPos - uFlashPos;
        float dist = length(toFrag);
        vec3 L = -toFrag / max(dist, 0.0001);
        float theta = dot(normalize(toFrag), normalize(uFlashDir));
        float spot = smoothstep(0.815, 0.945, theta);
        float atten = 1.0 / (1.0 + 0.09 * dist + 0.022 * dist * dist);
        float diff = max(dot(N, L), 0.0);
        vec3 H = normalize(L + V);
        float spec = pow(max(dot(N, H), 0.0), mix(42.0, 8.0, uRoughness)) * 0.28;
        vec3 flashColor = vec3(1.0, 0.93, 0.80) * (spot * atten * uFlashIntensity);
        lit += (baseColor * diff + vec3(spec)) * flashColor;
    }

    for (int i = 0; i < uNumLights && i < MAX_POINT_LIGHTS; ++i)
    {
        vec3 toLight = uLights[i].position - vFragPos;
        float dist = length(toLight);
        float rad = max(uLights[i].radius, 0.1);
        if (dist >= rad) continue;
        vec3 L = toLight / max(dist, 0.0001);
        float falloff = clamp(1.0 - (dist / rad), 0.0, 1.0);
        falloff *= falloff;
        float diff = max(dot(N, L), 0.0);
        lit += baseColor * uLights[i].color * (0.18 + diff * 1.15) * falloff;
    }

    lit += uEmissive;
    lit = mix(lit, vec3(1.0, 0.92, 0.70), uDamageFlash);

    float viewDist = length(uViewPos - vFragPos);
    float fogFactor = clamp(exp(-pow(viewDist * uFogDensity, 2.0)), 0.0, 1.0);
    float emissiveBoost = clamp(length(uEmissive) * 0.35, 0.0, 0.65);
    vec3 finalColor = mix(uFogColor, lit, max(fogFactor, emissiveBoost));
    finalColor = finalColor / (finalColor + vec3(0.85));
    finalColor = pow(max(finalColor, vec3(0.0)), vec3(1.0 / 1.12));

    FragColor = vec4(finalColor, 1.0);
}
)glsl";

    inline const char* UNLIT_VERTEX = R"glsl(
#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 uMVP;
void main()
{
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)glsl";

    inline const char* UNLIT_FRAGMENT = R"glsl(
#version 330 core
out vec4 FragColor;
uniform vec4 uColor;
void main()
{
    FragColor = uColor;
}
)glsl";
}
