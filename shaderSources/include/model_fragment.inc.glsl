#pragma nvim_glsl INCLUDE_ONLY_HEADER

#pragma nvim_glsl source_types(frag)
#pragma nvim_glsl source_files(include/lighting.inc.glsl,model/unshaded.frag)

#include "shared.inc.glsl"

layout(location = 10) in vec2 inUV;
layout(location = 11) flat in uint inTextureIndex;

layout(location = 0) out vec4 outColor;

void getTextureColor() {
#ifdef UNSHADED
    if (DEBUG_RENDERING != DEBUG_RENDERING_UNTEXTURED) {
#else
    if (DEBUG_RENDERING != DEBUG_RENDERING_UNTEXTURED && DEBUG_RENDERING != DEBUG_RENDERING_ONLY_LIGHTING && DEBUG_RENDERING != DEBUG_RENDERING_NO_LIGHT_FALLOFF) {
#endif
    	outColor = sampleTexture(inTextureIndex, inUV);
		outColor.a = 1.0;
	} else {
		outColor = vec4(1);
	}
}
