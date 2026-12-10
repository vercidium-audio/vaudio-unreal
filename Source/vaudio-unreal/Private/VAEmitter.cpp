// AI-created

#include "VAEmitter.h"
#include "VAEngineCompat.h"
#include "VAWorld.h"
#include "VAWorldSubsystem.h"
#include "VAListener.h"
#include "VAVisualisation.h"
#include "Engine/World.h"

extern "C" {
#include "vaudio.h"
}

#include "VAConstants.h"
#include "VAEmitterHandle.h"
#include "VAEditorSprite.h"
#include "VALog.h"

AVAEmitter::AVAEmitter()
{
	PrimaryActorTick.bCanEverTick = true;

	UBillboardComponent* Root = CreateDefaultSubobject<UBillboardComponent>(TEXT("Root"));
	SetRootComponent(Root);

#if WITH_EDITORONLY_DATA
	VASetEditorSprite(Root, GetClass());
#endif

	ScatteringSeed = VARandomScatteringSeed();
}

void AVAEmitter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// Actors created from a Blueprint or a duplicated template copy its seed, so give them their own. A seed the user changed no longer matches the template, so it's kept
	if (const AVAEmitter* archetype = Cast<AVAEmitter>(GetArchetype()))
	{
		if (ScatteringSeed == archetype->ScatteringSeed)
			ScatteringSeed = VARandomScatteringSeed();
	}
}

void AVAEmitter::BeginPlay()
{
	Super::BeginPlay();

	BindWorld();

	// A UVAVisualisation on this actor may have initialised it already, during Super::BeginPlay
	if (TryInitializeEmitter() || AudioWorld)
		return;

	// The VAWorld begins play after this actor, as actor BeginPlay order isn't guaranteed. Tick returns early until then
	WaitForWorld();
}

void AVAEmitter::BindWorld()
{
	UWorld* world = GetWorld();
	BoundSubsystem = world ? world->GetSubsystem<UVAWorldSubsystem>() : nullptr;

	if (UVAWorldSubsystem* subsystem = BoundSubsystem.Get())
		WorldUnregisteredHandle = subsystem->OnWorldUnregistered.AddUObject(this, &AVAEmitter::OnWorldUnregistered);
}

void AVAEmitter::UnbindWorld()
{
	StopWaitingForWorld();

	// The subsystem is already gone if its map was
	if (UVAWorldSubsystem* subsystem = BoundSubsystem.Get())
		subsystem->OnWorldUnregistered.Remove(WorldUnregisteredHandle);

	WorldUnregisteredHandle.Reset();
	BoundSubsystem.Reset();
}

void AVAEmitter::PostRename(UObject* OldOuter, const FName OldName)
{
	Super::PostRename(OldOuter, OldName);

	UWorld* world = GetWorld();
	UVAWorldSubsystem* subsystem = world ? world->GetSubsystem<UVAWorldSubsystem>() : nullptr;

	// Seamless travel renames a kept actor into the new map's level
	if (HasActorBegunPlay() && subsystem != BoundSubsystem.Get())
		OnWorldChanged();
}

void AVAEmitter::OnWorldChanged()
{
	// The old map's VAWorld normally ends play before kept actors are moved, so this emitter has left it already
	if (AudioWorld)
		OnWorldUnregistered();

	// An emitter that failed validation, or one in its final removal, isn't waiting and doesn't join the new map's VAWorld either
	const bool waiting = WorldRegisteredHandle.IsValid();

	UnbindWorld();
	BindWorld();

	if (!waiting)
		return;

	if (AVAWorld::Find(this))
		OnWorldRegistered();
	else
		WaitForWorld();
}

void AVAEmitter::WaitForWorld()
{
	if (WorldRegisteredHandle.IsValid())
		return;

	if (UVAWorldSubsystem* subsystem = BoundSubsystem.Get())
		WorldRegisteredHandle = subsystem->OnWorldRegistered.AddUObject(this, &AVAEmitter::OnWorldRegistered);
}

void AVAEmitter::OnWorldUnregistered()
{
	// Still waiting for a VAWorld
	if (!AudioWorld)
		return;

	// Misconfigured, or in its final removal. Neither joins the next VAWorld
	if (!registered)
	{
		ReleaseEmitter();
		AudioWorld = nullptr;
		return;
	}

	// The handle is about to be destroyed
	TeardownVisualisations();

	LeaveWorld();

	AudioWorld = nullptr;
	pendingRaytracingComplete = false;
	pendingRaytracedByListener = false;
	pendingTargetRaytraced.Reset();

	WaitForWorld();
}

void AVAEmitter::OnWorldRegistered()
{
	StopWaitingForWorld();

	if (!TryInitializeEmitter())
		return;

	// A visualisation that began play while this emitter was waiting
	InitializeVisualisations();
}

void AVAEmitter::InitializeVisualisations()
{
	TArray<UVAVisualisation*> visualisations;
	GetComponents(visualisations);

	for (UVAVisualisation* visualisation : visualisations)
		if (visualisation->HasBegunPlay())
			visualisation->InitializeVisualisation();
}

void AVAEmitter::TeardownVisualisations()
{
	TArray<UVAVisualisation*> visualisations;
	GetComponents(visualisations);

	for (UVAVisualisation* visualisation : visualisations)
		visualisation->TeardownVisualisation();
}

void AVAEmitter::StopWaitingForWorld()
{
	if (!WorldRegisteredHandle.IsValid())
		return;

	if (UVAWorldSubsystem* subsystem = BoundSubsystem.Get())
		subsystem->OnWorldRegistered.Remove(WorldRegisteredHandle);

	WorldRegisteredHandle.Reset();
}

bool AVAEmitter::TryInitializeEmitter()
{
	// Already failed once before, don't try again
	if (failedInitialisation)
		return false;

	// Already initialised, all is good
	if (registered)
		return true;

	if (!AudioWorld)
		AudioWorld = AVAWorld::Find(this);

	// The level's VAWorld hasn't begun play yet
	if (!AudioWorld)
		return false;

	foundWorld = true;

	if (!ValidateConfig() || !AttachToWorld())
	{
		// Failed validation or the SDK rejected it, so disable this actor
		SetActorTickEnabled(false);
		failedInitialisation = true;
		return false;
	}

	registered = true;
	WireTargets();
	return true;
}

bool AVAEmitter::AttachToWorld()
{
	CreateEmitter();

	// Properties are pushed before the emitter joins the world
	InitializeTypeSpecific();

	if (AudioWorld->RegisterEmitter(this))
		return true;

	DestroyUnaddedEmitter();
	return false;
}

void AVAEmitter::DetachFromWorld()
{
	AudioWorld->UnregisterEmitter(this);
}

void AVAEmitter::InitializeTypeSpecific()
{
	if (bAffectsGroupedReverb && (ReverbRayCount == 0 || ReverbBounceCount == 0))
	{
		VA_WARN_NAMED(TEXT("Has affectsGroupedReverb=true, but does not cast reverb rays"));
	}

	UpdateVAEmitter();
}

void AVAEmitter::DeinitializeTypeSpecific()
{
	CurrentGroupedReverbIndex = -1;
}

void AVAEmitter::CreateEmitter()
{
	AdoptEmitter(VACreateEmitterHandle());
}

void AVAEmitter::AdoptEmitter(VAEmitter* handle)
{
	Emitter = handle;

	// Lets the callback trampolines resolve this actor from the VAEmitter* alone
	vaEmitterSetUserData(Emitter, this);
	vaEmitterSetName(Emitter, TCHAR_TO_UTF8(*VAActorName(this)));
	vaEmitterSetPositionUnreal(Emitter, GetActorLocation());
}

void AVAEmitter::DestroyUnaddedEmitter()
{
	VADestroyEmitterHandle(Emitter);
	Emitter = nullptr;
}

void AVAEmitter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	const bool waiting = WorldRegisteredHandle.IsValid();

	UnbindWorld();

	// Not when its VAWorld ended play first, e.g. as the level unloads
	if (waiting && !foundWorld)
		VA_WARN_NAMED(TEXT("Ended play without finding a VAWorld, so it never cast rays or played sound. Place a VAWorld in the level."));

	LeaveWorld();
}

void AVAEmitter::LeaveWorld()
{
	DeinitializeTypeSpecific();

	if (registered)
	{
		DetachFromWorld();
		registered = false;
	}

	ReleaseEmitter();
}

void AVAEmitter::ReleaseEmitter()
{
	if (!Emitter)
		return;

	// Cleared first, as this actor may be gone by the time OnRemoved fires, so the world takes over the handle
	VAEmitter* handle = Emitter;
	Emitter = nullptr;
	HeldMuffling.Reset();

	// BeginFinalRemoval already removed it
	if (AudioWorld)
		AudioWorld->ReleaseEmitterHandle(handle, VAActorName(this), finalRemoval);
	else
		VADestroyEmitterHandle(handle);
}

void AVAEmitter::BeginFinalRemoval()
{
	finalRemoval = true;

	// The SDK refuses changes to the handle from here on
	TeardownVisualisations();

	if (registered)
	{
		DetachFromWorld();
		registered = false;
	}

	VAWorld* vaWorld = AudioWorld ? AudioWorld->GetVAWorld() : nullptr;

	if (!Emitter || !vaWorld)
	{
		ReleaseEmitter();
		return;
	}

	// The user data stays set, so OnRemoved clears Emitter. It has already run if no raytracing results were pending
	VAResult result = vaWorldRemoveEmitter(vaWorld, Emitter);

	if (result != VA_SUCCESS && result != VA_PENDING_REMOVAL)
	{
		VA_ERROR_NAMED_RESULT(result, TEXT("Failed to remove the emitter from its world."));
		ReleaseEmitter();
	}
}

void AVAEmitter::OnEmitterRemoved(VAEmitter* handle)
{
	AudioWorld->DeferEmitterDestroy(handle);

	if (Emitter == handle)
	{
		Emitter = nullptr;
		HeldMuffling.Reset();
	}
}

void AVAEmitter::QueueRaytracingComplete()
{
	pendingRaytracingComplete = true;
	AudioWorld->QueueEmitterEvents(this);
}

void AVAEmitter::QueueRaytracedByListener(float gainLF, float gainHF)
{
	pendingRaytracedByListener = true;
	pendingGainLF = gainLF;
	pendingGainHF = gainHF;
	AudioWorld->QueueEmitterEvents(this);
}

void AVAEmitter::QueueTargetRaytraced(AVAEmitter* target, float gainLF, float gainHF)
{
	FVAPendingTargetRaytraced& pending = pendingTargetRaytraced.AddDefaulted_GetRef();
	pending.Target = target;
	pending.GainLF = gainLF;
	pending.GainHF = gainHF;
	AudioWorld->QueueEmitterEvents(this);
}

void AVAEmitter::FlushPendingEvents()
{
	if (pendingRaytracingComplete)
	{
		pendingRaytracingComplete = false;
		OnRaytracingComplete.Broadcast();
	}

	// A handler above may have destroyed this actor
	if (pendingRaytracedByListener && IsValid(this))
	{
		pendingRaytracedByListener = false;
		OnRaytracedByListener.Broadcast(pendingGainLF, pendingGainHF);
	}

	// Moved out first, since a handler can queue more or end this emitter's world
	TArray<FVAPendingTargetRaytraced> targetEvents = MoveTemp(pendingTargetRaytraced);
	pendingTargetRaytraced.Reset();

	for (const FVAPendingTargetRaytraced& pending : targetEvents)
	{
		if (!IsValid(this))
			return;

		if (AVAEmitter* target = pending.Target.Get())
			if (IsValid(target))
				OnTargetRaytraced.Broadcast(target, pending.GainLF, pending.GainHF);
	}
}

void AVAEmitter::Tick(float DeltaTime)
{
	// Initialisation failed after the tick function was registered, or the SDK refuses changes as this emitter is leaving
	if (!Emitter || finalRemoval)
		return;

	Super::Tick(DeltaTime);

	vaEmitterSetPositionUnreal(Emitter, GetActorLocation());

	TickTypeSpecific(DeltaTime);

	VAUpdateHeldMuffling(Emitter, AudioWorld, HeldMuffling);

	// Waits for its results, as an emitter suspended before them has no reverb or muffling to keep. Unlike IsReadyToPlay, that includes its own reverb outside the bounds
	if ((bRaytraceOnce || suspendRequested) && !vaEmitterGetSuspended(Emitter) && VAHasHandleResults(Emitter, AudioWorld, HeldMuffling))
		VASuspendHandle(Emitter, AudioWorld, HeldMuffling);
}

void AVAEmitter::SetSuspended(bool bSuspended)
{
	// The SDK refuses changes to the handle once it's being removed
	if (finalRemoval)
		return;

	if (IsA<AVAListener>())
	{
		VA_WARN_NAMED(TEXT("SetSuspended has no effect on a listener, as its rays produce the muffling of every other emitter"));
		return;
	}

	suspendRequested = bSuspended;

	if (bSuspended)
		return;

	// Otherwise the next Tick would suspend it again
	bRaytraceOnce = false;

	if (Emitter)
		VAResumeHandle(Emitter, AudioWorld, HeldMuffling, VAActorName(this));
}

bool AVAEmitter::IsSuspended() const
{
	return Emitter && vaEmitterGetSuspended(Emitter);
}

void AVAEmitter::TickTypeSpecific(float DeltaTime)
{
	if (bAffectsGroupedReverb)
		CurrentGroupedReverbIndex = vaEmitterGetGroupedReverbIndex(Emitter);
}

void AVAEmitter::UpdateVAEmitter()
{
	VAPushEmitterProperties(Emitter, *this);
}

bool AVAEmitter::IsRaytraced() const
{
	return Emitter && !vaEmitterGetInitialising(Emitter);
}

bool AVAEmitter::IsReadyToPlay() const
{
	return !finalRemoval && VAIsHandleReadyToPlay(Emitter, AudioWorld, HeldMuffling, GetReverbSendGroupedReverbIndex(), bUseListenerReverb);
}

int32 AVAEmitter::GetGroupedReverbIndex() const
{
	return CurrentGroupedReverbIndex;
}

bool AVAEmitter::GetWithinWorldBounds() const
{
	return Emitter && vaEmitterGetWithinWorldBounds(Emitter);
}

bool AVAEmitter::IsSilencedByBounds() const
{
	// It may not have joined its VAWorld yet
	const AVAWorld* audioWorld = AudioWorld ? AudioWorld : AVAWorld::Find(this);
	return audioWorld && audioWorld->IsSilencedByBounds(GetActorLocation(), bClampPosition);
}

FVector AVAEmitter::GetVAPosition() const
{
	return Emitter ? VAVectorToFVector(vaEmitterGetPosition(Emitter)) : GetActorLocation();
}

void AVAEmitter::GetReverbResult(bool& bSuccess, FVAReverbResult& Result) const
{
	VAReverb* reverb = Emitter ? vaEmitterGetReverb(Emitter) : nullptr;

	// Raytracing has not completed at least once yet
	if (!reverb)
	{
		bSuccess = false;
		Result = FVAReverbResult();
		return;
	}

	bSuccess = true;
	Result.OutsidePercent = reverb->outsidePercent;
	Result.ReturnedPercent = reverb->returnedPercent;
	Result.DecayTimeLF = reverb->decayTimeLF;
	Result.DecayTimeHF = reverb->decayTimeHF;
	Result.MaterialAbsorptionLF = reverb->materialAbsorptionLF;
	Result.MaterialAbsorptionHF = reverb->materialAbsorptionHF;
	Result.MaterialAbsorption = reverb->materialAbsorption;
	Result.MaterialRoughness = reverb->materialRoughness;
	Result.ReflectionsDelay = reverb->reflectionsDelay;
	Result.Density = reverb->density;
	Result.Diffusion = reverb->diffusion;
	Result.GainLF = reverb->gainLF;
	Result.GainHF = reverb->gainHF;
	Result.Gain = reverb->gain;
	Result.DecayTime = reverb->decayTime;
	Result.DecayLFRatio = reverb->decayLFRatio;
	Result.DecayHFRatio = reverb->decayHFRatio;
	Result.ReflectionsGain = reverb->reflectionsGain;
	Result.LateReverbGain = reverb->lateReverbGain;
	Result.LateReverbDelay = reverb->lateReverbDelay;
	Result.EchoTime = reverb->echoTime;
	Result.EchoDepth = reverb->echoDepth;
	Result.ModulationTime = reverb->modulationTime;
	Result.ModulationDepth = reverb->modulationDepth;
	Result.AirAbsorptionGainHF = reverb->airAbsorptionGainHF;
	Result.HFReference = reverb->hfReference;
	Result.LFReference = reverb->lfReference;
	Result.RoomRolloffFactor = reverb->roomRolloffFactor;
	Result.bDecayHFLimit = reverb->decayHFLimit != 0;

	Result.HighCut = reverb->highCut;
	Result.LowShelfGain = reverb->lowShelfGain;
	Result.WetLevel = reverb->wetLevel;
	Result.EarlyLateMix = reverb->earlyLateMix;
}

void AVAEmitter::GetAmbientFilterResult(bool& bSuccess, float& GainLF, float& GainHF) const
{
	VALowPassFilter* AmbientFilter = Emitter ? vaEmitterGetAmbientFilter(Emitter) : nullptr;

	// Raytracing has not completed at least once yet
	if (!AmbientFilter)
	{
		bSuccess = false;
		GainLF = 0.0f;
		GainHF = 0.0f;
		return;
	}

	bSuccess = true;
	GainLF = AmbientFilter->gainLF;
	GainHF = AmbientFilter->gainHF;
}

const VALowPassFilter* AVAEmitter::GetMufflingResult() const
{
	return VAGetMufflingResult(Emitter, AudioWorld, HeldMuffling);
}

void AVAEmitter::GetMufflingFilterResult(bool& bSuccess, float& GainLF, float& GainHF) const
{
	const VALowPassFilter* MufflingFilter = GetMufflingResult();

	// Raytracing has not completed at least once yet
	if (!MufflingFilter)
	{
		bSuccess = false;
		GainLF = 0.0f;
		GainHF = 0.0f;
		return;
	}

	bSuccess = true;
	GainLF = MufflingFilter->gainLF;
	GainHF = MufflingFilter->gainHF;
}

void AVAEmitter::AddTarget(AVAEmitter* Target)
{
	// The shared listener handle moves between listener actors, and already targets every emitter
	if (IsA<AVAListener>())
	{
		VA_WARN_NAMED(TEXT("AddTarget has no effect on a listener, as it already raytraces every emitter. Use an emitter attached to the listener instead"));
		return;
	}

	if (!Target)
	{
		VA_ERROR_NAMED(TEXT("Failed to add a null target."));
		return;
	}

	if (Target == this)
	{
		VA_ERROR_NAMED(TEXT("Failed to add itself as a target, as an emitter cannot target itself."));
		return;
	}

	if (Target->IsA<AVAListener>())
	{
		VA_ERROR_NAMED(TEXT("Failed to add target '%s' as a listener cannot be a target. Target an emitter attached to the player instead."), *VAActorName(Target));
		return;
	}

	if (HasTarget(Target))
		return;

	// Kept even without rays, so it's raytraced if the counts are pushed later in the editor
	DesiredTargets.Add(Target);

	if (CheckTargetRays())
		WireTarget(Target);
}

bool AVAEmitter::CheckTargetRays()
{
	const bool castsRays = registered && Emitter
		? vaEmitterGetOcclusionEnabled(Emitter) || vaEmitterGetPermeationEnabled(Emitter)
		: (OcclusionRayCount > 0 && OcclusionBounceCount > 0) || (PermeationRayCount > 0 && PermeationBounceCount > 0);

	if (!castsRays && !warnedNoTargetRays)
	{
		VA_ERROR_NAMED(TEXT("Cannot raytrace targets as this emitter does not cast occlusion or permeation rays. Set its occlusion or permeation ray and bounce counts before it begins play."));
		warnedNoTargetRays = true;
	}

	return castsRays;
}

void AVAEmitter::WireTarget(AVAEmitter* Target)
{
	// The SDK refuses changes to a handle that's being removed
	if (!registered || !Emitter || finalRemoval || !Target->registered || !Target->Emitter || Target->finalRemoval)
		return;

	if (AudioWorld != Target->AudioWorld)
	{
		VA_ERROR_NAMED(TEXT("Failed to add target '%s' as it's in a different VAWorld. It's added once both emitters are in the same VAWorld."), *VAActorName(Target));
		return;
	}

	VAAddEmitterTarget(Emitter, Target->Emitter, this, VAActorName(Target), TEXT("emitter"));
}

void AVAEmitter::WireTargets()
{
	DesiredTargets.RemoveAll([](const TWeakObjectPtr<AVAEmitter>& target) { return !target.IsValid(); });

	if (DesiredTargets.Num() > 0 && CheckTargetRays())
	{
		for (const TWeakObjectPtr<AVAEmitter>& target : DesiredTargets)
			WireTarget(target.Get());
	}

	// Sources that added this emitter before it joined the VAWorld
	for (AVAEmitter* other : AudioWorld->GetRegisteredEmitters())
	{
		if (other != this)
			other->WireTargetIfWanted(this);
	}
}

void AVAEmitter::WireTargetIfWanted(AVAEmitter* Target)
{
	if (DesiredTargets.Contains(Target) && CheckTargetRays())
		WireTarget(Target);
}

void AVAEmitter::RemoveTarget(AVAEmitter* Target)
{
	if (IsA<AVAListener>())
	{
		VA_WARN_NAMED(TEXT("RemoveTarget has no effect on a listener, as it must raytrace every emitter to muffle it"));
		return;
	}

	if (!Target || DesiredTargets.Remove(Target) == 0)
		return;

	if (!Emitter || finalRemoval || !Target->Emitter)
		return;

	VAResult result = vaEmitterRemoveTarget(Emitter, Target->Emitter);

	if (result != VA_SUCCESS && result != VA_NOT_FOUND)
		VA_ERROR_NAMED_RESULT(result, TEXT("Failed to remove target '%s'."), *VAActorName(Target));
}

bool AVAEmitter::HasTarget(AVAEmitter* Target) const
{
	if (!IsValid(Target))
		return false;

	// The shared handle targets every registered emitter
	if (IsA<AVAListener>())
		return Emitter && Target->Emitter && vaEmitterHasTarget(Emitter, Target->Emitter) == VA_TRUE;

	return DesiredTargets.Contains(Target);
}

void AVAEmitter::GetTargetMuffling(AVAEmitter* Target, bool& bSuccess, float& GainLF, float& GainHF) const
{
	VALowPassFilter* filter = nullptr;

	// Not raytraced yet, or either emitter isn't in a VAWorld
	if (!IsValid(Target) || !Emitter || !Target->Emitter || vaEmitterGetTargetFilter(Emitter, Target->Emitter, &filter) != VA_SUCCESS || !filter)
	{
		bSuccess = false;
		GainLF = 0.0f;
		GainHF = 0.0f;
		return;
	}

	bSuccess = true;
	GainLF = filter->gainLF;
	GainHF = filter->gainHF;
}

int32 AVAEmitter::GetReverbSendGroupedReverbIndex() const
{
	return bAffectsGroupedReverb ? GetGroupedReverbIndex() : -1;
}

bool AVAEmitter::ResolveReverbSend(USoundSubmix*& OutSubmix, float& OutSendLevel) const
{
	return VAResolveReverbSend(Emitter, AudioWorld, GetReverbSendGroupedReverbIndex(), bUseListenerReverb, this, OutSubmix, OutSendLevel);
}

void AVAEmitter::ApplyResultsToPlayback(FVASourcePlayback& playback) const
{
	VAApplyHandleResults(playback, Emitter, AudioWorld, HeldMuffling, GetReverbSendGroupedReverbIndex(), bUseListenerReverb, this);
}

#if WITH_EDITOR
void AVAEmitter::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Emitter only exists while PIE/game is running and TryInitializeEmitter() has completed - editing properties on a placed actor in the editor (not PIE) hits this every time
	if (!Emitter || finalRemoval)
		return;

	UpdateVAEmitter();
}
#endif
