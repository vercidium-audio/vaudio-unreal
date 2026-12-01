// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class AActor;
class AVAWorld;

class FVaudioUnrealEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	// Fits a VAWorld added to an editor level to the level, if it isn't a drag preview and its bounds are still its class default, so pasted and duplicated worlds keep theirs
	static VAUDIOUNREALEDITOR_API bool FitAddedWorld(AActor* actor);

private:
	// GEngine and GUnrealEd don't exist yet when the module loads at engine startup
	void OnEngineReady();

	// Every way of placing an actor (dragging, the Place Actors panel, Quick Add, paste) spawns it, so this catches them all. The fit waits a tick, as placement, deferred spawns and paste set the actor's flags and properties after the spawn broadcast
	void OnLevelActorAdded(AActor* actor);
};
