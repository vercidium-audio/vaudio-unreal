// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include "Misc/EngineVersionComparison.h"

constexpr float VA_MIN_LOW_PASS_CUTOFF_FREQUENCY = 200.0f;
constexpr float VA_MAX_LOW_PASS_CUTOFF_FREQUENCY = 20000.0f;

// Maps an SDK gainHF to a low-pass cutoff on a log-frequency scale, so equal steps in gainHF sound like equal steps in muffling
inline float VAGainHFToCutoffFrequency(float GainHF)
{
	float t = FMath::Clamp(GainHF, 0.0f, 1.0f);
	return FMath::Exp(FMath::Lerp(FMath::Loge(VA_MIN_LOW_PASS_CUTOFF_FREQUENCY), FMath::Loge(VA_MAX_LOW_PASS_CUTOFF_FREQUENCY), t));
}

// Whether a grouped reverb's relative gainLF is applied to its submix's output, like Godot, so a reverb tail that's already ringing follows the listener. Its sends are then at full level, which needs levels above 1 to make up for the muffled volume. 4.27 always clamps them to 1, so it scales the sends by the relative gainLF instead. Either way the output low passes by gainHF / gainLF
#if UE_VERSION_OLDER_THAN(5, 0, 0)
constexpr bool VA_REVERB_GAIN_ON_OUTPUT = false;
constexpr float VA_MAX_GROUPED_REVERB_SEND_LEVEL = 1.0f;
#else
constexpr bool VA_REVERB_GAIN_ON_OUTPUT = true;
constexpr float VA_MAX_GROUPED_REVERB_SEND_LEVEL = 20.0f;
#endif

// Pre-attenuation submix sends are tapped after the source's volume, so dividing by the volume sends the unmuffled signal to reverb, like Godot's fullReverb. This undershoots when the result would be above MaxSendLevel
inline float VACompensateReverbSendLevel(float SendLevel, float Volume, float MaxSendLevel = 1.0f)
{
	if (SendLevel <= 0.0f)
		return 0.0f;

	return Volume * MaxSendLevel <= SendLevel ? MaxSendLevel : SendLevel / Volume;
}

// The muffling filter shared by every source type: gainLF sets the volume, gainHF sets the component's low-pass filter. Unlike the volume and the source effect chain, that filter is applied after the pre-attenuation reverb send, so it only muffles the dry path. Unreal's own occlusion/attenuation LPF is combined with it, and the lowest cutoff wins. FVASourcePlayback pushes it to the audio components
struct FVASourceFilter
{
	// Returns true if the volume or cutoff changed
	bool Apply(float GainLF, float GainHF)
	{
		float cutoff = VAGainHFToCutoffFrequency(GainHF);

		if (cutoff == CutoffFrequency && GainLF == Volume)
			return false;

		CutoffFrequency = cutoff;
		Volume = GainLF;
		return true;
	}

	float CompensateReverbSendLevel(float SendLevel, float MaxSendLevel) const { return VACompensateReverbSendLevel(SendLevel, Volume, MaxSendLevel); }

	float GetVolume() const { return Volume; }
	float GetCutoffFrequency() const { return CutoffFrequency; }

private:
	float Volume = 1.0f;
	float CutoffFrequency = VA_MAX_LOW_PASS_CUTOFF_FREQUENCY;
};
