// AI-created

#pragma once

#include "CoreMinimal.h"
#include "VASourcePlayback.h"
#include "VAHeldMuffling.h"
#include "VAOneShot.generated.h"

struct VAEmitter;
class AVAEmitter;
class UAudioComponent;
class USoundAttenuation;

// Where AVAWorld::PlaySoundLeech plays its sound. It's attached to the emitter in every mode, so it follows the emitter as it moves, and its muffling and reverb always come from the emitter's position
UENUM(BlueprintType)
enum class EVALeechLocation : uint8
{
	// Plays at the emitter's position. Location is ignored
	EmitterPosition,

	// Location is an offset in the emitter's local space, so it rotates with the emitter
	LocalOffset,

	// Location is a world-space position
	WorldPosition,
};

// Settings for a sound played by AVAWorld::PlaySoundAtLocation, SpawnSoundAtLocation or SpawnSoundAttached. Each field sets the AVASource (or, for PlaySoundAtLocation, SDK emitter) property of the same name
USTRUCT(BlueprintType)
struct VAUDIOUNREAL_API FVAOneShotSettings
{
	GENERATED_BODY()

	// --- Source ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ClampMin = "0.0", UIMax = "1.0"))
	float VolumeMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ClampMin = "0.01", UIMax = "4.0"))
	float PitchMultiplier = 1.0f;

	// Used instead of the sound's own Sound Attenuation when set
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	USoundAttenuation* AttenuationSettings = nullptr;

	// Raytraces the sound once, then reuses its reverb, ambience and muffling for the rest of its lifetime and its reverb tail, so its muffling doesn't follow the listener. Only used by PlaySoundAtLocation and SpawnSoundAtLocation, as an attached sound moves and keeps raytracing
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	bool bRaytraceOnce = true;

	// Like UGameplayStatics, a short sound (au.SoundDistanceOptimizationLength) that starts out of range of every listener isn't played. Turn it off to play it anyway, e.g. so its reverb is heard from further away than its dry sound, which needs the Play When Silent virtualization mode. Only used by PlaySoundAtLocation, as a spawned VASource always plays
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	bool bCullWhenOutOfRange = true;

	// --- Reverb ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0"))
	int32 ReverbRayCount = 64;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0"))
	int32 ReverbBounceCount = 64;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.001", ClampMax = "1.0"))
	float ReverbEnergyCap = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.001"))
	float MinimumReverbEnergy = 0.01f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxVolume = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "1"))
	int32 MaxEchogramTime = 5000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "1"))
	int32 EchogramGranularity = 100;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bAffectsGroupedReverb = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bKeepReverbTailAlive = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bUseListenerReverb = false;

	// --- Muffling ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", UIMax = "1.0", Delta = "0.001"))
	float OcclusionEnergyCap = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", UIMax = "1.0", Delta = "0.001"))
	float PermeationEnergyCap = 0.15f;

	// --- Clustering ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Clustering")
	bool bClusteringEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Clustering", meta = (ClampMin = "0.01"))
	float ClusteringDistance = 500.0f;

	// --- Advanced ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Advanced")
	int32 Type = 0;
};

// A sound started by AVAWorld::PlaySoundAtLocation, PlaySoundRelative or PlaySoundLeech, which the world updates every tick instead of spawning an actor for it
USTRUCT()
struct FVAOneShot
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	FVASourcePlayback Playback;

	// The component to play once the results are ready. Null once it plays, or if there's no audio device
	UPROPERTY(Transient)
	UAudioComponent* PendingComponent = nullptr;

	// The leeched emitter, or null for a relative or location sound
	TWeakObjectPtr<AVAEmitter> Emitter;

	// A location sound's own SDK emitter, owned by the world and released to its orphans when the sound ends
	VAEmitter* Handle = nullptr;

	// A location sound's position, checked against the bounds every tick
	FVector Location = FVector::ZeroVector;

	// Names the handle in errors and the debug window
	FString Name;

	bool bRelative = false;

	// Waiting for the results before playing
	bool bPending = false;

	// A location sound's settings that are read every tick
	bool bAffectsGroupedReverb = false;
	bool bUseListenerReverb = false;
	bool bRaytraceOnce = true;

	// A location sound's muffling once bRaytraceOnce has suspended it
	FVAHeldMuffling HeldMuffling;
};
