#pragma nvim_glsl INCLUDE_ONLY_HEADER

#pragma nvim_glsl source_types(frag,vert)
#pragma nvim_glsl source_files(depth_only.frag,actor/model/depth_only.vert,actor/wall/depth_only.vert,map/depth_only.vert,map/opaque_materials_depth_only.vert)

#define DEPTH_ONLY
#include "shared.inc.glsl"

layout(constant_id = 0) const uint LIGHT_COUNT = 1;

layout(push_constant) uniform PushConstants {
    uint lightType;
    uint lightIndex;
    uint faceIndex;
    uint cascadeIndex;
} pushConstants;

layout(set = 0, binding = 6, scalar) readonly restrict uniform LightsData {
    float cascadeDepths[4];
	mat4 cascadeMatrices[4];
    Light lights[LIGHT_COUNT == 0 ? 1 : LIGHT_COUNT];
} lightsData;

const mat4 pointLightViewMatrices[6] = {
	mat4(
         0,  0, -1,  0,
         0,  1,  0,  0,
         1,  0,  0,  0,
         0,  0,  0,  1
	),
    mat4(
         0,  0,  1,  0,
         0,  1,  0,  0,
        -1,  0,  0,  0,
         0,  0,  0,  1
	),
	mat4(
        -1,  0,  0,  0,
         0,  0, -1,  0,
         0, -1,  0,  0,
         0,  0,  0,  1
	),
	mat4(
        -1,  0,  0,  0,
         0,  0,  1,  0,
         0,  1,  0,  0,
         0,  0,  0,  1
	),
	mat4(
        -1,  0,  0,  0,
         0,  1,  0,  0,
         0,  0, -1,  0,
         0,  0,  0,  1
	),
	mat4(
         1,  0,  0,  0,
         0,  1,  0,  0,
         0,  0,  1,  0,
         0,  0,  0,  1
	),
};
