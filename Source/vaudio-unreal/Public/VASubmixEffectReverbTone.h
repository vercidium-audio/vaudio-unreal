// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include "Sound/SoundEffectSubmix.h"
#include "VAAudioFilters.h"
#include "VASubmixEffectReverbTone.generated.h"

// Settings for FVASubmixEffectReverbTone, from vaReverbToToneSettings(). Pushed once per raytracing pass, by AVAListener::ApplyListenerReverb() and AVAWorld::OnReverbUpdated()
USTRUCT(BlueprintType)
struct FVASubmixEffectReverbToneSettings
{
	GENERATED_USTRUCT_BODY()

	// The level at HFReference, through a one-pole low pass. 1 is no low pass
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SubmixEffect|Preset", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float GainHF = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SubmixEffect|Preset", meta = (ClampMin = "20.0", ClampMax = "20000.0"))
	float HFReference = 4000.0f;

	// The level below LFReference, in decibels, through a low shelf. 0 is no shelf
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SubmixEffect|Preset", meta = (ClampMin = "-36.0", ClampMax = "12.0"))
	float LowShelfGain = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SubmixEffect|Preset", meta = (ClampMin = "20.0", ClampMax = "1000.0"))
	float LFReference = 300.0f;
};

// Shapes a reverb submix's output after UE's plate reverb, which has no frequency controls of its own: a one-pole low pass for the reverb's HF and a low shelf for its LF, at the world's reference frequencies
class FVASubmixEffectReverbTone : public FSoundEffectSubmix
{
public:
	VAUDIOUNREAL_API virtual void Init(const FSoundEffectSubmixInitData& InitData) override;
	VAUDIOUNREAL_API virtual void OnProcessAudio(const FSoundEffectSubmixInputData& InData, FSoundEffectSubmixOutputData& OutData) override;
	VAUDIOUNREAL_API virtual void OnPresetChanged() override;

private:
	Audio::TParams<FVASubmixEffectReverbToneSettings> PendingSettings;

	float SampleRate = 48000.0f;

	FVAOnePoleLowPass LowPass;
	FVALowShelf LowShelf;
};

UCLASS(ClassGroup = AudioSourceEffect, meta = (BlueprintSpawnableComponent), MinimalAPI)
class UVASubmixEffectReverbTonePreset : public USoundEffectSubmixPreset
{
	GENERATED_BODY()

public:
	EFFECT_PRESET_METHODS(VASubmixEffectReverbTone)

	// Also writes Settings, which the preset copies when its first effect instance is created (e.g. once the submix is registered), so a late instance doesn't start from stale settings
	UFUNCTION(BlueprintCallable, Category = "Audio|Effects")
	VAUDIOUNREAL_API void SetSettings(const FVASubmixEffectReverbToneSettings& InSettings);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = SubmixEffectPreset, meta = (ShowOnlyInnerProperties))
	FVASubmixEffectReverbToneSettings Settings;
};
