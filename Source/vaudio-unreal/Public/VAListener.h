// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include "VAEmitter.h"
#include "SubmixEffects/AudioMixerSubmixEffectReverb.h"
#include "Sound/SoundSubmix.h"
#include "VASubmixEffectReverbTone.h"
#include "VAListener.generated.h"

UCLASS(DisplayName = "VAListener")
class VAUDIOUNREAL_API AVAListener : public AVAEmitter
{
	GENERATED_BODY()

public:
	AVAListener();

protected:
	virtual void InitializeTypeSpecific() override;
	virtual void DeinitializeTypeSpecific() override;
	virtual void TickTypeSpecific(float DeltaTime) override;
	virtual void UpdateVAEmitter() override;
	virtual bool AttachToWorld() override;
	virtual void DetachFromWorld() override;

public:
	// Every listener in a world shares one SDK emitter, which is controlled by the current listener. Only one listener is current at a time. A listener that begins play with this enabled takes over from the current one
	UPROPERTY(EditAnywhere, BlueprintGetter = IsCurrent, BlueprintSetter = SetCurrent, Category = "Vercidium Audio|Listener")
	bool bCurrent = false;

	UFUNCTION(BlueprintGetter)
	bool IsCurrent() const { return bCurrent; }

	// Disabling current hands the shared emitter to another listener. The only listener in a world stays current
	UFUNCTION(BlueprintSetter)
	void SetCurrent(bool value);

	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio|Listener")
	void MakeCurrent();

	// Called by AVAWorld. Takes over the shared handle from the previous listener, or creates it if this is the first listener in the world. Targets stay connected to the handle
	bool Activate(VAEmitter* sharedHandle);
	void Deactivate();

	// Automatically move this emitter (and the VA listener position) to the first player controller's camera every frame
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Listener")
	bool bAutoFollowCamera = true;

	// --- Reverb ---

	// This submix applies reverb to sounds created by this listener. Its reverb is silent until the listener's first reverb, rather than the engine's default reverb, so VASourceRelative and PlaySoundRelative wait for that reverb before playing
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (DisplayPriority = "0"))
	USoundSubmix* ListenerReverbSubmix = nullptr;

	// The lower bound of the relative reverb blend range. This affects the directional reverb that is heard by this listener
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayAfter = "bUseListenerReverb"))
	float RelativeReverbInnerThreshold = 0.6f;

	// The upper bound of the relative reverb blend range. This affects the directional reverb that is heard by this listener
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayAfter = "RelativeReverbInnerThreshold"))
	float RelativeReverbOuterThreshold = 0.8f;

	// --- Muffling ---

	// Number of occlusion rays cast
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0"))
	int32 OcclusionRayCount = 0;

	// Maximum number of bounces per occlusion ray
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0"))
	int32 OcclusionBounceCount = 0;

	// Low-frequency energy threshold below which occlusion rays stop bouncing to prevent unnecessary traversal
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.01"))
	float MinimumOcclusionEnergy = 0.01f;

	// Number of permeation rays cast
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0"))
	int32 PermeationRayCount = 0;

	// Number of bounces per permeation ray
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0"))
	int32 PermeationBounceCount = 0;

	// Energy threshold below which permeation rays are cancelled to prevent unnecessary traversal
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.01"))
	float MinimumPermeationEnergy = 0.01f;

	// --- Clustering ---

	// Whether this listener groups nearby emitters into clusters, and casts occlusion and permeation rays towards each cluster's emitters in round robin. Emitters in a cluster get the same muffling
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Clustering")
	bool bTargetClusteringEnabled = false;

	// The maximum distance (in world units) between two emitters for them to be in the same target cluster. The default is 500 (5 m)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Clustering", meta = (ClampMin = "0.01", EditCondition = "bTargetClusteringEnabled"))
	float TargetClusteringDistance = 500.0f;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

public:
	// Called by AVAWorld for every non-listener emitter, so this listener calculates how muffled it is
	void AddTarget(AVAEmitter* target);

	// For a handle with no actor. name is only used in errors
	void AddTarget(VAEmitter* target, const FString& name);

	// Called by AVAWorld from the SDK's OnReverbUpdated callback while this listener is current
	void ApplyListenerReverb();

	// The reverb effect on ListenerReverbSubmix, shared by every listener in the world with the same submix. Null if there's no submix or this listener hasn't begun play
	USubmixEffectReverbPreset* GetListenerReverbPreset() const { return ListenerReverbPreset; }

	// The tone effect after ListenerReverbPreset on the same submix, shared the same way
	UVASubmixEffectReverbTonePreset* GetListenerReverbTonePreset() const { return ListenerReverbTonePreset; }

private:
	UPROPERTY(Transient)
	USubmixEffectReverbPreset* ListenerReverbPreset = nullptr;

	UPROPERTY(Transient)
	UVASubmixEffectReverbTonePreset* ListenerReverbTonePreset = nullptr;

	bool warnedNoTargetRays = false;
};
