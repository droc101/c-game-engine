#version 460

#include "shared.inc.glsl"

layout(binding = 8, scalar) readonly restrict uniform InstanceDatas {
    MapInstanceDataBuffer map;
	ActorModelInstanceDataBuffer actorModels;
	ActorWallInstanceDataBuffer actorWalls;
} instanceDatas;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec2 inUV;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec3 inNormal;
layout(location = 4) in uint inInstanceIndex;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec3 outPosition;
layout(location = 2) out vec3 outNormal;
layout(location = 3) out float outDistance;
layout(location = 10) out vec2 outUV;
layout(location = 11) flat out uint outTextureIndex;

void main() {
    ActorModelInstanceData instanceData = instanceDatas.actorModels.data[inInstanceIndex];
    outColor = inColor * instanceData.materialColor * instanceData.modColor;
    const vec4 transformedPosition = instanceData.transformMatrix * vec4(inPosition, 1);
	outPosition = transformedPosition.xyz;
    outNormal = (instanceData.transformMatrix * vec4(inNormal, 0)).xyz;
    outDistance = (camera.viewMatrix * transformedPosition).z;
    outUV = inUV;
    outTextureIndex = instanceData.textureIndex;
    gl_Position = camera.transformMatrix * transformedPosition;
}
