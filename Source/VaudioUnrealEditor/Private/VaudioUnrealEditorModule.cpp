// Human-created

#include "VaudioUnrealEditorModule.h"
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
		RegisterVisualizers();
	else
		VAOnPostEngineInit().AddRaw(this, &FVaudioUnrealEditorModule::RegisterVisualizers);
}

// World bounds component in the editor
void FVaudioUnrealEditorModule::RegisterVisualizers()
{
	if (GUnrealEd)
		GUnrealEd->RegisterComponentVisualizer(UVAWorldBoundsComponent::StaticClass()->GetFName(), MakeShareable(new FVAWorldBoundsVisualizer));
}

void FVaudioUnrealEditorModule::ShutdownModule()
{
	VAOnPostEngineInit().RemoveAll(this);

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
