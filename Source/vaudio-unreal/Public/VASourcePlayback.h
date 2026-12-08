// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include "VAFilterConversion.h"
#include <atomic>
#include "VASourcePlayback.generated.h"

class UAudioComponent;
class USoundSubmix;

// Owns every audio component a source plays, and pushes the muffling filter, volume/pitch multipliers, dry output toggle and reverb send to them. Each Play() adds a component, so repeated plays overlap instead of cutting each other off, like Godot's ALSource. Every audio mixer call a source makes goes through here
USTRUCT()
struct VAUDIOUNREAL_API FVASourcePlayback
{
	GENERATED_BODY()

	// Takes a component that hasn't started playing, applies the current state to it, then plays it StartTime seconds in. While paused it starts paused
	void Play(UAudioComponent* Component, float StartTime = 0.0f);

	void Stop();

	// False while paused, matching Godot's ALSource. Use HasSound() to include paused sounds
	bool IsPlaying() const { return !bPaused && HasSound(); }

	// Whether a sound is playing or paused
	bool HasSound() const;

	// Whether a looping sound is playing or paused
	bool HasLoopingSound() const;

	// Pauses every sound, and resumes them from the same time when unpaused. Sounds played while paused start paused
	void SetPaused(bool bPause);
	bool IsPaused() const { return bPaused; }

	// Moves every sound to Time seconds in, while playing or paused. UAudioComponent can't seek, so each one restarts there. A looping sound wraps around, and one that doesn't loop finishes if Time is past its end
	void Seek(float Time);

	// How many seconds into the most recently played sound it is, or 0 if nothing is playing. Only updated while the sound plays on an audio device
	float GetPlaybackTime() const;

	// Drops components that finished playing. Only for auto-destroyed components, as nothing else would destroy the dropped ones
	void RemoveFinished();

	// Set on each component by Play(). Off for pooled components, which their owner takes back after Stop()
	bool bAutoDestroy = true;

	// Whether Play() listens for each component's playback percent, for GetPlaybackTime(). Off for pooled one-shots, which nothing asks
	bool bTrackPlaybackTime = true;

	// Kept with no components (not playing yet, or no audio device), and applied by the next Play(). HFReference is the world's ReferenceFrequencyHF, which gainHF describes
	void SetFilter(float GainLF, float GainHF, float HFReference);

	void SetVolumeMultiplier(float Value);
	void SetPitchMultiplier(float Value);
	void SetDryOutputEnabled(bool bEnabled);

	// For components that aren't attached to the source
	void SetLocation(const FVector& Location);

	// Silences the old submix when it changes. The level is divided by the filter's gainLF, see VACompensateReverbSendLevel
	void SetReverbSend(USoundSubmix* Submix, float SendLevel, float MaxSendLevel = 1.0f);

	const FVASourceFilter& GetFilter() const { return Filter; }
	USoundSubmix* GetReverbSubmix() const { return ReverbSubmix; }
	float GetReverbSendLevel() const { return ReverbSendLevel; }

	// The distance attenuation Unreal applies to the sound's dry path, measured on the audio thread while it has a reverb send. Negative until measured, and after Stop()
	float GetDistanceAttenuation() const { return MeasuredAttenuation ? MeasuredAttenuation->load() : -1.0f; }

	// The component volume: gainLF x the volume multiplier
	float GetVolume() const { return Filter.GetVolume() * VolumeMultiplier; }
	float GetPitchMultiplier() const { return PitchMultiplier; }
	bool IsDryOutputEnabled() const { return bDryEnabled; }

	const TArray<UAudioComponent*>& GetComponents() const { return Components; }

private:
	UPROPERTY(Transient)
	TArray<UAudioComponent*> Components;

	UPROPERTY(Transient)
	USoundSubmix* ReverbSubmix = nullptr;

	FVASourceFilter Filter;

	// Plays the component at StartTime, and applies the reverb send and dry output, which belong to the sound it starts
	void StartComponent(UAudioComponent* Component, float StartTime);

	// The playback time of the newest component, updated from its OnAudioPlaybackPercentNative. Shared with that delegate, as the component can outlive this struct, and a struct in an array moves
	TSharedPtr<float> LatestPlaybackTime;

	// Written by the audio thread from VASetReverbSend, created by the first SetReverbSend
	TSharedPtr<std::atomic<float>, ESPMode::ThreadSafe> MeasuredAttenuation;

	bool bPaused = false;

	float ReverbSendLevel = 0.0f;
	float VolumeMultiplier = 1.0f;
	float PitchMultiplier = 1.0f;
	bool bDryEnabled = true;
};

// Ends a play that's waiting (bAutoPlay, or a loop waiting for the bounds) as if it had played, so bAutoDestroy destroys its source. For Stop()
void VACancelPendingPlay(bool& bAutoPlayPending, bool& bPlayAttempted);

// For a source whose VAWorld ended play: stops Playback, and a loop that was playing waits to play again from the start once the next VAWorld is ready. A play that was already waiting keeps waiting, and a sound that doesn't loop has finished, so bAutoDestroy destroys its source. Returns whether a loop will play again
bool VAStopForWorldEnd(FVASourcePlayback& Playback, bool& bAutoPlayPending, bool& bPlayAttempted, float& PendingStartTime);

// The bounds rules for a source's Play() state, shared by VASource and VASourceLeech. While bSilenced (see AVAEmitter::IsSilencedByBounds) it stops Playback: a loop that was playing waits to play again from the start (bAutoPlayPending), and anything else that was waiting to play ends as if it had played, so bAutoDestroy destroys its source. Returns bSilenced, when nothing should start
bool VAApplyBoundsRules(FVASourcePlayback& Playback, bool bSilenced, bool bLooping, bool& bAutoPlayPending, bool& bPlayAttempted);

// For Play() while bSilenced: a loop waits to play once back inside, anything else is warned about and ends as if it had played. Returns bSilenced, when Play() should return false
bool VAApplyBoundsRulesOnPlay(const UObject* Source, FVASourcePlayback& Playback, bool bSilenced, bool bLooping, bool& bAutoPlayPending, bool& bPlayAttempted);
