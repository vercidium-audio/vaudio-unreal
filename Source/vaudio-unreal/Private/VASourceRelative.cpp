// Human-created

#include "VASourceRelative.h"
#include "VAEmitterHandle.h"
#include "VAEngineCompat.h"
#include "VAListener.h"
#include "VAWorld.h"

#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"

#include "VALog.h"

AVASourceRelative::AVASourceRelative()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AVASourceRelative::BeginPlay()
{
	Super::BeginPlay();

	if (SourceSounds.Num() == 0)
	{
		VA_WARN_NAMED(TEXT("Cannot play as it has no SourceSounds%s"), VANeverDestroyedSuffix(bAutoDestroy));
		SetActorTickEnabled(false);
		return;
	}

	for (int32 i = 0; i < SourceSounds.Num(); i++)
	{
		if (!SourceSounds[i])
		{
			VA_WARN_NAMED(TEXT("Cannot play as it has a null sound assigned to index %d of SourceSounds%s"), i, VANeverDestroyedSuffix(bAutoDestroy));
			SetActorTickEnabled(false);
			return;
		}
	}

	bValidConfig = true;
	bPlayPending = bAutoPlay;
}

void AVASourceRelative::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
	Playback.Stop();
}

void AVASourceRelative::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	Playback.RemoveFinished();

	if (bAutoDestroy && bPlayAttempted && !Playback.HasSound())
	{
		Destroy();
		return;
	}

	UpdatePlayback();

	if (bPlayPending && IsReadyToPlay())
		Play(PendingStartTime);
}

bool AVASourceRelative::IsReadyToPlay() const
{
	return VAIsListenerReverbReady(AVAWorld::Find(this));
}

bool AVASourceRelative::Play(float StartTime)
{
	if (!bValidConfig)
		return false;

	// Must wait for the listener's reverb rays
	if (!IsReadyToPlay())
	{
		bPlayPending = true;
		PendingStartTime = StartTime;
		return true;
	}

	bPlayPending = false;
	PendingStartTime = 0.0f;
	bPlayAttempted = true;

	// Play() may be called before this tick's update
	UpdatePlayback();

	// No audio device (e.g. -nosound)
	if (!GetWorld()->GetAudioDeviceRaw())
	{
		VA_LOG_NAMED(TEXT("No audio device, so the source is not heard"));
		return false;
	}

	USoundBase* chosenSound = SourceSounds[FMath::RandHelper(SourceSounds.Num())];

	// CreateSound2D() builds the component without starting playback
	UAudioComponent* component = UGameplayStatics::CreateSound2D(GetWorld(), chosenSound, 1.0f, 1.0f, 0.0f, nullptr, false, true);

	if (!component)
	{
		VA_WARN_NAMED(TEXT("Failed to play the sound. Check if this actor was correctly spawned, or if the Unreal World allows audio playback"));
		return false;
	}

	Playback.Play(component, StartTime);
	return true;
}

void AVASourceRelative::Stop()
{
	VACancelPendingPlay(bPlayPending, bPlayAttempted);
	PendingStartTime = 0.0f;
	Playback.Stop();
}

void AVASourceRelative::OnAudioWorldEnded()
{
	VAStopForWorldEnd(Playback, bPlayPending, bPlayAttempted, PendingStartTime);
}

void AVASourceRelative::UpdatePlayback()
{
	Playback.SetVolumeMultiplier(VolumeMultiplier);
	Playback.SetPitchMultiplier(PitchMultiplier);

	// Found every tick, as the VAWorld may begin play after this actor. It's only a subsystem lookup, and a cached pointer could outlive its VAWorld
	AVAWorld* audioWorld = AVAWorld::Find(this);

	// Silence dry path if reverbOnly is enabled
	if (audioWorld)
		Playback.SetDryOutputEnabled(!audioWorld->IsReverbOnly(bReverbOnly));

	ApplyListenerReverbSend(Playback, audioWorld, this, WarnedListener);
}

void AVASourceRelative::ApplyListenerReverbSend(FVASourcePlayback& playback, const AVAWorld* audioWorld, const UObject* reporter, TWeakObjectPtr<AVAListener>& warnedListener, float sendLevel)
{
	AVAListener* listener = audioWorld ? audioWorld->GetCurrentListener() : nullptr;

	// Keep the current send while there's no current listener, e.g. while the listener is switching
	if (!listener)
		return;

	if (!listener->ListenerReverbSubmix && warnedListener.Get() != listener)
	{
		warnedListener = listener;
		VAReport(ELogVerbosity::Warning, reporter, VA_CALL_SITE_KEY(reporter), FString::Printf(TEXT("Will have no reverb as the listener '%s' has no ListenerReverbSubmix"), *VAActorName(listener)));
	}

	USoundSubmix* submix = listener->ListenerReverbSubmix;
	playback.SetReverbSend(submix, submix ? sendLevel : 0.0f);
}
