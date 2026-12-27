#version 460

#include "shared.inc.glsl"

layout(binding = 8, scalar) readonly restrict uniform InstanceDatas {
    MapInstanceDataBuffer map;
	ActorModelInstanceDataBuffer actorModels;
	ActorWallInstanceDataBuffer actorWalls;
} instanceDatas;

layout(location = 0) in vec2 inVertexPosition;
layout(location = 1) in vec2 inUV;
layout(location = 2) in uint inInstanceIndex;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec3 outPosition;
layout(location = 2) out vec3 outNormal;
layout(location = 3) out float outDistance;
layout(location = 10) out vec2 outUV;
layout(location = 11) flat out uint outTextureIndex;

vec3 rotateVec3ByQuat(vec3 point, vec4 quat){ 
	return point + 2.0 * cross(quat.xyz, cross(quat.xyz, point) + quat.w * point);
}

vec3 getVec3FromVec2(const vec2 vec, const vec2 axis) {
    return vec3(vec.x * axis.x, vec.y, vec.x * axis.y);
}

void main() {
    const ActorWallInstanceData instanceData = instanceDatas.actorWalls.data[inInstanceIndex];
    outColor = instanceData.modColor;
	outPosition = rotateVec3ByQuat(getVec3FromVec2(inVertexPosition * instanceData.scale + instanceData.centerOffset, instanceData.axis), instanceData.rotationQuat) + instanceData.position;
	const float normalMultiplier = gl_VertexIndex < 6 ? 1 : -1;
	outNormal = rotateVec3ByQuat(normalMultiplier * vec3(-instanceData.axis.y, 0, instanceData.axis.x), instanceData.rotationQuat);
	outDistance = (camera.viewMatrix * vec4(outPosition, 1)).z;
	outUV = inUV * instanceData.uvScale * (instanceData.scale / vec2(16.0)) + instanceData.uvOffset;
	outTextureIndex = instanceData.textureIndex;
	gl_Position = camera.transformMatrix * vec4(outPosition, 1);
}
