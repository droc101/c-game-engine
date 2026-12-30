#pragma nvim_glsl INCLUDE_ONLY_HEADER

#pragma nvim_glsl source_types(frag,vert,comp)
#pragma nvim_glsl source_files(include/shared.inc.glsl, clear_culling_data.comp)

#extension GL_EXT_debug_printf : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_buffer_reference_uvec2 : require

const uint MAX_LIGHT_COUNT = 128;
const float EPSILON = 1e-6;

struct FrustumShadowMap {
	uint resolution;
	uvec2 offset;
};

layout(scalar, buffer_reference, buffer_reference_align = 4) readonly buffer FrustumShadowMapBuffer {
    FrustumShadowMap shadowMaps[];
};

const uint LIGHT_TYPE_POINT = 0u;
const uint LIGHT_TYPE_SPOT = 1u;
const uint LIGHT_TYPE_DIRECTIONAL = 2u;

struct Light {
    uint type; // Maps to an enum in C
    vec3 position;
    vec3 negativeForwardDirection;
    vec3 color;
    float brightness;
    float constantAttenuation;
    float linearAttenuation;
    float quadraticAttenuation;
    float attenuationMultiplier;
    float brightSin;
    float fadingSin;
    float fadingCos;
    float maxDistance;
    uint shadowMapIndex;
    uint cookieTextureIndex;
    float _padding;
    FrustumShadowMapBuffer frustumShadowMaps;
    mat4 transformMatrix;
};

struct Frustum {
	mat4 viewMatrix;
    float nearPlane;
    float farPlane;
    float frustumPlanes[4];
    uint clusterCount;

    float _padding[5];
};

struct CullingInfo {
    vec3 position;
    float radius;
    uint castsShadows;
};

struct ActorModelCullingInfo {
    vec3 position;
    float radius;
    uint castsShadows;
    uint drawInfoIndex;
};

struct ModelInstanceData
{
	mat4 transformMatrix;
	vec4 materialColor;
	uint textureIndex;
};

struct ActorModelVertex {
    vec3 position;
	vec2 uv;
	vec4 color;
	vec3 normal;
	vec2 lightmapUv;
};

layout(scalar, buffer_reference, buffer_reference_align = 4) readonly buffer ActorModelVertexBuffer {
	ActorModelVertex vertices[];
};

layout(scalar, buffer_reference, buffer_reference_align = 4) readonly buffer ReadonlyIndexBuffer {
    uint indices[];
};

struct ActorModelInstanceData
{
	mat4 transformMatrix;
	vec4 modColor;
	vec4 materialColor;
	uint textureIndex;
    float _padding;
    ActorModelVertexBuffer vertexBuffer;
    ReadonlyIndexBuffer indexBuffer;
    float _padding2[2];
};

layout(scalar, buffer_reference, buffer_reference_align = 8) readonly buffer ActorModelInstanceDataBuffer {
	ActorModelInstanceData data[];
};

struct ActorWallInstanceData
{
	vec3 position;
	vec2 scale;
	vec2 axis;
	vec2 centerOffset;
	vec4 rotationQuat;
	uint textureIndex;
	vec2 uvScale;
	vec2 uvOffset;
	vec4 modColor;
};

layout(scalar, buffer_reference, buffer_reference_align = 8) readonly buffer ActorWallInstanceDataBuffer {
	ActorWallInstanceData data[];
};

struct MapVertex {
    vec3 position;
    vec2 uv;
    vec2 lightmapUv;
    vec3 normal;
};

layout(scalar, buffer_reference, buffer_reference_align = 8) readonly buffer MapVertexBuffer {
	MapVertex vertices[];
};

struct MapInstanceData
{
	uint textureIndex;
    float _padding;
    MapVertexBuffer vertexBuffer;
    ReadonlyIndexBuffer indexBuffer;
};

layout(scalar, buffer_reference, buffer_reference_align = 8) readonly buffer MapInstanceDataBuffer {
	MapInstanceData data[];
};

struct VkDrawIndexedIndirectCommand {
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
    uint firstInstance;
};


layout(scalar, buffer_reference, buffer_reference_align = 4) readonly buffer CullingInfoBuffer {
    uint count;
    CullingInfo cullingInfos[];
};

layout(scalar, buffer_reference, buffer_reference_align = 4) readonly buffer ActorModelCullingInfoBuffer {
    uint count;
    ActorModelCullingInfo cullingInfos[];
};

layout(scalar, buffer_reference, buffer_reference_align = 4) readonly buffer DrawIndexedIndirectBuffer {
    VkDrawIndexedIndirectCommand drawInfos[];
};

layout(scalar, buffer_reference, buffer_reference_align = 4) writeonly buffer OutputInstanceIndicesBuffer {
    uint indices[];
};

layout(scalar, buffer_reference, buffer_reference_align = 4) buffer DrawIndexedIndirectCountBuffer {
    uint count;
    VkDrawIndexedIndirectCommand drawInfos[];
};

layout(scalar, buffer_reference, buffer_reference_align = 4) buffer ActorWallsDrawInfoBuffer {
    uint vertexCount;
    uint instanceCount;
    uint firstVertex;
    uint firstInstance;
};

struct FrustumCullingData
{
    Frustum frustum;


    CullingInfoBuffer shadedOpaqueMapModelsCullingInfo;
    DrawIndexedIndirectBuffer shadedOpaqueMapModelsUnculledDrawInfo;
    DrawIndexedIndirectCountBuffer shadedOpaqueMapModelsOutputDrawInfo;

    CullingInfoBuffer unshadedOpaqueMapModelsCullingInfo;
    DrawIndexedIndirectBuffer unshadedOpaqueMapModelsUnculledDrawInfo;
    DrawIndexedIndirectCountBuffer unshadedOpaqueMapModelsOutputDrawInfo;

    CullingInfoBuffer shadedMapModelsCullingInfo;
    DrawIndexedIndirectBuffer shadedMapModelsUnculledDrawInfo;
    DrawIndexedIndirectCountBuffer shadedMapModelsOutputDrawInfo;

    CullingInfoBuffer unshadedMapModelsCullingInfo;
    DrawIndexedIndirectBuffer unshadedMapModelsUnculledDrawInfo;
    DrawIndexedIndirectCountBuffer unshadedMapModelsOutputDrawInfo;

    CullingInfoBuffer shadedActorWallsCullingInfo;
    OutputInstanceIndicesBuffer shadedActorWallsInstanceIndices;
    ActorWallsDrawInfoBuffer shadedActorWallsDrawInfo;

    CullingInfoBuffer unshadedActorWallsCullingInfo;
    OutputInstanceIndicesBuffer unshadedActorWallsInstanceIndices;
    ActorWallsDrawInfoBuffer unshadedActorWallsDrawInfo;

    ActorModelCullingInfoBuffer shadedActorModelsCullingInfo;
    ReadonlyIndexBuffer shadedActorModelsUnculledInstanceIndices;
    OutputInstanceIndicesBuffer shadedActorModelsInstanceIndices;
    DrawIndexedIndirectBuffer shadedActorModelsDrawInfo;

    ActorModelCullingInfoBuffer unshadedActorModelsCullingInfo;
    ReadonlyIndexBuffer unshadedActorModelsUnculledInstanceIndices;
    OutputInstanceIndicesBuffer unshadedActorModelsInstanceIndices;
    DrawIndexedIndirectBuffer unshadedActorModelsDrawInfo;
};

struct Cluster {
    uint lightCount;
    uint lightIndices[MAX_LIGHT_COUNT];
};

#pragma region enum DebugRendering
const uint DEBUG_RENDERING_DISABLED = 0;
const uint DEBUG_RENDERING_DISABLE_LIGHTING = 1;
const uint DEBUG_RENDERING_UNTEXTURED = 2;
const uint DEBUG_RENDERING_NORMALS = 3;
const uint DEBUG_RENDERING_UVS = 4;
const uint DEBUG_RENDERING_SHOW_CLUSTERS = 5;
const uint DEBUG_RENDERING_SHOW_CLUSTER_LIGHT_COUNTS = 6;
const uint DEBUG_RENDERING_ONLY_LIGHTING = 7;
const uint DEBUG_RENDERING_NO_LIGHT_FALLOFF = 8;
const uint DEBUG_RENDERING_DEPTH_ONLY = 9;
const uint DEBUG_RENDERING_PRIMITIVES = 10;
#pragma endregion
