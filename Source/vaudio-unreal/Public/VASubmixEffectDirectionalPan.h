// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include "Sound/SoundEffectSubmix.h"
#include "VAAudioFilters.h"
#include "VASubmixEffectDirectionalPan.generated.h"

// Settings for FVASubmixEffectDirectionalPan, pushed once per raytracing pass from AVAWorld::OnReverbUpdated()
USTRUCT(BlueprintType)
struct FVASubmixEffectDirectionalPanSettings
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SubmixEffect|Preset", meta = (ClampMin = "-1.0", ClampMax = "1.0"))
	float Pan = 0.0f;

	// The output level. Changes are ramped over one audio block
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SubmixEffect|Preset", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float GainLF = 1.0f;

	// The level at HFReference, through a one-pole low pass. Above GainLF is treated as GainLF, so there's no low pass
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SubmixEffect|Preset", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float GainHF = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SubmixEffect|Preset", meta = (ClampMin = "20.0", ClampMax = "20000.0"))
	float HFReference = 5000.0f;

	// Multiplies the output level: the average distance attenuation of the sounds sending to this submix, as their sends are pre distance attenuation
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SubmixEffect|Preset", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DistanceGain = 1.0f;
};

class FVASubmixEffectDirectionalPan : public FSoundEffectSubmix
{
public:
	VAUDIOUNREAL_API FVASubmixEffectDirectionalPan();

	// Called on an audio effect at initialization on main thread before audio processing begins.
	VAUDIOUNREAL_API virtual void Init(const FSoundEffectSubmixInitData& InitData) override;

	// Process the input block of audio. Called on audio thread.
	VAUDIOUNREAL_API virtual void OnProcessAudio(const FSoundEffectSubmixInputData& InData, FSoundEffectSubmixOutputData& OutData) override;

	// Called when an audio effect preset is changed.
	VAUDIOUNREAL_API virtual void OnPresetChanged() override;

private:
	Audio::TParams<FVASubmixEffectDirectionalPanSettings> PendingSettings;

	float SampleRate = 48000.0f;

	// Audio-thread copy of the current pan value, updated from PendingSettings at the start of
	// OnProcessAudio().
	float RenderThreadPan = 0.0f;

	// The level at the end of the last block, and the one the next block ramps to
	float RenderThreadGain = 1.0f;
	float TargetGain = 1.0f;

	FVAOnePoleLowPass LowPass;
};

UCLASS(ClassGroup = AudioSourceEffect, meta = (BlueprintSpawnableComponent), MinimalAPI)
class UVASubmixEffectDirectionalPanPreset : public USoundEffectSubmixPreset
{
	GENERATED_BODY()

public:
	EFFECT_PRESET_METHODS(VASubmixEffectDirectionalPan)

	UFUNCTION(BlueprintCallable, Category = "Audio|Effects")
	VAUDIOUNREAL_API void SetSettings(const FVASubmixEffectDirectionalPanSettings& InSettings);

	// Convenience wrapper around SetSettings() for the common case of just updating Pan
	VAUDIOUNREAL_API void SetPan(float NewPan);

	// Convenience wrapper around SetSettings() for updating gains
	VAUDIOUNREAL_API void SetGains(float NewGainLF, float NewGainHF, float NewHFReference);

	// Convenience wrapper around SetSettings() for updating DistanceGain
	VAUDIOUNREAL_API void SetDistanceGain(float NewDistanceGain);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = SubmixEffectPreset, meta = (ShowOnlyInnerProperties))
	FVASubmixEffectDirectionalPanSettings Settings;
};
