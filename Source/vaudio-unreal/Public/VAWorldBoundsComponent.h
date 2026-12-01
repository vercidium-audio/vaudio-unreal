// Human-created

#pragma once

#include "CoreMinimal.h"
#include "Components/BoxComponent.h"
#include "VAWorldBoundsComponent.generated.h"

UCLASS(NotBlueprintType, NotBlueprintable)
class VAUDIOUNREAL_API UVAWorldBoundsComponent : public UBoxComponent
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual bool CanEditChange(const FProperty* InProperty) const override;
#endif

	// UShapeComponent ignores editor focus, so pressing F would only frame the sprite at the min corner
#if 0 // VA_UE4
#if WITH_EDITOR
	virtual bool IgnoreBoundsForEditorFocus() const override { return false; }
#endif
#else // VA_UE4
	virtual bool GetIgnoreBoundsForEditorFocus() const override { return false; }
#endif // VA_UE4
};

UENUM(BlueprintType)
enum class EVABoundsFollow : uint8
{
	// The actor's location is the bounds' minimum corner
	None,

	// During play the VAWorld moves itself so the bounds are centred on the current listener
	Listener,
};
