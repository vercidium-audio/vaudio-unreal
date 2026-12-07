// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include "Misc/EngineVersionComparison.h"

constexpr float VA_MIN_LOW_PASS_CUTOFF_FREQUENCY = 200.0f;
constexpr float VA_MAX_LOW_PASS_CUTOFF_FREQUENCY = 20000.0f;

// UE doesn't pass the mixer's sample rate to sources or presets, so assume the default
constexpr float VA_ASSUMED_SAMPLE_RATE = 48000.0f;

// The coefficient a of a one-pole low pass (y += (1 - a) * (x - y)) whose magnitude at Frequency is Ratio. DC always passes at 1, and a is capped at 0.99 (about 0.016 at 5 kHz at 48 kHz)
inline float VAOnePoleCoefficientForGain(float Ratio, float Frequency, float SampleRate)
{
	if (Ratio >= 1.0f)
		return 0.0f;

	float r2 = Ratio * Ratio;
	float cosW = FMath::Cos(2.0f * PI * FMath::Min(Frequency, SampleRate * 0.49f) / SampleRate);
	float a = 1.0f - r2;
	float b = 1.0f - r2 * cosW;

	return FMath::Clamp((b - FMath::Sqrt(FMath::Max(b * b - a * a, 0.0f))) / a, 0.0f, 0.99f);
}

// The cutoff for a source's low pass, so the HF reference frequency comes through at gainHF / gainLF (gainLF is the source's volume). UE's source low pass is the same one-pole (Audio::FInterpolatedLPF, a = exp(-2 pi cutoff / sample rate)), so this is exact at the assumed sample rate
inline float VAMufflingCutoffFrequency(float GainLF, float GainHF, float HFReference)
{
	float ratio = GainLF > 0.0f ? FMath::Max(GainHF, 0.0f) / GainLF : 1.0f;
	float a = VAOnePoleCoefficientForGain(ratio, HFReference, VA_ASSUMED_SAMPLE_RATE);

	if (a <= 0.0f)
		return VA_MAX_LOW_PASS_CUTOFF_FREQUENCY;

	return FMath::Clamp(-FMath::Loge(a) * VA_ASSUMED_SAMPLE_RATE / (2.0f * PI), VA_MIN_LOW_PASS_CUTOFF_FREQUENCY, VA_MAX_LOW_PASS_CUTOFF_FREQUENCY);
}

// Whether a grouped reverb's relative gainLF is applied to its submix's output, like Godot, so a reverb tail that's already ringing follows the listener. Its sends are then at full level, which needs levels above 1 to make up for the muffled volume. 4.27 always clamps them to 1, so it scales the sends by the relative gainLF instead. Either way the output low passes by gainHF / gainLF
#if UE_VERSION_OLDER_THAN(5, 0, 0)
constexpr bool VA_REVERB_GAIN_ON_OUTPUT = false;
constexpr float VA_MAX_GROUPED_REVERB_SEND_LEVEL = 1.0f;
#else
constexpr bool VA_REVERB_GAIN_ON_OUTPUT = true;
constexpr float VA_MAX_GROUPED_REVERB_SEND_LEVEL = 20.0f;
#endif

// TODO - this is outdated, we now apply a custom low-pass filter to the output of reverb. The signal sent into the reverb submix should be un-muffled
// Pre-attenuation submix sends are tapped after the source's volume, so dividing by the volume sends the unmuffled signal to reverb, like Godot's fullReverb. This undershoots when the result would be above MaxSendLevel
inline float VACompensateReverbSendLevel(float SendLevel, float Volume, float MaxSendLevel = 1.0f)
{
	if (SendLevel <= 0.0f)
		return 0.0f;

	return Volume * MaxSendLevel <= SendLevel ? MaxSendLevel : SendLevel / Volume;
}

// The muffling filter shared by every source type: gainLF sets the volume, gainHF sets the component's low-pass filter at the world's HF reference frequency. Unlike the volume and the source effect chain, that filter is applied after the pre-attenuation reverb send, so it only muffles the dry path. Unreal's own occlusion/attenuation LPF is combined with it, and the lowest cutoff wins. FVASourcePlayback pushes it to the audio components
struct FVASourceFilter
{
	// Returns true if the volume or cutoff changed
	bool Apply(float GainLF, float GainHF, float HFReference)
	{
		float cutoff = VAMufflingCutoffFrequency(GainLF, GainHF, HFReference);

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
