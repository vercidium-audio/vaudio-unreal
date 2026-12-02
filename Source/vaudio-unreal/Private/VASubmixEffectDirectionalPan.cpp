// AI-created

#include "VASubmixEffectDirectionalPan.h"
#include "VAReverbConversion.h"

FVASubmixEffectDirectionalPan::FVASubmixEffectDirectionalPan()
{
}

void FVASubmixEffectDirectionalPan::Init(const FSoundEffectSubmixInitData& InitData)
{
	SampleRate = InitData.SampleRate > 0.0f ? InitData.SampleRate : 48000.0f;
	RenderThreadPan = 0.0f;
	RenderThreadGain = 1.0f;
	TargetGain = 1.0f;
	RenderThreadCoefficient = 0.0f;
	TargetCoefficient = 0.0f;
	FilterState.Reset();
}

void FVASubmixEffectDirectionalPan::OnPresetChanged()
{
	GET_EFFECT_SETTINGS(VASubmixEffectDirectionalPan);
	PendingSettings.SetParams(Settings);
}

void FVASubmixEffectDirectionalPan::OnProcessAudio(const FSoundEffectSubmixInputData& InData, FSoundEffectSubmixOutputData& OutData)
{
	FVASubmixEffectDirectionalPanSettings NewSettings;
	if (PendingSettings.GetParams(&NewSettings))
	{
		RenderThreadPan = FMath::Clamp(NewSettings.Pan, -1.0f, 1.0f);
		TargetGain = FMath::Clamp(NewSettings.GainLF, 0.0f, 1.0f);

		// At gainLF 0 the output is silent, so the low pass is left as it was
		if (TargetGain > 0.0f)
			TargetCoefficient = VAOnePoleCoefficientForGain(FMath::Clamp(NewSettings.GainHF, 0.0f, 1.0f) / TargetGain, NewSettings.HFReference, SampleRate);
	}

	Audio::FAlignedFloatBuffer& InAudioBuffer = *InData.AudioBuffer;
	Audio::FAlignedFloatBuffer& OutAudioBuffer = *OutData.AudioBuffer;

	const int32 numChannels = FMath::Max(InData.NumChannels, 1);
	const int32 numFrames = FMath::Max(InData.NumFrames, 1);

	if (FilterState.Num() != numChannels)
		FilterState.Init(0.0f, numChannels);

	// Equal-power pan law: left/right gains trace a quarter-circle so L^2 + R^2 stays constant as
	// pan sweeps from -1 to 1, avoiding the perceived volume dip a linear crossfade would cause.
	const float panAngle = (RenderThreadPan + 1.0f) * (PI / 4.0f);
	const float leftGain = FMath::Cos(panAngle);
	const float rightGain = FMath::Sin(panAngle);

	// Stepping the level or low pass straight to their targets would click
	const float startGain = RenderThreadGain;
	const float gainStep = (TargetGain - startGain) / numFrames;
	const float startCoefficient = RenderThreadCoefficient;
	const float coefficientStep = (TargetCoefficient - startCoefficient) / numFrames;
	RenderThreadGain = TargetGain;
	RenderThreadCoefficient = TargetCoefficient;

	for (int32 frameIndex = 0; frameIndex < InData.NumFrames; ++frameIndex)
	{
		const float gain = startGain + gainStep * (frameIndex + 1);
		const float coefficient = startCoefficient + coefficientStep * (frameIndex + 1);

		for (int32 channel = 0; channel < numChannels; ++channel)
		{
			const int32 sampleIndex = frameIndex * numChannels + channel;
			float& state = FilterState[channel];
			state += (1.0f - coefficient) * (InAudioBuffer[sampleIndex] - state);

			// Mono sums the virtual left/right back down, and an unknown layout is left unpanned rather than guessing at it
			float panGain = 1.0f;

			if (InData.NumChannels == 2)
				panGain = channel == 0 ? leftGain : rightGain;
			else if (InData.NumChannels == 1)
				panGain = leftGain + rightGain;

			OutAudioBuffer[sampleIndex] = state * gain * panGain;
		}
	}
}

void UVASubmixEffectDirectionalPanPreset::SetSettings(const FVASubmixEffectDirectionalPanSettings& InSettings)
{
	UpdateSettings(InSettings);
}

void UVASubmixEffectDirectionalPanPreset::SetPan(float NewPan)
{
	// Settings is only the editor-facing default, UpdateSettings writes the live copy
	FVASubmixEffectDirectionalPanSettings NewSettings = GetSettings();
	NewSettings.Pan = NewPan;
	SetSettings(NewSettings);
}

void UVASubmixEffectDirectionalPanPreset::SetGains(float NewGainLF, float NewGainHF, float NewHFReference)
{
	FVASubmixEffectDirectionalPanSettings NewSettings = GetSettings();
	NewSettings.GainLF = NewGainLF;
	NewSettings.GainHF = NewGainHF;
	NewSettings.HFReference = NewHFReference;
	SetSettings(NewSettings);
}
