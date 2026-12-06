// Human-reviewed

#include "VAListener.h"
#include "VAEngineCompat.h"
#include "VAWorld.h"
#include "VASource.h"
#include "VAReverbConversion.h"
#include "VASubmixSend.h"
#include "GameFramework/PlayerController.h"
#include "AudioMixerBlueprintLibrary.h"
#include "Engine/World.h"

extern "C" {
#include "vaudio.h"
}

#include "VAConstants.h"
#include "VALog.h"

AVAListener::AVAListener()
{
	// Listener defaults. Both are hidden in the Details panel
	bHasRelativeReverb = true;
	bAffectsGroupedReverb = false;
}

// Runs when this listener begins play, whether or not it's current. Properties are pushed by Activate instead
void AVAListener::InitializeTypeSpecific()
{
	if (ListenerReverbSubmix)
	{
		// Listeners that share a submix share its reverb effect, otherwise the submix would run one reverb per listener
		for (AVAListener* other : AudioWorld->GetListeners())
		{
			if (other->ListenerReverbSubmix == ListenerReverbSubmix && other->ListenerReverbPreset)
			{
				ListenerReverbPreset = other->ListenerReverbPreset;
				ListenerReverbTonePreset = other->ListenerReverbTonePreset;
				break;
			}
		}

		// Owned by the VAWorld, since it can outlive the listener that created it. Silent until the first reverb
		// TODO - why silent? Sounds shouldn't play until reverb rays have been cast
		if (!ListenerReverbPreset)
		{
			ListenerReverbPreset = VACreateSilentReverbPreset(AudioWorld);
			ListenerReverbTonePreset = NewObject<UVASubmixEffectReverbTonePreset>(AudioWorld);
			VAAddSubmixEffect(this, ListenerReverbSubmix, ListenerReverbPreset);
			VAAddSubmixEffect(this, ListenerReverbSubmix, ListenerReverbTonePreset);
		}

		if (ReverbRayCount == 0 || ReverbBounceCount == 0)
		{
			VA_WARN_NAMED(TEXT("Has a reverb submix assigned but does not cast reverb rays"));
		}
	}
}

bool AVAListener::AttachToWorld()
{
	InitializeTypeSpecific();
	return AudioWorld->RegisterListener(this);
}

void AVAListener::DetachFromWorld()
{
	AudioWorld->UnregisterListener(this);
}

void AVAListener::SetCurrent(bool value)
{
	// Bail if we're not in a world yet, e.g. set before BeginPlay
	if (!IsRegistered())
	{
		bCurrent = value;
		return;
	}

	if (value)
		AudioWorld->SetCurrentListener(this);
	else
		AudioWorld->ReleaseCurrentListener(this);
}

void AVAListener::MakeCurrent()
{
	SetCurrent(true);
}

bool AVAListener::Activate(VAEmitter* sharedHandle)
{
	bCurrent = true;

	if (sharedHandle)
	{
		AdoptEmitter(sharedHandle);
		UpdateVAEmitter();

		// Initialise the visualisation component now that we are in the world
		if (IsRegistered())
			InitializeVisualisations();

		return true;
	}

	CreateEmitter();

	// TODO - this just calls VAPushEmitterProperties(Emitter, *this);, shouldn't we do that when creating the emitter above? 
	UpdateVAEmitter();

	if (AudioWorld->AddEmitterToWorld(this))
		return true;

	DestroyUnaddedEmitter();
	bCurrent = false;
	return false;
}

void AVAListener::Deactivate()
{
	// A new listener is now current, so disable our visualisation component
	TeardownVisualisations();

	bCurrent = false;
	Emitter = nullptr;
}

void AVAListener::AddTarget(AVAEmitter* target)
{
	AddTarget(target->GetVAEmitter(), VAActorName(target));
}

void AVAListener::AddTarget(VAEmitter* target, const FString& name)
{
	if (!vaEmitterGetOcclusionEnabled(Emitter) && !vaEmitterGetPermeationEnabled(Emitter))
	{
		// Every emitter in the world is a target, so only say it once
		if (!warnedNoTargetRays)
		{
			VA_ERROR_NAMED(TEXT("Cannot determine how muffled other sounds are. Increase the occlusion or permeation ray counts and try again."));
			warnedNoTargetRays = true;
		}

		return;
	}

	VAResult result = vaEmitterAddTarget(Emitter, target);

	switch (result)
	{
		case VA_SUCCESS:
		case VA_ALREADY_EXISTS:
			break;

		case VA_NOT_ADDED_TO_WORLD:
			VA_ERROR_NAMED(TEXT("Failed to add target '%s' as it has not been added to the same world as this listener."), *name);
			break;

		case VA_FEATURE_DISABLED:
			VA_ERROR_NAMED(TEXT("Failed to add target '%s' as this listener does not cast occlusion or permeation rays."), *name);
			break;

		default:
			VA_ERROR_NAMED_RESULT(result, TEXT("Failed to add target '%s'."), *name);
			break;
	}
}

void AVAListener::DeinitializeTypeSpecific()
{
	if (ListenerReverbPreset)
	{
		bool shared = AudioWorld && AudioWorld->GetListeners().ContainsByPredicate([this](AVAListener* other) { return other != this && other->ListenerReverbPreset == ListenerReverbPreset; });

		// Remove the submix if all listeners have been removed
		if (!shared)
		{
			UAudioMixerBlueprintLibrary::RemoveSubmixEffect(this, ListenerReverbSubmix, ListenerReverbPreset);

			if (ListenerReverbTonePreset)
				UAudioMixerBlueprintLibrary::RemoveSubmixEffect(this, ListenerReverbSubmix, ListenerReverbTonePreset);
		}

		ListenerReverbPreset = nullptr;
		ListenerReverbTonePreset = nullptr;
	}

	Super::DeinitializeTypeSpecific();
}

void AVAListener::TickTypeSpecific(float DeltaTime)
{
	// Follow the first person player controller
	if (bAutoFollowCamera)
	{
		APlayerController* playerController = GetWorld()->GetFirstPlayerController();
		APlayerCameraManager* cameraManager = playerController ? playerController->PlayerCameraManager : nullptr;

		// GetCameraCacheTime() is 0 until the camera manager has run its first UpdateCamera().
		//  Before that, CamPos will always be (0, 0, 0), teleporting the listener to the world origin for one frame, causing filters to spike.
		if (cameraManager && cameraManager->GetCameraCacheTime() > 0.0f)
		{
			FVector CamPos = cameraManager->GetCameraLocation();
			FRotator CamRot = cameraManager->GetCameraRotation();
			vaEmitterSetPositionUnreal(Emitter, CamPos);
			SetActorLocationAndRotation(CamPos, CamRot);
		}
	}
}

void AVAListener::UpdateVAEmitter()
{
	Super::UpdateVAEmitter();

	vaEmitterSetOcclusionRayCount(Emitter, OcclusionRayCount);
	vaEmitterSetOcclusionBounceCount(Emitter, OcclusionBounceCount);
	vaEmitterSetMinimumOcclusionEnergy(Emitter, MinimumOcclusionEnergy);
	vaEmitterSetPermeationRayCount(Emitter, PermeationRayCount);
	vaEmitterSetPermeationBounceCount(Emitter, PermeationBounceCount);
	vaEmitterSetMinimumPermeationEnergy(Emitter, MinimumPermeationEnergy);
	vaEmitterSetRelativeReverbInnerThreshold(Emitter, RelativeReverbInnerThreshold);
	vaEmitterSetRelativeReverbOuterThreshold(Emitter, RelativeReverbOuterThreshold);
	vaEmitterSetTargetClusteringEnabled(Emitter, bTargetClusteringEnabled);
	vaEmitterSetTargetClusteringDistance(Emitter, FMath::Max(0.01f, TargetClusteringDistance));
}

void AVAListener::ApplyListenerReverb()
{
	if (!ListenerReverbPreset)
		return;

	VAReverb* reverb = vaEmitterGetReverb(Emitter);

	// Raytracing has not completed at least once yet
	if (!reverb)
		return;

	VASetReverbPresetSettings(ListenerReverbPreset, vaReverbToSubmixSettings(reverb));

	if (ListenerReverbTonePreset)
		ListenerReverbTonePreset->SetSettings(vaReverbToToneSettings(reverb));
}

#if WITH_EDITOR
void AVAListener::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Other properties are pushed by AVAEmitter while this listener is current
	if (VAMemberPropertyName(PropertyChangedEvent) == GET_MEMBER_NAME_CHECKED(AVAListener, bCurrent))
		SetCurrent(bCurrent);
}
#endif
