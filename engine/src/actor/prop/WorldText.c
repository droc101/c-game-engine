//
// Created by droc101 on 7/27/26.
//

#include <engine/actor/prop/WorldText.h>
#include <engine/assets/AssetReader.h>
#include <engine/graphics/Drawing.h>
#include <engine/graphics/Font.h>
#include <engine/graphics/RenderingHelpers.h>
#include <engine/physics/Physics.h>
#include <engine/structs/Actor.h>
#include <engine/structs/ActorDefinition.h>
#include <engine/structs/Camera.h>
#include <engine/structs/Color.h>
#include <engine/structs/GlobalState.h>
#include <engine/structs/KVList.h>
#include <engine/structs/Vector2.h>
#include <engine/subsystem/Error.h>
#include <joltc/Math/RVec3.h>
#include <joltc/Math/Transform.h>
#include <joltc/Physics/Body/BodyInterface.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct WorldTextData
{
	Color backgroundColor;
	Color textColor;
	uint32_t size;
	char *text;
	float visibleDistance;
} WorldTextData;

static void WorldTextInit(Actor *this, const KvList params, const Transform *transform)
{
	this->hasModel = false;
	this->wall = NULL;
	ActorCreateEmptyBody(this, transform);

	WorldTextData *data = malloc(sizeof(WorldTextData));
	CheckAlloc(data);
	data->backgroundColor = KvGetColor(params, "background_color", COLOR(0x80000000));
	data->textColor = KvGetColor(params, "text_color", COLOR_WHITE);
	data->size = KvGetInt(params, "font_size", 16);
	data->text = strdup(KvGetString(params, "text", "Hello, World!"));
	data->visibleDistance = KvGetFloat(params, "visible_distance", 80);

	this->extraData = data;
}

static void WorldTextRenderUi(Actor *this)
{
	Camera *cam = GetState()->camera;
	if (cam)
	{
		const WorldTextData *data = this->extraData;
		const float dst = glm_vec3_distance(VECTOR3_TO_VEC3(this->previousTickEndTransform.position),
											VECTOR3_TO_VEC3(cam->transform.position));
		if (dst > data->visibleDistance)
		{
			return;
		}

		const Vector2 screenPosition = ProjectPosition(VECTOR3_TO_VEC3(this->previousTickEndTransform.position), cam);
		if (screenPosition.x > (1 << 24) || screenPosition.y > (1 << 24))
		{
			return;
		}
		const Vector2 textSize = MeasureText(data->text, data->size, FONT("small_font"));
		const Vector2 textPosition = v2(screenPosition.x - textSize.x / 2, screenPosition.y - textSize.y / 2);
		DrawRect(textPosition.x - 4, textPosition.y - 4, textSize.x + 8, textSize.y + 8, data->backgroundColor);
		FontDrawString(textPosition, data->text, data->size, data->textColor, FONT("small_font"));
	}
}

static void WorldTextDestroy(Actor *this)
{
	const WorldTextData *data = this->extraData;
	free(data->text);
}

ActorDefinition worldTextActorDefinition = {
	.RenderUi = WorldTextRenderUi,
	.Destroy = WorldTextDestroy,
	.Init = WorldTextInit,
};

void RegisterWorldText()
{
	RegisterDefaultActorInputs(&worldTextActorDefinition);
	RegisterWorldActorInputs(&worldTextActorDefinition);
	RegisterActor(WORLD_TEXT_ACTOR_NAME, &worldTextActorDefinition);
}
