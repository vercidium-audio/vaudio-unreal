// Human-created

#pragma once

#include "CoreMinimal.h"

class UBillboardComponent;

#if WITH_EDITORONLY_DATA
// Custom billboard image for VA* actors
void VASetEditorSprite(UBillboardComponent* billboard, const UClass* actorClass);
#endif
