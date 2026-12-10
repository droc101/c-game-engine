//
// Created by droc101 on 7/24/25.
//

/**
 * @file ShaderLoader.h
 * Shader asset loader
 */

#ifndef SHADERLOADER_H
#define SHADERLOADER_H

#include <stddef.h>
#include <stdint.h>

/// Shader asset version number
#define SHADER_ASSET_VERSION 3

typedef struct Shader Shader;

/// The pipeline phase a shader is intended for
typedef enum ShaderType
{
	/// Fragment shader
	SHADER_TYPE_FRAGMENT,
	/// Vertex shader
	SHADER_TYPE_VERTEX,
	/// Compute shader
	SHADER_TYPE_COMPUTE,
	/// A header file that cannot be compiled standalone but instead serves to act as a header file for other shaders
	SHADER_TYPE_INCLUDE_ONLY_HEADER,
} ShaderType;

/// A loaded shader asset
struct Shader
{
	/// The type of this shader
	ShaderType type;
	/// The GLSL code
	const char *code;
};

/**
 * Load a shader from a path
 * @param asset The path of the shader
 * @return The @c Shader, or @c NULL on error
 * @private
 */
Shader *LoadShader(const char *asset);

/**
 * Free a shader
 * @param shader The shader to free
 * @private
 */
void FreeShader(Shader *shader);

#endif //SHADERLOADER_H
