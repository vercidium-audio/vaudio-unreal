// Human-reviewed

#include "VASubmixSend.h"
#include "ActiveSound.h"
#include "Audio.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundSubmix.h"
#include "AudioMixerDevice.h"
#include "AudioMixerBlueprintLibrary.h"
#include "AudioThread.h"
#include "Engine/World.h"
#include "VAEngineCompat.h"

// Runs some code on the audio thread against the sound that's currently playing for this component
static void VASendToActiveSounds(FAudioDevice* AudioDevice, uint64 AudioComponentID, TFunction<void(FActiveSound&)> Command)
{
#if UE_VERSION_OLDER_THAN(5, 0, 0)
	FAudioThread::RunCommandOnAudioThread([AudioDevice, AudioComponentID, Command = MoveTemp(Command)]()
	{
		if (FActiveSound* ActiveSound = AudioDevice->FindActiveSound(AudioComponentID))
			Command(*ActiveSound);
	});
#else
	AudioDevice->SendCommandToActiveSounds(AudioComponentID, MoveTemp(Command));
#endif
}

// The distance attenuation the mixer applies to the sound's dry path, or -1 before its wave instances are created in the audio device's next update. Audio thread only
static float VAGetDistanceAttenuation(const FActiveSound& ActiveSound)
{
	float attenuation = -1.0f;

	for (const TPair<UPTRINT, FWaveInstance*>& pair : ActiveSound.GetWaveInstances())
	{
		if (!pair.Value)
			continue;

#if UE_VERSION_OLDER_THAN(5, 0, 0)
		attenuation = FMath::Max(attenuation, pair.Value->GetDistanceAttenuation());
#else
		attenuation = FMath::Max(attenuation, pair.Value->GetDistanceAndOcclusionAttenuation());
#endif
	}

	return attenuation;
}

void VASetReverbSend(UAudioComponent* Component, USoundSubmix* Submix, float SendLevel, const FVAMeasuredAttenuation& MeasuredAttenuation)
{
	// Sound not played yet - still waiting for raytracing to complete
	if (!Component)
		return;

	FAudioDevice* AudioDevice = Component->GetAudioDevice();

	if (!AudioDevice)
		return;

	FSoundSubmixSendInfo SubmixSendInfo;
	SubmixSendInfo.SoundSubmix = Submix;
	SubmixSendInfo.SendLevel = SendLevel;
	SubmixSendInfo.SendLevelControlMethod = ESendLevelControlMethod::Manual;
	SubmixSendInfo.SendStage = ESubmixSendStage::PreDistanceAttenuation;

#if !UE_VERSION_OLDER_THAN(5, 0, 0)
	// The level is capped in VACompensateReverbSendLevel
	SubmixSendInfo.DisableManualSendClamp = true;
#endif

	// Sources push their send every tick, so the measured attenuation follows the sound as it changes
	VASendToActiveSounds(AudioDevice, Component->GetAudioComponentID(), [SubmixSendInfo, MeasuredAttenuation](FActiveSound& ActiveSound)
	{
		ActiveSound.SetSubmixSend(SubmixSendInfo);

		if (!MeasuredAttenuation)
			return;

		const float attenuation = VAGetDistanceAttenuation(ActiveSound);

		if (attenuation >= 0.0f)
			MeasuredAttenuation->store(attenuation);
	});
}

void VASetDryOutputEnabled(UAudioComponent* Component, bool bEnabled)
{
	FAudioDevice* AudioDevice = Component->GetAudioDevice();

	// Audio is turned off, or the sound has already stopped
	if (!AudioDevice)
		return;

	VASendToActiveSounds(AudioDevice, Component->GetAudioComponentID(), [bEnabled](FActiveSound& ActiveSound)
	{
		ActiveSound.bHasActiveMainSubmixOutputOverride = true;
		ActiveSound.bEnableMainSubmixOutputOverride = bEnabled;
	});
}

// Wait for the audio thread to catch up on everything we've asked it to do
static void VAFlushAudioCommands()
{
	FAudioCommandFence Fence;
	Fence.BeginFence();
	Fence.Wait();
}

void VAAddSubmixEffect(const UObject* WorldContext, USoundSubmix* Submix, USoundEffectSubmixPreset* Preset)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	Audio::FMixerDevice* MixerDevice = World ? static_cast<Audio::FMixerDevice*>(World->GetAudioDeviceRaw()) : nullptr;

	// Unreal might still be setting this submix up in the background, so let it finish first
	if (MixerDevice && Submix)
	{
		VAFlushAudioCommands();

		// Only set it up ourselves if Unreal hasn't, because doing it twice wipes any effects already on it
		if (!MixerDevice->GetSubmixInstance(Submix).IsValid())
		{
			MixerDevice->RegisterSoundSubmix(Submix, true);
			VAFlushAudioCommands();
		}
	}

	// Submix is ready, now add the effect
	UAudioMixerBlueprintLibrary::AddSubmixEffect(WorldContext, Submix, Preset);
}
