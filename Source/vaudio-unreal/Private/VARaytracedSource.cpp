// Human-reviewed

#include "VARaytracedSource.h"
#include "VAWorld.h"

extern "C" {
#include "vaudio.h"
}

AVARaytracedSource::AVARaytracedSource()
{
	// Set defaults
	bAffectsGroupedReverb = true;
	bClampPosition = false;
}

void AVARaytracedSource::DeinitializeTypeSpecific()
{
	Playback.Stop();

	Super::DeinitializeTypeSpecific();
}

void AVARaytracedSource::TickTypeSpecific(float DeltaTime)
{
	Super::TickTypeSpecific(DeltaTime);

	Playback.RemoveFinished();
	UpdatePlayback();
	Playback.SetLocation(GetActorLocation());
}

void AVARaytracedSource::UpdatePlayback()
{
	// Set every tick, as Blueprints and C++ write these UPROPERTYs directly, and IsReverbOnly also follows the VAWorld's setting. Each setter returns early if the value is the same
	Playback.SetVolumeMultiplier(VolumeMultiplier);

	AVAWorld* audioWorld = GetAudioWorld();
	Playback.SetPitchMultiplier(PitchMultiplier * (audioWorld ? audioWorld->GetDopplerPitch(GetActorLocation(), Velocity) : 1.0f));

	if (audioWorld)
		Playback.SetDryOutputEnabled(!audioWorld->IsReverbOnly(bReverbOnly));

	ApplyResultsToPlayback(Playback);
}

void AVARaytracedSource::Stop()
{
	Playback.Stop();
}
