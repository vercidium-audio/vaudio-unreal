// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include <atomic>

class UAudioComponent;
class USoundSubmix;
class USoundEffectSubmixPreset;

// The sound's distance attenuation, written by the audio thread. Negative until first measured
using FVAMeasuredAttenuation = TSharedPtr<std::atomic<float>, ESPMode::ThreadSafe>;

// Sets the component's send to a reverb submix. It's pre-distance-attenuation, so the reverb hears the sound at full level wherever the player is, and grouped reverbs apply distance attenuation to their output instead (AVAWorld::UpdateGroupedReverbDistanceGains). If MeasuredAttenuation is set, the audio thread stores the sound's distance attenuation in it, so call this every tick while the sound plays to keep it current
void VASetReverbSend(UAudioComponent* Component, USoundSubmix* Submix, float SendLevel, const FVAMeasuredAttenuation& MeasuredAttenuation = nullptr);

// Mutes or restores the component's main submix output without touching its submix sends, so reverb keeps playing while the dry signal is silenced.
void VASetDryOutputEnabled(UAudioComponent* Component, bool bEnabled);

// Adds an effect to the end of a submix's chain. In a cooked game a submix's registration with the mixer is still queued on the audio thread at BeginPlay, and adding an effect before it runs only logs "Submix instance not found", so this waits for it (and registers the submix if nothing has)
void VAAddSubmixEffect(const UObject* WorldContext, USoundSubmix* Submix, USoundEffectSubmixPreset* Preset);
