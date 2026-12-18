// AI-created

#include "VALandscapeSettingsComponent.h"
#include "VAWorld.h"
#include "VAEngineCompat.h"
#include "VALog.h"
#include "LandscapeProxy.h"

void UVALandscapeSettingsComponent::SetLandscapeLOD(int32 lod)
{
	LandscapeLOD = FMath::Clamp(lod, 0, 7);
	RefreshLandscape();
}

void UVALandscapeSettingsComponent::SetOverrideLandscapeLOD(bool bOverride)
{
	bOverrideLandscapeLOD = bOverride;
	RefreshLandscape();
}

// Editing a property in the Details panel also unregisters and registers the component, so there's no PostEditChangeProperty
void UVALandscapeSettingsComponent::OnRegister()
{
	Super::OnRegister();

	if (GetOwner() && !GetOwner()->IsA<ALandscapeProxy>())
		VA_WARN_NAMED(TEXT("Has no effect on '%s', as it isn't a landscape. Add it to a Landscape actor instead."), *VAActorName(GetOwner()));

	RefreshLandscape();
}

void UVALandscapeSettingsComponent::OnUnregister()
{
	Super::OnUnregister();
	RefreshLandscape();
}

void UVALandscapeSettingsComponent::RefreshLandscape() const
{
	ALandscapeProxy* landscape = Cast<ALandscapeProxy>(GetOwner());

	// Before the landscape begins play the VAWorld hasn't added it yet, and after it ends play (e.g. streamed out) it's already removed
	if (!landscape || !landscape->HasActorBegunPlay())
		return;

	if (AVAWorld* world = AVAWorld::Find(landscape))
		world->RefreshLandscape(landscape);
}
