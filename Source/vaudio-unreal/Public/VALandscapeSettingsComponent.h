// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "VALandscapeSettingsComponent.generated.h"

// Add to a Landscape actor to raytrace it with different settings to the VAWorld's. In World Partition levels, add it to the Landscape itself and its streaming proxies use it too
UCLASS(ClassGroup = ("Vercidium Audio"), meta = (BlueprintSpawnableComponent), DisplayName = "VALandscapeSettings")
class VAUDIOUNREAL_API UVALandscapeSettingsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	// Use this component's LandscapeLOD for this landscape, rather than the VAWorld's
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Geometry", meta = (InlineEditConditionToggle))
	bool bOverrideLandscapeLOD = true;

	// How much this landscape's collision is simplified before it's raytraced, instead of the VAWorld's LandscapeLOD. 0 is full resolution, 1 halves it and 2 quarters it. Higher LODs use less memory
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Geometry", meta = (EditCondition = "bOverrideLandscapeLOD", ClampMin = "0", ClampMax = "7"))
	int32 LandscapeLOD = 3;

	// Set which LOD to use for this landscape. Only has an effect while bOverrideLandscapeLOD is true
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetLandscapeLOD(int32 lod);

	// Set whether this landscape uses this component's LandscapeLOD, rather than the VAWorld's
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetOverrideLandscapeLOD(bool bOverride);

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;

private:
	// Re-adds the landscape to the raytracing simulation with the current settings
	void RefreshLandscape() const;
};
