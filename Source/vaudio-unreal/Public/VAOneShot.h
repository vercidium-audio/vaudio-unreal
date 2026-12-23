// AI-created

#pragma once

#include "CoreMinimal.h"
#include "VASourcePlayback.h"
#include "VAHeldMuffling.h"
#include "VAOneShot.generated.h"

struct VAEmitter;
class AVAEmitter;
class UAudioComponent;
class USceneComponent;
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

// Settings for a sound played by AVAWorld::PlaySoundAtLocation, PlaySoundAttached, SpawnSoundAtLocation or SpawnSoundAttached. Each field sets the AVASource (or, for the Play* functions, SDK emitter) property of the same name
USTRUCT(BlueprintType)
struct VAUDIOUNREAL_API FVAOneShotSettings
{
	GENERATED_BODY()

	// Scales the sound's volume. 1 plays it at its normal volume, 0.5 at half volume
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ClampMin = "0.0", UIMax = "1.0"))
	float VolumeMultiplier = 1.0f;

	// Scales the sound's pitch. 1 plays it at its normal pitch, 2 an octave higher, 0.5 an octave lower
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ClampMin = "0.01", UIMax = "4.0"))
	float PitchMultiplier = 1.0f;

	// How fast the sound is moving, in world units per second, for the doppler effect. This doesn't move the sound, and is fixed for the sound's lifetime. See also the VAWorld's DopplerScale
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	FVector Velocity = FVector::ZeroVector;

	// Used instead of the sound's own Sound Attenuation when set
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	USoundAttenuation* AttenuationSettings = nullptr;

	// Raytraces the sound once, then reuses its reverb, ambience and muffling for the rest of its lifetime and its reverb tail, so its muffling doesn't follow the listener. Only used by PlaySoundAtLocation and SpawnSoundAtLocation, as PlaySoundAttached and SpawnSoundAttached sounds move, so they keep raytracing
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	bool bRaytraceOnce = true;

	// Like UGameplayStatics, a short sound (au.SoundDistanceOptimizationLength) that starts out of range of every listener isn't played. Turn it off to play it anyway, e.g. so its reverb is heard from further away than its dry sound, which needs the Play When Silent virtualization mode. Only used by PlaySoundAtLocation and PlaySoundAttached, as a spawned VASource always plays
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	bool bCullWhenOutOfRange = true;

	// How many reverb rays to cast
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0"))
	int32 ReverbRayCount = 64;

	// How many times each reverb ray bounces. Ensure this is long enough for the echogram to fully decay
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0"))
	int32 ReverbBounceCount = 64;

	// How much reverb energy (as a fraction, 0.15 = 15%) needs to return to the listener, for reverb to be at full volume. Lower values will increase reverb volume
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.001", ClampMax = "1.0"))
	float ReverbEnergyCap = 0.15f;

	// A reverb ray stops bouncing once its energy drops below this threshold. Optimisation field
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.001"))
	float MinimumReverbEnergy = 0.01f;

	// The loudest volume (0-1) this sound will play at. Used to estimate how long its reverb tail stays audible, as a quieter sound's reverb fades out sooner. Reduce this if you notice sounds persisting too long in the debug window
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxVolume = 1.0f;

	// How long (in milliseconds) to listen for returning reverb rays. Rays that take longer than this are ignored
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "1"))
	int32 MaxEchogramTime = 5000;

	// The size (in milliseconds) of each time slot in the echogram. Smaller values give more detailed reverb timing, but risk producing invalid reverb (red gaps in the echogram). Ensure this value is large enough to produce consistent white lines in the echogram.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "1"))
	int32 EchogramGranularity = 100;

	// When true, this sound plays through the world's shared (grouped) reverb, and its reverb rays help shape that shared reverb. When false, this sound will have no reverb, unless UseListenerReverb is set to true.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bAffectsGroupedReverb = true;

	// When true, the sound's reverb keeps playing after the sound itself has finished, so its echo fades out naturally instead of cutting off
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bKeepReverbTailAlive = true;

	// Only used when Affects Grouped Reverb is off. When true, the sound uses the listener's reverb instead. When false, it has no reverb
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bUseListenerReverb = false;

	// How much of the direct sound (as a fraction, 0.15 = 15%) needs to reach the listener for the sound to be fully unmuffled. Lower values make sounds behind obstacles less muffled
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", UIMax = "1.0", Delta = "0.001"))
	float OcclusionEnergyCap = 0.15f;

	// How much sound (as a fraction, 0.15 = 15%) needs to pass through walls and objects for the sound to be fully unmuffled. Lower values make sounds through walls louder
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", UIMax = "1.0", Delta = "0.001"))
	float PermeationEnergyCap = 0.15f;

	// When true, this sound can share its raytracing with other nearby sounds that also have clustering enabled, which saves performance when many sounds play close together
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Clustering")
	bool bClusteringEnabled = false;

	// How close (in world units) this sound needs to be to a cluster to join it. The default is 500 (5 m)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Clustering", meta = (ClampMin = "0.01"))
	float ClusteringDistance = 500.0f;

	// A number of your choosing for tagging sounds, e.g. to differentiate footsteps from gunshots in your own code
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Advanced")
	int32 Type = 0;
};

// A sound started by AVAWorld::PlaySoundAtLocation, PlaySoundAttached, PlaySoundRelative or PlaySoundLeech, which the world updates every tick instead of spawning an actor for it
USTRUCT()
struct FVAOneShot
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	FVASourcePlayback Playback;

	// The component to play once the results are ready. Null once it plays, or if there's no audio device
	UPROPERTY(Transient)
	UAudioComponent* PendingComponent = nullptr;

	// The leeched emitter, or null for every other kind
	TWeakObjectPtr<AVAEmitter> Emitter;

	// A location or attached sound's own SDK emitter, owned by the world and released to its orphans when the sound ends
	VAEmitter* Handle = nullptr;

	// A location or attached sound's position, checked against the bounds every tick
	FVector Location = FVector::ZeroVector;

	// Follows AttachParent. Cleared if the parent is destroyed and the sound plays on, as it's then a location sound
	bool bAttached = false;
	bool bStopWhenAttachedToDestroyed = false;
	TWeakObjectPtr<USceneComponent> AttachParent;
	FName AttachPointName;

	// An attached sound's position in its socket's space
	FVector AttachOffset = FVector::ZeroVector;

	// Names the handle in errors and the debug window
	FString Name;

	bool bRelative = false;

	// Combined every tick into the playback's pitch, as doppler depends on where the listener is
	float PitchMultiplier = 1.0f;
	FVector Velocity = FVector::ZeroVector;

	// Waiting for the results before playing
	bool bPending = false;

	// A location or attached sound's settings that are read every tick
	bool bAffectsGroupedReverb = false;
	bool bUseListenerReverb = false;
	bool bRaytraceOnce = true;

	// A location sound's muffling once bRaytraceOnce has suspended it
	FVAHeldMuffling HeldMuffling;
};
