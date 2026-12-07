// Human-reviewed

#include "VASubmixEffectReverbTone.h"
#include "VAFilterConversion.h"

void FVASubmixEffectReverbTone::Init(const FSoundEffectSubmixInitData& InitData)
{
	// TODO - when is the sample rate unknown?
	SampleRate = InitData.SampleRate > 0.0f ? InitData.SampleRate : VA_ASSUMED_SAMPLE_RATE;
	LowPass = FVAOnePoleLowPass();
	LowShelf = FVALowShelf();
}

void FVASubmixEffectReverbTone::OnPresetChanged()
{
	GET_EFFECT_SETTINGS(VASubmixEffectReverbTone);
	PendingSettings.SetParams(Settings);
}

void FVASubmixEffectReverbTone::OnProcessAudio(const FSoundEffectSubmixInputData& InData, FSoundEffectSubmixOutputData& OutData)
{
	FVASubmixEffectReverbToneSettings NewSettings;

	if (PendingSettings.GetParams(&NewSettings))
	{
		LowPass.SetTarget(VAOnePoleCoefficientForGain(FMath::Clamp(NewSettings.GainHF, 0.0f, 1.0f), NewSettings.HFReference, SampleRate));
		LowShelf.SetTarget(NewSettings.LFReference, FMath::Clamp(NewSettings.LowShelfGain, -36.0f, 12.0f), SampleRate);
	}

	const int32 numChannels = FMath::Max(InData.NumChannels, 1);
	float* samples = OutData.AudioBuffer->GetData();

	FMemory::Memcpy(samples, InData.AudioBuffer->GetData(), sizeof(float) * InData.NumFrames * numChannels);

	// Apply the low pass filter
	// TODO - faster to combine these together, rather than processing the samples twice?
	LowPass.Process(samples, InData.NumFrames, numChannels);
	LowShelf.Process(samples, InData.NumFrames, numChannels);
}

void UVASubmixEffectReverbTonePreset::SetSettings(const FVASubmixEffectReverbToneSettings& InSettings)
{
	Settings = InSettings;
	UpdateSettings(InSettings);
}
