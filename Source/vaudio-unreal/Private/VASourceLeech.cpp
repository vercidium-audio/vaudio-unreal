// AI-created

#include "VASourceLeech.h"
#include "VAEngineCompat.h"
#include "VAEmitter.h"
#include "VAListener.h"
#include "VAWorld.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Components/BillboardComponent.h"
#include "Engine/World.h"

extern "C" {
#include "vaudio.h"
}

#include "VAEditorSprite.h"
#include "VALog.h"

AVASourceLeech::AVASourceLeech()
{
	PrimaryActorTick.bCanEverTick = true;

	SourceRootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SourceRootComponent);

#if WITH_EDITORONLY_DATA
	if (UBillboardComponent* sprite = CreateEditorOnlyDefaultSubobject<UBillboardComponent>(TEXT("Sprite")))
	{
		sprite->SetupAttachment(SourceRootComponent);
		VASetEditorSprite(sprite, GetClass());
	}
#endif
}

void AVASourceLeech::BeginPlay()
{
	Super::BeginPlay();

	// Disable the actor if validation fails
	if (SourceSounds.Num() == 0)
	{
		VA_WARN_NAMED(TEXT("Has no SourceSounds and will not play sound%s"), VANeverDestroyedSuffix(bAutoDestroy));
		SetActorTickEnabled(false);
		return;
	}

	for (int32 i = 0; i < SourceSounds.Num(); i++)
	{
		USoundBase* sound = SourceSounds[i];

		if (!sound)
		{
			VA_WARN_NAMED(TEXT("Will not play as it has a null sound assigned to index %d%s"), i, VANeverDestroyedSuffix(bAutoDestroy));
			SetActorTickEnabled(false);
			return;
		}

		if (!sound->IsPlayWhenSilent())
			VA_WARN_NAMED(TEXT("SourceSound '%s' must have Virtualization Mode set to 'Play When Silent', else it may not play correctly when fully muffled"), *sound->GetName());

		if (!sound->AttenuationSettings)
			VA_WARN_NAMED(TEXT("SourceSound '%s' has no Sound Attenuation - it will not fall off with distance"), *sound->GetName());
	}

	// The emitter is resolved in Tick, since this actor may be attached to it after spawning
	bValidConfig = true;
	bPlayPending = bAutoPlay;
}

void AVASourceLeech::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	Playback.Stop();
}

AVAEmitter* AVASourceLeech::GetLeechedEmitter() const
{
	if (AVAEmitter* parent = Cast<AVAEmitter>(GetAttachParentActor()))
		return parent;

	return IsValid(Emitter) ? Emitter : nullptr;
}

bool AVASourceLeech::IsReadyToPlay() const
{
	AVAEmitter* emitter = GetLeechedEmitter();

	// A listener is never ready to play
	return emitter && emitter->IsReadyToPlay();
}

void AVASourceLeech::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	Playback.RemoveFinished();

	if (bAutoDestroy && bPlayAttempted && !Playback.HasSound())
	{
		Destroy();
		return;
	}

	AVAEmitter* emitter = GetLeechedEmitter();

	// Keeps the last filter and send while there's no emitter, e.g. after it was destroyed
	if (!emitter)
	{
		UpdateMultipliers();

		if (!bWarnedNoEmitter)
		{
			bWarnedNoEmitter = true;
			VA_WARN_NAMED(TEXT("Is not attached to an AVAEmitter and has no Emitter assigned, so it will not play%s"), VANeverDestroyedSuffix(bAutoDestroy && !bPlayAttempted));
		}

		return;
	}

	// A listener never raytraces itself, so it has no muffling for a leech to read
	if (emitter->IsA<AVAListener>())
	{
		VA_WARN_NAMED(TEXT("Leeches the listener '%s', which has no muffling result, so it will not play. Use a VASourceRelative instead%s"), *VAActorName(emitter), VANeverDestroyedSuffix(bAutoDestroy && !bPlayAttempted));
		SetActorTickEnabled(false);
		return;
	}

	bWarnedNoEmitter = false;

	UpdatePlayback(emitter);

	if (VAApplyBoundsRules(Playback, emitter->IsSilencedByBounds(), IsLooping(), bPlayPending, bPlayAttempted))
		return;

	// Waits for the emitter's reverb results too, so the sound never starts without reverb
	if (bPlayPending && emitter->IsReadyToPlay())
		Play(PendingStartTime);
}

void AVASourceLeech::UpdateMultipliers()
{
	Playback.SetVolumeMultiplier(VolumeMultiplier);

	// Found every tick, as the VAWorld may begin play after this actor
	AVAWorld* audioWorld = AVAWorld::Find(this);
	Playback.SetPitchMultiplier(PitchMultiplier * (audioWorld ? audioWorld->GetDopplerPitch(GetActorLocation(), Velocity) : 1.0f));

	if (audioWorld)
		Playback.SetDryOutputEnabled(!audioWorld->IsReverbOnly(bReverbOnly));
}

void AVASourceLeech::UpdatePlayback(AVAEmitter* emitter)
{
	UpdateMultipliers();
	emitter->ApplyResultsToPlayback(Playback);
}

bool AVASourceLeech::Play(float StartTime)
{
	if (!bValidConfig)
		return false;

	AVAEmitter* emitter = GetLeechedEmitter();

	if (VAApplyBoundsRulesOnPlay(this, Playback, emitter && emitter->IsSilencedByBounds(), IsLooping(), bPlayPending, bPlayAttempted))
		return false;

	// Waits for the emitter's muffling and reverb results, so the sound never starts unmuffled or without reverb. Tick plays it once ready, like VASourceRelative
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
	UpdatePlayback(emitter);

	// Raytracing doesn't need the sound, so having no audio device (e.g. -nosound) isn't worth a warning
	if (!GetWorld()->GetAudioDeviceRaw())
	{
		VA_LOG_NAMED(TEXT("No audio device, so the source is not heard"));
		return false;
	}

	USoundBase* chosenSound = SourceSounds[FMath::RandHelper(SourceSounds.Num())];

	// Don't set the location (yet), so sounds that start out of range are still created, so that we can hear their reverb when we move closer
	FAudioDevice::FCreateComponentParams Params(GetWorld(), this);

	UAudioComponent* component = FAudioDevice::CreateComponent(chosenSound, Params);

	if (!component)
	{
		VA_WARN_NAMED(TEXT("Play failed. Check if this actor was correctly spawned, or if the Unreal World allows audio playback"));
		return false;
	}

	component->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	component->bAllowSpatialization = true;

	Playback.Play(component, StartTime);
	return true;
}

void AVASourceLeech::Stop()
{
	VACancelPendingPlay(bPlayPending, bPlayAttempted);
	PendingStartTime = 0.0f;
	Playback.Stop();
}

void AVASourceLeech::OnAudioWorldEnded()
{
	VAStopForWorldEnd(Playback, bPlayPending, bPlayAttempted, PendingStartTime);
}

bool AVASourceLeech::IsLooping() const
{
	for (USoundBase* sound : SourceSounds)
		if (sound && sound->IsLooping())
			return true;

	return false;
}
