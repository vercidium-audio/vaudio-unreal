// Human-reviewed

#include "VaudioUnrealEditorModule.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "TimerManager.h"
#include "Editor/UnrealEdEngine.h"
#include "PropertyEditorModule.h"
#include "UnrealEdGlobals.h"
#include "VAAmbientSoundConversion.h"
#include "VAEngineCompat.h"
#include "VAEditorStyle.h"
#include "VAListener.h"
#include "VAListenerDetails.h"
#include "VARaytracedSource.h"
#include "VARaytracedSourceDetails.h"
#include "VAWorld.h"
#include "VAWorldBoundsVisualizer.h"
#include "VAWorldDetails.h"

void FVaudioUnrealEditorModule::StartupModule()
{
	// Custom details panel for these actors
	FPropertyEditorModule& propertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	propertyEditor.RegisterCustomClassLayout(AVAListener::StaticClass()->GetFName(), FOnGetDetailCustomizationInstance::CreateStatic(&FVAListenerDetails::MakeInstance));
	propertyEditor.RegisterCustomClassLayout(AVARaytracedSource::StaticClass()->GetFName(), FOnGetDetailCustomizationInstance::CreateStatic(&FVARaytracedSourceDetails::MakeInstance));
	propertyEditor.RegisterCustomClassLayout(AVAWorld::StaticClass()->GetFName(), FOnGetDetailCustomizationInstance::CreateStatic(&FVAWorldDetails::MakeInstance));

	VAEditorStyle::Register();
	VAAmbientSoundConversion::RegisterMenus();

	if (GUnrealEd)
		OnEngineReady();
	else
		VAOnPostEngineInit().AddRaw(this, &FVaudioUnrealEditorModule::OnEngineReady);
}

void FVaudioUnrealEditorModule::OnEngineReady()
{
	// World bounds component in the editor
	if (GUnrealEd)
		GUnrealEd->RegisterComponentVisualizer(UVAWorldBoundsComponent::StaticClass()->GetFName(), MakeShareable(new FVAWorldBoundsVisualizer));

	if (GEngine)
		GEngine->OnLevelActorAdded().AddRaw(this, &FVaudioUnrealEditorModule::OnLevelActorAdded);
}

void FVaudioUnrealEditorModule::OnLevelActorAdded(AActor* actor)
{
	// PIE and test worlds spawn VAWorlds too
	UWorld* world = actor ? actor->GetWorld() : nullptr;

	if (!GEditor || !Cast<AVAWorld>(actor) || !world || world->WorldType != EWorldType::Editor)
		return;

	TWeakObjectPtr<AActor> added(actor);
	GEditor->GetTimerManager()->SetTimerForNextTick([added]() { FitAddedWorld(added.Get()); });
}

bool FVaudioUnrealEditorModule::FitAddedWorld(AActor* actor)
{
	AVAWorld* world = Cast<AVAWorld>(actor);

	if (!IsValid(world) || world->bIsEditorPreviewActor || world->HasAnyFlags(RF_Transient))
		return false;

	if (!world->BoundsSize.Equals(GetDefault<AVAWorld>(world->GetClass())->BoundsSize))
		return false;

	world->FitBoundsToLevel();
	return true;
}

void FVaudioUnrealEditorModule::ShutdownModule()
{
	VAOnPostEngineInit().RemoveAll(this);

	if (GEngine)
		GEngine->OnLevelActorAdded().RemoveAll(this);

	if (GUnrealEd)
		GUnrealEd->UnregisterComponentVisualizer(UVAWorldBoundsComponent::StaticClass()->GetFName());

	VAAmbientSoundConversion::UnregisterMenus();
	VAEditorStyle::Unregister();

	if (FPropertyEditorModule* propertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
	{
		propertyEditor->UnregisterCustomClassLayout(AVAListener::StaticClass()->GetFName());
		propertyEditor->UnregisterCustomClassLayout(AVARaytracedSource::StaticClass()->GetFName());
		propertyEditor->UnregisterCustomClassLayout(AVAWorld::StaticClass()->GetFName());
	}
}

IMPLEMENT_MODULE(FVaudioUnrealEditorModule, VaudioUnrealEditor)
