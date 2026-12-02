// Human-reviewed

#include "VASubmixEffectDirectionalPan.h"

FVASubmixEffectDirectionalPan::FVASubmixEffectDirectionalPan()
{
}

void FVASubmixEffectDirectionalPan::Init(const FSoundEffectSubmixInitData& InitData)
{
	RenderThreadPan = 0.0f;
	RenderThreadGain = 1.0f;
	TargetGain = 1.0f;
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
		TargetGain = FMath::Clamp(NewSettings.Gain, 0.0f, 1.0f);
	}

	Audio::FAlignedFloatBuffer& InAudioBuffer = *InData.AudioBuffer;
	Audio::FAlignedFloatBuffer& OutAudioBuffer = *OutData.AudioBuffer;

	// Equal-power pan law: left/right gains trace a quarter-circle so L^2 + R^2 stays constant as
	// pan sweeps from -1 to 1, avoiding the perceived volume dip a linear crossfade would cause.
	const float panAngle = (RenderThreadPan + 1.0f) * (PI / 4.0f);
	const float leftGain = FMath::Cos(panAngle);
	const float rightGain = FMath::Sin(panAngle);

	// Stepping the gain straight to its target would click
	const float startGain = RenderThreadGain;
	const float gainStep = (TargetGain - startGain) / FMath::Max(InData.NumFrames, 1);
	auto gainAt = [startGain, gainStep](int32 frameIndex) { return startGain + gainStep * (frameIndex + 1); };
	RenderThreadGain = TargetGain;

	if (InData.NumChannels == 2)
	{
		for (int32 frameIndex = 0; frameIndex < InData.NumFrames; ++frameIndex)
		{
			const int32 sampleIndex = frameIndex * 2;
			const float gain = gainAt(frameIndex);
			OutAudioBuffer[sampleIndex] = InAudioBuffer[sampleIndex] * leftGain * gain;
			OutAudioBuffer[sampleIndex + 1] = InAudioBuffer[sampleIndex + 1] * rightGain * gain;
		}
	}
	else if (InData.NumChannels == 1)
	{
		// Mono submix: split the single channel out to a virtual left/right using the same gains,
		// then sum back down so downstream channel count is unaffected.
		for (int32 frameIndex = 0; frameIndex < InData.NumFrames; ++frameIndex)
		{
			const float inputSample = InAudioBuffer[frameIndex] * gainAt(frameIndex);
			OutAudioBuffer[frameIndex] = inputSample * leftGain + inputSample * rightGain;
		}
	}
	else
	{
		// Unknown channel layout - apply the gain but no pan, rather than guessing at a layout
		for (int32 sampleIndex = 0; sampleIndex < InAudioBuffer.Num(); ++sampleIndex)
		{
			OutAudioBuffer[sampleIndex] = InAudioBuffer[sampleIndex] * gainAt(sampleIndex / FMath::Max(InData.NumChannels, 1));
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

void UVASubmixEffectDirectionalPanPreset::SetGain(float NewGain)
{
	FVASubmixEffectDirectionalPanSettings NewSettings = GetSettings();
	NewSettings.Gain = NewGain;
	SetSettings(NewSettings);
}
