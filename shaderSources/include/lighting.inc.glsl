#pragma nvim_glsl INCLUDE_ONLY_HEADER

#pragma nvim_glsl source_types(frag)
#pragma nvim_glsl source_files(map/shaded.frag,model/shaded.frag)

#ifdef __NVIM__
#define USE_CLUSTERED
#define TRUE_ALPHA_SHADOWS
// #define DISABLE_SHADOWS
#define USE_RAYTRACING
#endif

#include "model_fragment.inc.glsl"

#ifdef USE_RAYTRACING
#extension GL_EXT_ray_query : enable
#endif

layout(constant_id = 1) const uint LIGHT_COUNT = 1;
layout(constant_id = 2) const bool HAS_STATIC_LIGHT = true;
layout(constant_id = 3) const uint SHADOW_MAP_ATLAS_SIZE = 4096;
layout(constant_id = 4) const uint SAMPLE_COUNT = 32;
layout(constant_id = 5) const float SAMPLE_RADIUS = 4.0;

layout(constant_id = 6) const bool ENABLE_BAKED_LIGHTING = true;

const float MIN_BRIGHTNESS = 1.0 / 256.0;

layout(set = 0, binding = 4, scalar) readonly restrict uniform GlobalLightingBuffer {
	vec4 color;
	float exposure;
} globalLighting;
layout(set = 0, binding = 5, scalar) readonly restrict uniform FogBuffer {
	vec3 color;
	float colorAlpha;
	float start;
	float end;
} fog;
layout(set = 0, binding = 6, scalar) readonly restrict uniform LightsData {
    float cascadeDepths[4];
	mat4 cascadeMatrices[4];
    Light lights[LIGHT_COUNT == 0 ? 1 : LIGHT_COUNT];
} lightsData;
layout(binding = 8, scalar) readonly restrict uniform InstanceDatas {
    MapInstanceDataBuffer map;
	ActorModelInstanceDataBuffer actorModels;
	ActorWallInstanceDataBuffer actorWalls;
} instanceDatas;
layout(set = 0, binding = 9, scalar) readonly restrict buffer Clusters {
    Cluster clusters[512];
} clusters;
layout(set = 0, binding = 10, scalar) readonly restrict uniform SoftShadowKernels {
    vec2 kernels[SAMPLE_COUNT == 0 ? 1 : SAMPLE_COUNT];
} softShadowKernels;

layout(set = 0, binding = 7) uniform sampler2DShadow shadowMapAtlases[2];
#define directionalLightShadowMapAtlas (shadowMapAtlases[0])
#define shadowMapAtlas (shadowMapAtlases[1])

#ifdef USE_RAYTRACING
layout(set = 1, binding = 0) uniform accelerationStructureEXT topLevelAccelerationStructure;
#endif

layout(location = 1) in vec3 inPosition;
layout(location = 2) in vec3 inNormal;
layout(location = 3) in float inDistance;

uint getCascadeIndex(const float distance) {
#ifdef USE_RAYTRACING
    return 0;
#endif
    for (uint cascadeIndex = 0; cascadeIndex < 4; ++cascadeIndex) {
        if (distance < lightsData.cascadeDepths[cascadeIndex]) {
            return cascadeIndex;
        }
    }
    return 4;
}

uint getClusterIndex(const vec3 position, const float distance) {
	const float cameraDepth = camera.farPlane - camera.nearPlane;
	const vec4 transformedPosition = camera.transformMatrix * vec4(position, 1);
    const vec3 floatingCluster = vec3(transformedPosition.xy / (2 * transformedPosition.w) + 0.5, (distance - camera.nearPlane) / cameraDepth) * 8;
	const uvec3 cluster = uvec3(clamp(floatingCluster, vec3(0), vec3(7.99999)));
	return cluster.x + 8 * cluster.y + 64 * cluster.z;
}

float getLightBrightness(const Light light, const float distance, const float angularDistance) {
    if (DEBUG_RENDERING == DEBUG_RENDERING_NO_LIGHT_FALLOFF) {
        return 1.0;
    }
    if (light.type == LIGHT_TYPE_DIRECTIONAL) {
        return light.brightness;
    }
    float multiplierSquared = light.attenuationMultiplier * light.attenuationMultiplier;
    float brightness = (multiplierSquared * light.brightness) /
        (multiplierSquared * light.constantAttenuation +
            light.attenuationMultiplier * light.linearAttenuation * distance +
            light.quadraticAttenuation * distance * distance);
    if (light.type == LIGHT_TYPE_SPOT) {
        if (angularDistance < light.brightSin) {
            brightness *= 0.75 + 0.25 * (light.brightSin - angularDistance) / light.brightSin;
        } else {
            brightness *= 0.75 * (light.fadingSin - angularDistance) / (light.fadingSin - light.brightSin);
        }
    }
    return brightness;
}

#ifndef USE_RAYTRACING
float sampleShadowMapInternal(nonuniformEXT sampler2DShadow shadowMap, const vec2 uv, const float depth, const float size) {
    if (SAMPLE_COUNT == 0) {
        return texture(shadowMap, vec3(uv, depth));
    }

    const float r = coordHash();
    const float sr = size * sin(r);
    const float cr = size * cos(r);
    const mat2 diskRotation = mat2(vec2(cr, -sr), vec2(sr, cr));

    float factors[SAMPLE_COUNT == 0 ? 1 : SAMPLE_COUNT];
    for (uint i = 0; i < SAMPLE_COUNT; i++) {
        factors[i] = texture(shadowMap, vec3(uv + diskRotation * softShadowKernels.kernels[i], depth));
    }
    for (uint i = 1; i < SAMPLE_COUNT; i++) {
        factors[0] += factors[i];
    }
    return factors[0] / float(SAMPLE_COUNT);
}

float sampleShadowMap(const vec2 uv, const float depth, const FrustumShadowMap shadowMap) {
    return sampleShadowMapInternal(shadowMapAtlas, ((uv * 0.5 + 0.5) * shadowMap.resolution + shadowMap.offset) / SHADOW_MAP_ATLAS_SIZE, depth, SAMPLE_RADIUS / SHADOW_MAP_ATLAS_SIZE);
}

float sampleDirectionalShadowMap(const uint cascadeIndex, const vec3 coord, const float resolution) {
    return sampleShadowMapInternal(directionalLightShadowMapAtlas, (coord.xy * 0.25 + 0.25 + vec2(cascadeIndex % 2, cascadeIndex / 2) * 0.5) , coord.z, SAMPLE_RADIUS / (2 * resolution));
}
#endif

#ifdef USE_RAYTRACING
float mapShadowFactor(rayQueryEXT rayQuery, const uint instanceIndex) {
    MapInstanceData instanceData = instanceDatas.map.data[instanceIndex];
    if ((instanceData.textureIndex & (1 << 28)) == 0) {
        const vec2 barycentricCoords = rayQueryGetIntersectionBarycentricsEXT(rayQuery, false);
        const float xInterpolationFactor = 1 - barycentricCoords.x - barycentricCoords.y;
        const uint baseIndex = 3 * rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, false);
        const vec2 uv = xInterpolationFactor * instanceData.vertexBuffer.vertices[instanceData.indexBuffer.indices[baseIndex + 0]].uv +
                        barycentricCoords.x * instanceData.vertexBuffer.vertices[instanceData.indexBuffer.indices[baseIndex + 1]].uv +
                        barycentricCoords.y * instanceData.vertexBuffer.vertices[instanceData.indexBuffer.indices[baseIndex + 2]].uv;
        const uint index = bitfieldExtract(instanceData.textureIndex, 0, 19);
        const uint flags = bitfieldExtract(instanceData.textureIndex, 29, 3);
        const float textureAlpha = textureLod(sampler2D(textures[nonuniformEXT(index)], samplers[(flags & 2) + 2 + (flags >> 2)]), uv, 0).a;
#ifdef TRUE_ALPHA_SHADOWS
        return textureAlpha;
#else
        return uint(!(textureAlpha < MIN_BRIGHTNESS || textureAlpha < coordHash()));
#endif
    }
    return 1;
}

float actorModelShadowFactor(rayQueryEXT rayQuery, const uint instanceIndex) {
    const uint baseIndex = 3 * rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, false);
    ActorModelInstanceData instanceData = instanceDatas.actorModels.data[instanceIndex];
    float alpha = instanceData.modColor.a * instanceData.materialColor.a;
    if (alpha < MIN_BRIGHTNESS) {
        return 0;
    }
#ifndef TRUE_ALPHA_SHADOWS
    const float cutoff = coordHash();
    if (alpha < cutoff) {
        return 0;
    }
#endif
    // TODO: It might be faster to hoist the texture read, since the compiler can't hoist it across branches
    const ActorModelVertex v0 = instanceData.vertexBuffer.vertices[instanceData.indexBuffer.indices[baseIndex + 0]];
    const ActorModelVertex v1 = instanceData.vertexBuffer.vertices[instanceData.indexBuffer.indices[baseIndex + 1]];
    const ActorModelVertex v2 = instanceData.vertexBuffer.vertices[instanceData.indexBuffer.indices[baseIndex + 2]];
    const vec2 barycentricCoords = rayQueryGetIntersectionBarycentricsEXT(rayQuery, false);
    const vec3 interpolationFactor = vec3(1 - barycentricCoords.x - barycentricCoords.y, barycentricCoords.x, barycentricCoords.y);
    alpha *= interpolationFactor.x * v0.color.a + interpolationFactor.y * v1.color.a + interpolationFactor.z * v2.color.a;
#ifdef TRUE_ALPHA_SHADOWS
    if (alpha < MIN_BRIGHTNESS) {
#else
    if (alpha < MIN_BRIGHTNESS || alpha < cutoff) {
#endif
        return 0;
    }
    if ((instanceData.textureIndex & (1 << 28)) == 0) {
        const vec2 uv = interpolationFactor.x * v0.uv + interpolationFactor.y * v1.uv + interpolationFactor.z * v2.uv;
        const uint index = bitfieldExtract(instanceData.textureIndex, 0, 19);
        const uint flags = bitfieldExtract(instanceData.textureIndex, 29, 3);
        const float textureAlpha = textureLod(sampler2D(textures[nonuniformEXT(index)], samplers[(flags & 2) + 2 + (flags >> 2)]), uv, 0).a;
#ifdef TRUE_ALPHA_SHADOWS
        return alpha * textureAlpha;
    } else {
        return alpha;
    }
#else
        alpha *= textureAlpha;
        if (alpha < MIN_BRIGHTNESS || alpha < cutoff) {
            return 0;
        }
    }
    return 1;
#endif
}

const vec2 ACTOR_WALL_UVS[6] = {
    vec2(1, 1),
    vec2(1, 0),
    vec2(0, 0),
    vec2(0, 1),
    vec2(1, 1),
    vec2(0, 0),
};

float actorWallShadowFactor(rayQueryEXT rayQuery, const uint instanceIndex) {
    ActorWallInstanceData instanceData = instanceDatas.actorWalls.data[instanceIndex];
    if (instanceData.modColor.a < MIN_BRIGHTNESS) {
        return 0;
    }
#ifndef TRUE_ALPHA_SHADOWS
    const float cutoff = coordHash();
    if (instanceData.modColor.a < cutoff) {
        return 0;
    }
#endif
    if ((instanceData.textureIndex & (1 << 28)) == 0) {
        const vec2 barycentricCoords = rayQueryGetIntersectionBarycentricsEXT(rayQuery, false);
        const float xInterpolationFactor = 1 - barycentricCoords.x - barycentricCoords.y;
        
        const uint primitiveIndex = rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, false) & 3;
        const bool front = (primitiveIndex & 2) == 0;
        const uint baseVertex = 3 * (primitiveIndex & 1);
        const vec2 uvScale = instanceData.uvScale * (instanceData.scale / vec2(16.0));
        const vec2 uvs[3] = {
            ACTOR_WALL_UVS[baseVertex + (front ? 0 : 2)] * uvScale - instanceData.uvOffset,
            ACTOR_WALL_UVS[baseVertex + 1] * uvScale - instanceData.uvOffset,
            ACTOR_WALL_UVS[baseVertex + (front ? 2 : 0)] * uvScale - instanceData.uvOffset,
        };
        const vec2 uv = xInterpolationFactor * uvs[0] + barycentricCoords.x * uvs[1] + barycentricCoords.y * uvs[2];
        const uint index = bitfieldExtract(instanceData.textureIndex, 0, 19);
        const uint flags = bitfieldExtract(instanceData.textureIndex, 29, 3);
        float alpha = textureLod(sampler2D(textures[nonuniformEXT(index)], samplers[(flags & 2) + 2 + (flags >> 2)]), uv, 0).a;
#ifdef TRUE_ALPHA_SHADOWS
        return instanceData.modColor.a * alpha;
    }
    return instanceData.modColor.a;
#else
        alpha *= instanceData.modColor.a;
        if (alpha < MIN_BRIGHTNESS || alpha < cutoff) {
            return 0;
        }
    }
    return 1;
#endif
}

float lightVisibility(const vec3 origin, const vec3 direction, const float distance) {
#ifdef DISABLE_SHADOWS
    return 1;
#endif
    rayQueryEXT rayQuery;
#ifdef TRUE_ALPHA_SHADOWS
    rayQueryInitializeEXT(rayQuery, topLevelAccelerationStructure, 0, 0xFE, origin + direction * 0.01, EPSILON, direction, distance);
#else
    rayQueryInitializeEXT(rayQuery, topLevelAccelerationStructure, gl_RayFlagsTerminateOnFirstHitEXT, 0xFE, origin + direction * 0.01, EPSILON, direction, distance);
#endif
    float visibility = 1;
    while (visibility > EPSILON && rayQueryProceedEXT(rayQuery)) {
        if (rayQueryGetIntersectionTypeEXT(rayQuery, false) != gl_RayQueryCandidateIntersectionTriangleEXT || !rayQueryGetIntersectionFrontFaceEXT(rayQuery, false)) {
            continue;
        }
        const uint instanceIndex = rayQueryGetIntersectionInstanceCustomIndexEXT(rayQuery, false);
        switch (bitfieldExtract(instanceIndex, 22, 2)) {
            case 0:
                visibility -= mapShadowFactor(rayQuery, bitfieldExtract(instanceIndex, 0, 22));
                break;
            case 1:
                visibility -= actorModelShadowFactor(rayQuery, bitfieldExtract(instanceIndex, 0, 22));
                break;
            case 2:
                visibility -= actorWallShadowFactor(rayQuery, bitfieldExtract(instanceIndex, 0, 22));
                break;
        }
    }
    return rayQueryGetIntersectionTypeEXT(rayQuery, true) == gl_RayQueryCommittedIntersectionNoneEXT ? max(visibility, 0) : 0;
}
#endif

vec3 getLightingColor(const vec3 position, const vec3 normal, const uint cascadeIndex) {
    if (LIGHT_COUNT == 0) {
        return vec3(0);
    }
    vec3 lightingColor = vec3(0);

#ifdef USE_CLUSTERED
    const uint clusterIndex = getClusterIndex(inPosition, inDistance);
    for (uint i = 0; i < clusters.clusters[clusterIndex].lightCount; i++) {
        #define light lightsData.lights[clusters.clusters[clusterIndex].lightIndices[i]]
#else
    for (uint i = 0; i < LIGHT_COUNT; i++) {
        #define light lightsData.lights[i]
#endif
        if (light.type == LIGHT_TYPE_DIRECTIONAL) {
#ifdef USE_RAYTRACING
            lightingColor += light.brightness * max(dot(light.negativeForwardDirection, normal), 0) * lightVisibility(position, light.negativeForwardDirection, 28400) * light.color;
            continue;
#else
            if (cascadeIndex == 4) {
                lightingColor += light.brightness * max(dot(light.negativeForwardDirection, normal), 0) * light.color;
                continue;
            }
            const vec4 worldPosition = lightsData.cascadeMatrices[cascadeIndex] * vec4(position, 1);
            const vec4 coord = worldPosition / worldPosition.w;
            if (coord.x >= -1 && coord.x <= 1 && coord.y >= -1 && coord.y <= 1) {
                const float factor = sampleDirectionalShadowMap(cascadeIndex, coord.xyz, light.frustumShadowMaps.shadowMaps[cascadeIndex].resolution);
                if (factor < EPSILON) {
                    continue;
                }
                lightingColor += factor * light.brightness * max(dot(light.negativeForwardDirection, normal), 0) * light.color;
            }
#endif 
        } else {
            const vec3 lightToWorld = light.position - position;
            const float distance = length(lightToWorld);
            if (distance > light.maxDistance) {
                continue;
            }
            const vec3 lightToWorldNormalized = normalize(lightToWorld);
            if (light.type == LIGHT_TYPE_SPOT) {
                const float dottedDirection = dot(lightToWorldNormalized, light.negativeForwardDirection);
                if (dottedDirection < light.fadingCos) {
                    continue;
                }
                float brightness = getLightBrightness(light, distance, sqrt(1 - dottedDirection * dottedDirection));
                if (brightness < MIN_BRIGHTNESS) {
                    continue;
                }
                brightness *= dot(lightToWorldNormalized, normal);
                if (brightness < MIN_BRIGHTNESS) {
                    continue;
                }
#ifdef USE_RAYTRACING
                brightness *= lightVisibility(position, lightToWorldNormalized, distance);
                if (brightness < MIN_BRIGHTNESS) {
                    continue;
                }
                if (light.cookieTextureIndex != 0) {
                    const vec4 worldPosition = light.transformMatrix * vec4(position, 1);
                    const vec3 cookieColor = sampleTexture(light.cookieTextureIndex - 1, (worldPosition.xy / (worldPosition.w - 0.01)) * 0.5 + 0.5).rgb;
                    lightingColor += brightness * light.color * cookieColor;
                } else {
                    lightingColor += brightness * light.color;
                }
#else
                const vec4 worldPosition = light.transformMatrix * vec4(position, 1);
                const vec4 coord = worldPosition / (worldPosition.w - 0.01);
                if (coord.x >= -1 && coord.x <= 1 && coord.y >= -1 && coord.y <= 1) {
                    const float factor = sampleShadowMap(coord.xy, coord.z, light.frustumShadowMaps.shadowMaps[0]);
                    if (factor < EPSILON) {
                        continue;
                    }
                    if (light.cookieTextureIndex != 0) {
                        const vec3 cookieColor = sampleTexture(light.cookieTextureIndex - 1, coord.xy * 0.5 + 0.5).rgb;
                        lightingColor += factor * brightness * light.color * cookieColor;
                    } else {
                        lightingColor += factor * brightness * light.color;
                    }
                }
#endif
            } else {
                float brightness = getLightBrightness(light, distance, 0);
                if (brightness < MIN_BRIGHTNESS) {
                    continue;
                }
                brightness *= dot(lightToWorldNormalized, normal);
                if (brightness < MIN_BRIGHTNESS) {
                    continue;
                }
#ifdef USE_RAYTRACING
                brightness *= lightVisibility(position, lightToWorldNormalized, distance);
                if (brightness < MIN_BRIGHTNESS) {
                    continue;
                }
                lightingColor += brightness * light.color;
            }
#else
                const vec3 lightToWorldAbs = abs(lightToWorld);
                const float scale = max(max(lightToWorldAbs.x, lightToWorldAbs.y), lightToWorldAbs.z);
                const float comparisonDepth = light.transformMatrix[2][2] + light.transformMatrix[3][2] / (scale - 0.01);
                float factor;
                if (scale == lightToWorldAbs.x) {
                    if (scale == lightToWorld.x) {
                        factor = sampleShadowMap(lightToWorld.zy / -scale, comparisonDepth, light.frustumShadowMaps.shadowMaps[0]);
                    } else {
                        factor = sampleShadowMap(vec2(lightToWorld.z, -lightToWorld.y) / scale, comparisonDepth, light.frustumShadowMaps.shadowMaps[1]);
                    }
                } else if (scale == lightToWorldAbs.y) {
                    if (scale == lightToWorld.y) {
                        factor = sampleShadowMap(lightToWorld.xz / scale, comparisonDepth, light.frustumShadowMaps.shadowMaps[2]);
                    } else {
                        factor = sampleShadowMap(vec2(lightToWorld.x, -lightToWorld.z) / scale, comparisonDepth, light.frustumShadowMaps.shadowMaps[3]);
                    }
                } else {
                    if (scale == lightToWorld.z) {
                        factor = sampleShadowMap(vec2(lightToWorld.x, -lightToWorld.y) / scale, comparisonDepth, light.frustumShadowMaps.shadowMaps[4]);
                    } else {
                        factor = sampleShadowMap(lightToWorld.xy / -scale, comparisonDepth, light.frustumShadowMaps.shadowMaps[5]);
                    }
                }
                if (factor < EPSILON) {
                    continue;
                }
                lightingColor += factor * brightness * light.color;
            }
#endif
        }
    }
    return lightingColor;
}

bool debugLighting() {
    if (DEBUG_RENDERING == DEBUG_RENDERING_DISABLED) {
        return false;
    }
    outColor = vec4(0, 0, 0, 1);
    switch (DEBUG_RENDERING) {
        case DEBUG_RENDERING_DISABLE_LIGHTING:
        case DEBUG_RENDERING_UNTEXTURED:
        case DEBUG_RENDERING_ONLY_LIGHTING:
        case DEBUG_RENDERING_NO_LIGHT_FALLOFF:
        default:
            return false;
        case DEBUG_RENDERING_NORMALS:
        {
            outColor.rgb = (normalize(inNormal) + 1) / 2.0;
            return true;
        }
        case DEBUG_RENDERING_UVS:
        {
            outColor.rg = mod(inUV, 1);
            return true;
        }
        case DEBUG_RENDERING_SHOW_CLUSTERS:
        {
            vec3 lightingColor = getLightingColor(inPosition, normalize(inNormal), getCascadeIndex(inDistance));
            const uint index = getClusterIndex(inPosition, inDistance);
            outColor.rgb += vec3(index % 8, (index / 8) % 8, 0) / 8 / (1 + index / 64) + lightingColor / 12;
            return true;
        }
        case DEBUG_RENDERING_SHOW_CLUSTER_LIGHT_COUNTS:
        {
            outColor.r = float(clusters.clusters[getClusterIndex(inPosition, inDistance)].lightCount) / float(LIGHT_COUNT);
            vec3 lightingColor = getLightingColor(inPosition, normalize(inNormal), getCascadeIndex(inDistance));
            outColor.rgb += vec3((lightingColor.x + lightingColor.y + lightingColor.z) / 12);
            return true;
        }
        case DEBUG_RENDERING_DEPTH_ONLY:
			outColor.rgb = vec3(inDistance / ((camera.farPlane - 500) - camera.nearPlane));
            return true;
        case DEBUG_RENDERING_PRIMITIVES:
        {
            uint hash = gl_PrimitiveID * 747796405u + 2891336453u;
            hash = ((hash >> ((hash >> 28u) + 4u)) ^ hash) * 277803737u;
            hash = (hash >> 22u) ^ hash;
            outColor.rgb = vec3(float(hash & 0xFFu),float((hash >> 8) & 0xFFu),float((hash >> 16) & 0xFFu)) / 255.0;
            return true;
        }
    }
}
