// AI-created

#include "VASourceAmbient.h"
#include "VASourceRelative.h"
#include "VAEmitterHandle.h"
#include "VAWorld.h"
#include "VAListener.h"
#include "VALog.h"
#include "VAConstants.h"

#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Sound/SoundBase.h"

extern "C" {
#include "vaudio.h"
}

// Returns false while the listener's ambient rays haven't been raytraced yet. A listener without ambient rays has no ambient filter, so the sound plays unmuffled
static bool GetAmbientGains(VAEmitter* vaListener, float& gainLF, float& gainHF)
{
	gainLF = 1.0f;
	gainHF = 1.0f;

	if (!vaEmitterGetAmbientOcclusionEnabled(vaListener) && !vaEmitterGetAmbientPermeationEnabled(vaListener))
		return true;

	VALowPassFilter* ambientFilter = vaEmitterGetAmbientFilter(vaListener);

	if (!ambientFilter)
		return false;

	gainLF = ambientFilter->gainLF;
	gainHF = ambientFilter->gainHF;
	return true;
}

AVASourceAmbient::AVASourceAmbient()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AVASourceAmbient::BeginPlay()
{
	Super::BeginPlay();

	if (!SourceSound)
	{
		VA_WARN_NAMED(TEXT("Will not play as it does not have a sound file assigned"));
		SetActorTickEnabled(false);
		return;
	}

	// Warnings
	if (!SourceSound->IsPlayWhenSilent())
	{
		VA_WARN_NAMED(TEXT("SourceSound '%s' must have Virtualization Mode set to 'Play When Silent', else it may stop playing when fully muffled"), *SourceSound->GetName());
	}

	if (ReverbSend == EVAAmbientReverbSend::Custom && !CustomReverbSubmix)
	{
		VA_WARN_NAMED(TEXT("Will have no reverb as ReverbSend is Custom but CustomReverbSubmix is not set"));
	}

	bSourcePendingSpawn = true;
}

void AVASourceAmbient::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	Playback.Stop();
}

void AVASourceAmbient::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	Playback.RemoveFinished();
	Playback.SetVolumeMultiplier(VolumeMultiplier);
	Playback.SetPitchMultiplier(PitchMultiplier);

	// Found every tick, as the VAWorld may begin play after this actor
	AVAWorld* audioWorld = AVAWorld::Find(this);
	if (audioWorld)
		Playback.SetDryOutputEnabled(!audioWorld->IsReverbOnly(bReverbOnly));

	AVAListener* listener = audioWorld ? audioWorld->GetCurrentListener() : nullptr;

	// The listener may not have begun play yet
	if (!listener || !listener->GetVAEmitter())
		return;

	VAEmitter* vaListener = listener->GetVAEmitter();

	if (!checkedListenerRays)
	{
		checkedListenerRays = true;

		if (!vaEmitterGetAmbientOcclusionEnabled(vaListener) && !vaEmitterGetAmbientPermeationEnabled(vaListener))
			VA_WARN_NAMED(TEXT("Will not be muffled as the listener does not cast ambient occlusion or ambient permeation rays"));
	}

	float gainLF, gainHF;

	// Raytracing has not completed yet - don't play the sound
	if (!GetAmbientGains(vaListener, gainLF, gainHF))
		return;

	Playback.SetFilter(gainLF, gainHF, audioWorld->ReferenceFrequencyHF);

	// The send is tapped after the source's volume (gainLF) but before its low pass, so a send level of 1 gives the reverb the sound at the dry path's volume, unmuffled in HF
	switch (ReverbSend)
	{
		case EVAAmbientReverbSend::ListenerReverbSubmix:
			AVASourceRelative::ApplyListenerReverbSend(Playback, audioWorld, this, WarnedListener);
			break;
		case EVAAmbientReverbSend::Custom:
			Playback.SetReverbSend(CustomReverbSubmix, CustomReverbSubmix ? 1.0f : 0.0f);
			break;
		default:
			Playback.SetReverbSend(nullptr, 0.0f);
			break;
	}

	if (bSourcePendingSpawn && IsReadyToPlay())
		TrySpawnSourceSound();
}

void AVASourceAmbient::OnAudioWorldEnded()
{
	if (Playback.HasLoopingSound())
		bSourcePendingSpawn = true;

	Playback.Stop();
}

bool AVASourceAmbient::IsReadyToPlay() const
{
	AVAWorld* audioWorld = AVAWorld::Find(this);
	AVAListener* listener = audioWorld ? audioWorld->GetCurrentListener() : nullptr;
	VAEmitter* vaListener = listener ? listener->GetVAEmitter() : nullptr;

	float gainLF, gainHF;

	if (!vaListener || !GetAmbientGains(vaListener, gainLF, gainHF))
		return false;

	// Waits for the listener's reverb, so the sound never plays through the submix's default reverb
	return ReverbSend != EVAAmbientReverbSend::ListenerReverbSubmix || VAIsListenerReverbReady(audioWorld);
}

void AVASourceAmbient::TrySpawnSourceSound()
{
	bSourcePendingSpawn = false;

	// Having no audio device (e.g. -nosound) isn't worth a warning
	if (!GetWorld()->GetAudioDeviceRaw())
	{
		VA_LOG_NAMED(TEXT("No audio device, so the source is not heard"));
		return;
	}

	// CreateSound2D() builds the component without starting playback, so we can configure the low pass filter before playing any sound
	UAudioComponent* component = UGameplayStatics::CreateSound2D(GetWorld(), SourceSound, 1.0f, 1.0f, 0.0f, nullptr, false, true);

	if (component)
	{
		Playback.Play(component);
	}
	else
	{
		VA_WARN_NAMED(TEXT("Play failed. Check if this actor was correctly spawned, or if the Unreal World allows audio playback"));
	}
}
