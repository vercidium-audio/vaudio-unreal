// AI-created

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/BillboardComponent.h"
#include "VAReverbResult.h"
#include "VAHeldMuffling.h"
#include "VAEmitter.generated.h"

class AVAWorld;
class UVAVisualisation;
class UVAWorldSubsystem;
class USoundSubmix;
struct FVASourcePlayback;

// Broadcast after this emitter casts its rays for the first time (mirrors the SDK's vaEmitterSetOnRaytracingCompleteCallback)
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FVAOnRaytracingComplete);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FVAOnRaytracedByListener, float, GainLF, float, GainHF);

class AVAEmitter;

// Broadcast on the source emitter the first time it raytraces one of its targets, with the target's low-pass filter gains as heard from the source
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FVAOnTargetRaytraced, AVAEmitter*, Target, float, GainLF, float, GainHF);

// An OnTargetRaytraced broadcast queued during vaWorldUpdate
struct FVAPendingTargetRaytraced
{
	TWeakObjectPtr<AVAEmitter> Target;
	float GainLF = 0.0f;
	float GainHF = 0.0f;
};

UCLASS(DisplayName = "VAEmitter")
class VAUDIOUNREAL_API AVAEmitter : public AActor
{
	GENERATED_BODY()

public:
	AVAEmitter();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:
	virtual void Tick(float DeltaTime) override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostRename(UObject* OldOuter, const FName OldName) override;

	// --- Runtime access ---

	// The level's VAWorld, found automatically. Null until this emitter has joined it, and again after that VAWorld ends play
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	AVAWorld* GetAudioWorld() const { return AudioWorld; }

	VAEmitter* GetVAEmitter() const { return Emitter; }

	// Reads this emitter's raytraced reverb result. bSuccess is false (and Result is default-constructed) until raytracing has completed at least once
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Reverb")
	void GetReverbResult(bool& bSuccess, FVAReverbResult& Result) const;

	// Reads this emitter's raytraced ambient low-pass filter result. bSuccess is false (and GainLF/GainHF are zeroed) until raytracing has completed at least once
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Ambience")
	void GetAmbientFilterResult(bool& bSuccess, float& GainLF, float& GainHF) const;

	// Reads this emitter's raytraced muffling result. bSuccess is false (and GainLF/GainHF are zeroed) until the listener has raytraced this emitter at least once
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Muffling")
	void GetMufflingFilterResult(bool& bSuccess, float& GainLF, float& GainHF) const;

	const VALowPassFilter* GetMufflingResult() const;

	// True once this emitter has cast its reverb rays for the first time
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	bool IsRaytraced() const;

	// True once the listener has raytraced this emitter, and this emitter has cast its own reverb rays.
	// With bUseListenerReverb and no grouped reverb, it also waits for the listener's first reverb, so it never plays through the default reverb of the listener's ListenerReverbSubmix.
	// If this emitter is outside the world bounds, it does not cast reverb rays and this field does not wait for either.
	// Sources don't play until this field is true
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	bool IsReadyToPlay() const;

	// Stops all raytracing of this emitter, from the first tick where it has its results (as IsReadyToPlay, but outside the bounds it also waits for its own reverb). It stops casting its own rays and keeps the reverb and ambient results it has then, and the listener stops raytracing it and keeps its muffling at the last result, even as the listener moves. Passing false re-casts all of its rays, makes it a listener target again (keeping the last muffling until the listener has raytraced it) and clears bRaytraceOnce, so it keeps being raytraced. Does nothing on a listener, or once this emitter is being removed
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetSuspended(bool bSuspended);

	// True while this emitter isn't raytraced, because of SetSuspended or bRaytraceOnce
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	bool IsSuspended() const;

	// False while it's suspended, so a new listener handle doesn't raytrace it
	bool IsListenerTarget() const { return !HeldMuffling.bSuspended; }

	// The grouped reverb this emitter contributes to, or -1 if it has none
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Reverb")
	int32 GetGroupedReverbIndex() const;

	// False while this emitter is outside the world's bounds
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	bool GetWithinWorldBounds() const;

	// AVAWorld::IsSilencedByBounds at the actor's location: true while it's outside the bounds with bClampPosition off and the VAWorld's bEmittersOutsideTheWorldAreMuffled on. Unlike GetWithinWorldBounds, it's checked on the game thread, so it's correct before this emitter is raytraced
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	bool IsSilencedByBounds() const;

	// The position last given to the SDK, or the actor location before this emitter has joined a world. It is not clamped: bClampPosition only clamps the copy the SDK raytraces from, which it doesn't expose
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	FVector GetVAPosition() const;

	// Mirrors Godot's VAWorld::get_reverb_effect: the grouped reverb submix (at full level, or its relative gain on 4.27, see VA_REVERB_GAIN_ON_OUTPUT), else the listener's ListenerReverbSubmix (bUseListenerReverb), else null. Returns false to keep the current send, e.g. while the listener is switching
	bool ResolveReverbSend(USoundSubmix*& OutSubmix, float& OutSendLevel) const;

	// Pushes the muffling filter, then the reverb send, to playback. The last result is kept while either is unavailable
	void ApplyResultsToPlayback(FVASourcePlayback& playback) const;

	// Broadcast after this emitter casts its rays for the first time
	UPROPERTY(BlueprintAssignable, Category = "Vercidium Audio")
	FVAOnRaytracingComplete OnRaytracingComplete;

	// Broadcast when the listener raytraces this emitter for the first time, with this emitter's muffling low-pass filter gains as heard by the listener. Emitters targeting this one with AddTarget don't trigger it
	UPROPERTY(BlueprintAssignable, Category = "Vercidium Audio")
	FVAOnRaytracedByListener OnRaytracedByListener;

	// Broadcast the first time this emitter raytraces a target added with AddTarget
	UPROPERTY(BlueprintAssignable, Category = "Vercidium Audio")
	FVAOnTargetRaytraced OnTargetRaytraced;

	// Casts this emitter's occlusion and permeation rays at Target, so GetTargetMuffling says how muffled Target sounds from here. Needs occlusion or permeation rays set before this emitter begins play. Kept across world reloads
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio|Targets")
	void AddTarget(AVAEmitter* Target);

	// Stops casting rays at Target
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio|Targets")
	void RemoveTarget(AVAEmitter* Target);

	// True once AddTarget was called with Target, even before either emitter has joined a world. On a listener, true for every emitter it raytraces
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Targets")
	bool HasTarget(AVAEmitter* Target) const;

	// Target's muffling as heard from this emitter. bSuccess is false (and GainLF/GainHF are zeroed) until this emitter has raytraced Target at least once
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Targets")
	void GetTargetMuffling(AVAEmitter* Target, bool& bSuccess, float& GainLF, float& GainHF) const;

	// Creates the VA emitter and wires up audio components. Safe to call repeatedly: no-ops (returns true) if already registered with the world, returns false if the level's VAWorld hasn't begun play yet or initialisation failed. A listener that isn't current is registered but has no handle
	bool TryInitializeEmitter();

	// Called from the SDK callbacks during vaWorldUpdate. The Blueprint delegates are broadcast later by FlushPendingEvents, after vaWorldUpdate returns, so a handler that spawns or destroys emitters can't re-enter the SDK
	void QueueRaytracingComplete();
	void QueueRaytracedByListener(float gainLF, float gainHF);
	void QueueTargetRaytraced(AVAEmitter* target, float gainLF, float gainHF);
	void FlushPendingEvents();

	// Called from the OnRemoved callback once the SDK has removed handle from the world. The world destroys it later
	void OnEmitterRemoved(VAEmitter* handle);

	// Raytraces this emitter once, then suspends it (see SetSuspended) as soon as it's ready to play, so its reverb, ambience and muffling results are reused for the rest of its lifetime and its reverb tail. Its muffling doesn't follow the listener once it's suspended. For short sounds
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio")
	bool bRaytraceOnce = false;

	// --- Reverb ---

	// Number of reverb rays cast
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0"))
	int32 ReverbRayCount = 0;

	// Number of bounces per reverb ray
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0"))
	int32 ReverbBounceCount = 0;

	// The percentage of returning energy required for reverb to be at full volume
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.001", ClampMax = "1.0"))
	float ReverbEnergyCap = 0.15f;

	// Energy threshold below which reverb rays stop bouncing to prevent unnecessary traversal
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.001"))
	float MinimumReverbEnergy = 0.01f;

	// The loudest linear volume (0-1) this emitter's dry source will ever be played at. Used to estimate how long its reverb tail stays audible, as a quieter source's reverb tail finishes sooner
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxVolume = 1.0f;

	// How long (in milliseconds) the echogram records data for. Returning reverb rays after this period will be ignored
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "1"))
	int32 MaxEchogramTime = 5000;

	// The length (in milliseconds) of each entry in the echogram
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "1"))
	int32 EchogramGranularity = 100;

	// When true, this emitter's reverb is blended into the world's grouped reverb submixes
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bAffectsGroupedReverb = false;

	// When true, this emitter is kept alive after being removed from the world while its reverb tail continues to play
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (EditCondition = "bAffectsGroupedReverb"))
	bool bKeepReverbTailAlive = true;

	// When true, grouped reverbs calculate the direction and gain they're heard from relative to this emitter. Listeners enable this
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bHasRelativeReverb = false;

	// When bAffectsGroupedReverb is false, this emitter uses the current listener's ListenerReverbSubmix if this is true, and has no reverb if it's false
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bUseListenerReverb = false;

	// --- Muffling ---

	// Number of occlusion rays cast
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0"))
	int32 OcclusionRayCount = 0;

	// Maximum number of bounces per occlusion ray
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0"))
	int32 OcclusionBounceCount = 0;

	// Low-frequency energy threshold below which occlusion rays stop bouncing to prevent unnecessary traversal
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.01"))
	float MinimumOcclusionEnergy = 0.01f;

	// Number of permeation rays cast
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0"))
	int32 PermeationRayCount = 0;

	// Number of bounces per permeation ray
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0"))
	int32 PermeationBounceCount = 0;

	// Energy threshold below which permeation rays are cancelled to prevent unnecessary traversal
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.01"))
	float MinimumPermeationEnergy = 0.01f;

	// Percentage of occlusion energy required for this emitter to be at full volume. Defaults to 15% of the OcclusionRayCount of the emitter raytracing it (usually the listener)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", UIMax = "1.0", Delta = "0.001"))
	float OcclusionEnergyCap = 0.15f;

	// Percentage of permeation energy required for this emitter to be at full volume. Defaults to 15% of the PermeationRayCount * PermeationBounceCount of the emitter raytracing it (usually the listener)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", UIMax = "1.0", Delta = "0.001"))
	float PermeationEnergyCap = 0.15f;

	// --- Ambience ---

	// Number of ambient occlusion rays cast
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Ambience", meta = (ClampMin = "0"))
	int32 AmbientOcclusionRayCount = 0;

	// Maximum number of bounces per ambient occlusion ray
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Ambience", meta = (ClampMin = "0"))
	int32 AmbientOcclusionBounceCount = 0;

	// Percentage of ambient occlusion energy required for the emitter to be at full volume
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Ambience", meta = (ClampMin = "0.0", UIMax = "1.0", Delta = "0.001"))
	float AmbientOcclusionEnergyCap = 0.15f;

	// Low-frequency energy threshold below which ambient occlusion rays stop bouncing to prevent unnecessary traversal
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Ambience", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.001"))
	float MinimumAmbientOcclusionEnergy = 0.01f;

	// Number of ambient permeation rays cast
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Ambience", meta = (ClampMin = "0"))
	int32 AmbientPermeationRayCount = 0;

	// Maximum number of bounces per ambient permeation ray
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Ambience", meta = (ClampMin = "0"))
	int32 AmbientPermeationBounceCount = 0;

	// Percentage of ambient permeation energy required for the emitter to be at full volume
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Ambience", meta = (ClampMin = "0.0", UIMax = "1.0", Delta = "0.001"))
	float AmbientPermeationEnergyCap = 0.15f;

	// Energy threshold below which ambient permeation rays are cancelled to prevent unnecessary traversal
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Ambience", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.001"))
	float MinimumAmbientPermeationEnergy = 0.01f;

	// --- Clustering ---

	// Whether this emitter can share its rays with other nearby emitters that also have clustering enabled. Emitters in a cluster share the same reverb and ambience results
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Clustering")
	bool bClusteringEnabled = false;

	// The maximum distance (in world units) between this emitter and the centre of a cluster, for it to share that cluster's rays. If two emitters have different distances, the smaller one is used. The default is 500 (5 m)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Clustering", meta = (ClampMin = "0.01", EditCondition = "bClusteringEnabled"))
	float ClusteringDistance = 500.0f;

	// --- Advanced ---

	// User-defined integer tag for categorising emitters
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Advanced")
	int32 Type = 0;

	// Controls the number of trails that are 'refreshed' each frame. Refreshing a trail involves re-casting the first ray, and if it hits a different position than last time, the entire trail will be trimmed and recalculated. See RefreshDistanceThreshold for the allowed distance between old and new bounce positions.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Advanced", meta = (ClampMin = "0"))
	int32 TrailRefreshCount = 16;

	// The allowed distance between new and old bounce positions when refreshing trails. See TrailRefreshCount for more information.
#if 0 // VA_UE4
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Advanced", meta = (ClampMin = "0.0"))
	float RefreshDistanceThreshold = 1.0f;
#else // VA_UE4
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Advanced", meta = (ClampMin = "0.0"))
	double RefreshDistanceThreshold = 1.0;
#endif // VA_UE4

	// Seed used to randomise scattering vectors. Each new emitter gets a random seed
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Advanced")
	int32 ScatteringSeed = 0;

	// Whether this emitter's position is clamped to world bounds, to prevent going out of bounds
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Advanced")
	bool bClampPosition = true;

	// --- Debug Rendering ---
	// Editor/debug-window visualisation only - no effect on raytracing.

	// Whether to render each trail a different colour in the debug window
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug Rendering")
	bool bRandomTrailColor = false;

	// Colour of ray trails in the debug window
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug Rendering")
	FColor TrailColor = FColor(255, 255, 255, 25);

	// Colour of reverb rays in the debug window
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug Rendering")
	FColor ReverbColor = FColor(27, 247, 255, 51);

	// Colour of occlusion rays in the debug window
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug Rendering")
	FColor OcclusionColor = FColor(113, 255, 164, 51);

	// Colour of permeation rays in the debug window
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug Rendering")
	FColor PermeationColor = FColor(255, 127, 42, 51);

	// Colour of ambient permeation rays in the debug window
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug Rendering")
	FColor AmbientPermeationColor = FColor(255, 204, 0, 51);

	// --- Visualisation ---

	// Set by the UVAVisualisation on this actor while it receives visualisation data
	UPROPERTY(Transient)
	UVAVisualisation* VisualisationComponent = nullptr;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

protected:
	virtual bool ValidateConfig() { return true; }

	virtual void InitializeTypeSpecific();

	// Called from EndPlay before the VAEmitter* is destroyed and removed from the vaWorld. Subclasses tear down their own audio components/presets here
	virtual void DeinitializeTypeSpecific();

	// Called every Tick() after the shared position sync has run. Subclasses do their own per-frame work here (filter application, etc)
	virtual void TickTypeSpecific(float DeltaTime);

	// Pushes every property to the SDK handle
	virtual void UpdateVAEmitter();

	// Creates the SDK handle and adds it to the world. Listeners override these, as every listener in a world shares one handle
	virtual bool AttachToWorld();
	virtual void DetachFromWorld();

	// Creates a handle with this actor's callbacks. Properties aren't pushed yet
	void CreateEmitter();

	// Points a handle's user data, name and position at this actor
	void AdoptEmitter(VAEmitter* handle);

	// For a handle that was never added to the world
	void DestroyUnaddedEmitter();

	bool IsRegistered() const { return registered; }

	// Removes this emitter from the world for good, as its actor is about to be destroyed. It keeps its handle until the SDK invokes OnRemoved (after the in-flight raytracing results, and the reverb tail if bKeepReverbTailAlive), which clears Emitter. Tick and IsReadyToPlay stop until then
	void BeginFinalRemoval();

	bool IsFinalRemovalStarted() const { return finalRemoval; }

	// Starts every UVAVisualisation on this actor that has begun play, once this actor holds a handle
	void InitializeVisualisations();

	// Stops them. Call before this actor lets go of its handle
	void TeardownVisualisations();

	VAEmitter* Emitter = nullptr;

	// Resolved by TryInitializeEmitter
	UPROPERTY(Transient)
	AVAWorld* AudioWorld = nullptr;

	// Updated every tick while bAffectsGroupedReverb is set
	int32 CurrentGroupedReverbIndex = -1;

	// Targets are added for every emitter in the world (listener) or each AddTarget call, so the missing rays error is only logged once
	bool warnedNoTargetRays = false;

private:
	// Every target added with AddTarget, including ones that haven't joined this emitter's VAWorld yet
	TArray<TWeakObjectPtr<AVAEmitter>> DesiredTargets;

	// Logs an error once if this emitter can't raytrace targets. Reads the SDK handle once registered, or the properties before then
	bool CheckTargetRays();

	// Adds Target to the SDK handle if both emitters are registered in the same VAWorld
	void WireTarget(AVAEmitter* Target);

	// Called once this emitter registers, to add the targets that were waiting on either side. Prunes destroyed targets
	void WireTargets();

	void WireTargetIfWanted(AVAEmitter* Target);

	bool registered = false;
	bool failedInitialisation = false;
	bool finalRemoval = false;

	// Kept separate from the handle, which doesn't exist before this emitter joins a VAWorld and is replaced if it joins another
	bool suspendRequested = false;

	// Belongs to the handle, so it's reset when the handle is released
	FVAHeldMuffling HeldMuffling;

	// Set while this emitter waits for the level's VAWorld to begin play
	FDelegateHandle WorldRegisteredHandle;

	void OnWorldRegistered();
	void WaitForWorld();
	void StopWaitingForWorld();

	// Bound from BeginPlay to EndPlay. When the VAWorld ends play first, this emitter frees its handle and waits for the next VAWorld
	FDelegateHandle WorldUnregisteredHandle;

	void OnWorldUnregistered();

	// The subsystem both delegates are bound on. It belongs to the map this actor is in, which changes when seamless travel carries the actor into a new map
	TWeakObjectPtr<UVAWorldSubsystem> BoundSubsystem;

	void BindWorld();
	void UnbindWorld();

	// Seamless travel moved this actor into another map without EndPlay or BeginPlay, so it rebinds to that map's subsystem and joins its VAWorld
	void OnWorldChanged();

	// Set once a VAWorld was found, even if it has ended play since
	bool foundWorld = false;

	// Tears down subclass state, leaves the world and releases the handle. Shared by EndPlay and OnWorldUnregistered
	void LeaveWorld();

	bool pendingRaytracingComplete = false;
	bool pendingRaytracedByListener = false;
	float pendingGainLF = 0.0f;
	float pendingGainHF = 0.0f;
	TArray<FVAPendingTargetRaytraced> pendingTargetRaytraced;

	// Removes the emitter from the world and hands its handle to the world, which destroys it once the SDK has let go of it
	void ReleaseEmitter();

	// CurrentGroupedReverbIndex, or -1 without bAffectsGroupedReverb
	int32 GetReverbSendGroupedReverbIndex() const;
};
