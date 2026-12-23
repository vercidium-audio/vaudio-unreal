// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"
#include "VASourcePlayback.h"
#include "VASourceLeech.generated.h"

class AVAEmitter;

// A spatialised sound that reuses an AVAEmitter's muffling and reverb instead of raytracing itself, e.g. several gunshots and footsteps attached to one enemy. Like Godot's VASourceLeech
UCLASS(DisplayName = "VASourceLeech")
class VAUDIOUNREAL_API AVASourceLeech : public AActor
{
	GENERATED_BODY()

public:
	AVASourceLeech();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:
	virtual void Tick(float DeltaTime) override;

	// One of these is picked at random each time the sound plays
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ExposeOnSpawn = "true"))
	TArray<USoundBase*> SourceSounds;

	// Only used when this actor isn't attached to an AVAEmitter. The emitter it's attached to always takes priority
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ExposeOnSpawn = "true"))
	AVAEmitter* Emitter = nullptr;

	// When true, plays once the leeched emitter is ready to play (see IsReadyToPlay). Otherwise it only plays when Play() is called
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ExposeOnSpawn = "true"))
	bool bAutoPlay = false;

	// Destroys this actor once it has played and nothing is playing any more. The reverb tail belongs to the leeched emitter, so it isn't waited for. Disable this to call Play() repeatedly. A source that never plays isn't destroyed
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ExposeOnSpawn = "true"))
	bool bAutoDestroy = true;

	// Multiplies the volume set by muffling. The reverb send is scaled by it too
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ClampMin = "0.0", UIMax = "1.0"))
	float VolumeMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ClampMin = "0.01", UIMax = "4.0"))
	float PitchMultiplier = 1.0f;

	// How fast this source is moving, in world units per second, for the doppler effect. This doesn't move the source, and isn't calculated from its movement, so you must set it yourself. See also the VAWorld's DopplerScale
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	FVector Velocity = FVector::ZeroVector;

	// Silences this source's direct audio but keeps its reverb send. The VAWorld's bReverbOnly does this for every source
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	bool bReverbOnly = false;

	// Plays a random sound from SourceSounds, starting StartTime seconds in. Each call starts a new sound, so calls overlap. While paused it starts paused. Before IsReadyToPlay() is true it returns true and waits, then plays once ready (several calls while waiting play once, from the last StartTime). Returns false if this actor failed validation, if the sound couldn't be created (e.g. there's no audio device), or while the leeched emitter's IsSilencedByBounds is true, like AVASource::Play (any looping SourceSound counts as looping)
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio|Source")
	bool Play(float StartTime = 0.0f);

	// Stops every sound started by Play(), and cancels a play that's waiting (bAutoPlay, a Play() before ready, or a loop waiting for the bounds), as if it had played
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio|Source")
	void Stop();

	// Called by the VAWorld when it ends play. See VAStopForWorldEnd
	void OnAudioWorldEnded();

	// False while paused
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Source")
	bool IsPlaying() const { return Playback.IsPlaying(); }

	// See AVARaytracedSource::SetPaused
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio|Source")
	void SetPaused(bool bPause) { Playback.SetPaused(bPause); }

	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Source")
	bool IsPaused() const { return Playback.IsPaused(); }

	// See AVARaytracedSource::Seek
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio|Source")
	void Seek(float Time) { Playback.Seek(Time); }

	// See AVARaytracedSource::GetPlaybackTime
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Source")
	float GetPlaybackTime() const { return Playback.GetPlaybackTime(); }

	// True once the leeched emitter is ready to play, see AVAEmitter::IsReadyToPlay
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	bool IsReadyToPlay() const;

	// The emitter this source currently leeches: the AVAEmitter it's attached to, else Emitter
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	AVAEmitter* GetLeechedEmitter() const;

	const FVASourcePlayback& GetPlayback() const { return Playback; }

	// The leeched emitter's grouped reverb submix, the listener's ListenerReverbSubmix (bUseListenerReverb), or null. Resolved every tick, even with no audio device
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Reverb")
	USoundSubmix* GetReverbSubmix() const { return Playback.GetReverbSubmix(); }

	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Reverb")
	float GetReverbSendLevel() const { return Playback.GetReverbSendLevel(); }

private:
	UPROPERTY(Transient)
	FVASourcePlayback Playback;

	// Lets this actor attach to an emitter, and the audio components attach to this actor
	UPROPERTY(VisibleAnywhere, Category = "Vercidium Audio|Source")
	USceneComponent* SourceRootComponent = nullptr;

	bool bValidConfig = false;

	// A bAutoPlay or Play() waiting for IsReadyToPlay() (or a loop waiting for the bounds), started from PendingStartTime by Tick
	bool bPlayPending = false;
	float PendingStartTime = 0.0f;

	// Set by the first Play() once this source is ready, whether or not a sound could be created
	bool bPlayAttempted = false;

	bool bWarnedNoEmitter = false;

	// Pushes the multipliers and dry output toggle to Playback
	void UpdateMultipliers();

	// Pushes the multipliers, and the emitter's muffling and reverb send, to Playback
	void UpdatePlayback(AVAEmitter* emitter);

	// Whether any of SourceSounds loops, for the bounds rules
	bool IsLooping() const;
};
