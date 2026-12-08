// AI-created

#include "VAReverbConversion.h"

// UE's plate reverb (FSubmixEffectReverb + FLateReflectionsFast) doesn't treat DecayTime as an RT60, so the reverb fields can't be passed through as-is.
// Its Density and Diffusion drive the plate's allpass diffusers, and vaudio's low values (e.g. 0.03-0.3 for concrete) turn the tail into discrete repeats ~100 ms apart, so both are held at PlateDiffusion. DecayTime is then picked from a measured table so the plate's RT60 matches vaudio's, and DecayHFRatio from the HF decay ratio. The reverb_tail_rt60 automation test checks this

// Mean length of the left (908 + 4217 + 2656 + 3136) and right (672 + 4453 + 1800 + 3720) plate loops, in samples at the plates' 29761 Hz reference rate
static constexpr float PlatePassSeconds = 10781.0f / 29761.0f;

static constexpr float PlateDiffusion = 0.8f;

// UE DecayTime input -> measured RT60 of the plate at PlateDiffusion with no dampening (DecayHFRatio 0.05), from reverb_tail_rt60. Re-measure if PlateDiffusion or the engine's reverb changes
static constexpr float DecayTimeInputs[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 4.5f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f, 12.0f, 14.0f };
static constexpr float MeasuredRT60s[] = { 0.309f, 0.585f, 0.991f, 1.245f, 1.435f, 1.599f, 1.8f, 2.04f, 2.367f, 2.724f, 3.206f, 3.832f, 4.709f, 5.969f, 8.026f, 8.619f, 9.264f, 10.008f, 10.931f, 11.993f, 15.391f, 21.328f };

static float DecayTimeInputForRT60(float RT60)
{
	constexpr int32 count = UE_ARRAY_COUNT(MeasuredRT60s);
	RT60 = FMath::Clamp(RT60, MeasuredRT60s[0], MeasuredRT60s[count - 1]);

	for (int32 i = 1; i < count; ++i)
	{
		if (RT60 <= MeasuredRT60s[i])
		{
			float alpha = (RT60 - MeasuredRT60s[i - 1]) / (MeasuredRT60s[i] - MeasuredRT60s[i - 1]);
			return FMath::Lerp(DecayTimeInputs[i - 1], DecayTimeInputs[i], alpha);
		}
	}

	return DecayTimeInputs[count - 1];
}

// Linear gain per plate pass that decays by 60 dB over RT60 seconds
static float PassGainForRT60(float RT60)
{
	return FMath::Pow(10.0f, -3.0f * PlatePassSeconds / FMath::Max(RT60, 0.001f));
}

FSubmixEffectReverbSettings vaReverbToSubmixSettings(const VAReverb* reverb)
{
	FSubmixEffectReverbSettings settings;

	float rt60 = FMath::Clamp(reverb->decayTime, 0.1f, 20.0f);
	float rt60HF = rt60 * FMath::Clamp(reverb->decayHFRatio, 0.1f, 2.0f);

	// The LPF handles HF decaying faster than mid. It can't make HF decay slower, so ratios above 1 are flat
	float passGain = PassGainForRT60(rt60);
	float dampening = VAOnePoleCoefficientForGain(PassGainForRT60(rt60HF) / passGain, reverb->hfReference, VA_ASSUMED_SAMPLE_RATE);

	// (1 - Dampening) also scales the whole tail, so cap it at half the mid decay rate. Long tails then get less HF damping than asked, but keep their mid RT60
	dampening = FMath::Min(dampening, 1.0f - FMath::Sqrt(passGain));

	// (1 - Dampening) takes a fixed number of dB off every pass, and the table covers the rest of the decay rate
	float dampeningDbPerSecond = -20.0f * FMath::LogX(10.0f, 1.0f - dampening) / PlatePassSeconds;
	float undampedDbPerSecond = FMath::Max(60.0f / rt60 - dampeningDbPerSecond, 0.001f);

	settings.DecayTime           = DecayTimeInputForRT60(60.0f / undampedDbPerSecond);
	settings.DecayHFRatio        = 0.05f + dampening / 0.999f * 1.9f;
	settings.Density             = PlateDiffusion;
	settings.Diffusion           = PlateDiffusion;
	// Unreal's plate reverb ignores LateGain and drives the late tail level from Gain instead, so fold lateReverbGain into it
	settings.Gain                = FMath::Clamp(reverb->gain * reverb->lateReverbGain, 0.0f, 1.0f);
	settings.ReflectionsGain     = FMath::Clamp(reverb->reflectionsGain,     0.0f,   3.16f);
	settings.ReflectionsDelay    = FMath::Clamp(reverb->reflectionsDelay,    0.0f,   0.3f);
	settings.LateGain            = FMath::Clamp(reverb->lateReverbGain,      0.0f,  10.0f);
	settings.LateDelay           = FMath::Clamp(reverb->lateReverbDelay,     0.0f,   0.1f);
	settings.AirAbsorptionGainHF = FMath::Clamp(reverb->airAbsorptionGainHF, 0.0f,   1.0f);

	// The plate plays the louder band, and VASubmixEffectReverbTone cuts the quieter one at its reference frequency. The plate's own GainHF only filters the early reflections, at no particular frequency, so it's left flat
	settings.WetLevel            = FMath::Clamp(FMath::Max(reverb->gainLF, reverb->gainHF), 0.0f, 1.0f);
	settings.GainHF              = 1.0f;
	settings.DryLevel            = 0.0f;

	return settings;
}

FVASubmixEffectReverbToneSettings vaReverbToToneSettings(const VAReverb* reverb)
{
	FVASubmixEffectReverbToneSettings settings;
	float louder = FMath::Max(reverb->gainLF, reverb->gainHF);

	// gainHF / gainLF is the HF/LF energy ratio, but GainHF is an amplitude gain, so take its square root
	settings.GainHF       = louder > 0.0f ? FMath::Clamp(FMath::Sqrt(FMath::Max(reverb->gainHF, 0.0f) / louder), 0.0f, 1.0f) : 1.0f;
	settings.HFReference  = FMath::Clamp(reverb->hfReference, 20.0f, 20000.0f);
	settings.LowShelfGain = FMath::Clamp(reverb->lowShelfGain, -36.0f, 12.0f);
	settings.LFReference  = FMath::Clamp(reverb->lfReference, 20.0f, 1000.0f);
	return settings;
}

void VASetReverbPresetSettings(USubmixEffectReverbPreset* preset, const FSubmixEffectReverbSettings& settings)
{
	preset->Settings = settings;
	preset->SetSettings(settings);
}

USubmixEffectReverbPreset* VACreateSilentReverbPreset(UObject* outer)
{
	USubmixEffectReverbPreset* preset = NewObject<USubmixEffectReverbPreset>(outer);
	FSubmixEffectReverbSettings settings = preset->GetSettings();
	settings.WetLevel = 0.0f;
	settings.DryLevel = 0.0f;
	VASetReverbPresetSettings(preset, settings);
	return preset;
}
