// AI-created

#include "VAEmitterHandle.h"
#include "VAEmitter.h"
#include "VAWorld.h"
#include "VAListener.h"
#include "VASourcePlayback.h"
#include "VALog.h"
#include "Misc/Guid.h"

// vaEmitterSetUserData() stashes the owning actor on the VAEmitter* itself, so these trampolines
// can resolve identity directly instead of needing a side registry.
static void VAOnRaytracingCompleteTrampoline(VAEmitter* emitter)
{
	if (AVAEmitter* owner = static_cast<AVAEmitter*>(vaEmitterGetUserData(emitter)))
		owner->QueueRaytracingComplete();
}

static void VAOnRaytracedByAnotherEmitterTrampoline(VAEmitter* source, VAEmitter* target)
{
	AVAEmitter* targetOwner = static_cast<AVAEmitter*>(vaEmitterGetUserData(target));

	// A one-shot, or a handle its actor already released
	if (!targetOwner)
		return;

	VALowPassFilter* filter = nullptr;

	if (vaEmitterGetTargetFilter(source, target, &filter) != VA_SUCCESS)
		return;

	// The shared listener handle's user data is always the current listener. Null means the source was released and is only waiting for the SDK to remove it
	AVAEmitter* sourceOwner = static_cast<AVAEmitter*>(vaEmitterGetUserData(source));

	if (!sourceOwner)
		return;

	if (sourceOwner->IsA<AVAListener>())
		targetOwner->QueueRaytracedByListener(filter->gainLF, filter->gainHF);
	else
		sourceOwner->QueueTargetRaytraced(targetOwner, filter->gainLF, filter->gainHF);
}

static void VAOnRemovedTrampoline(VAEmitter* emitter)
{
	if (AVAEmitter* owner = static_cast<AVAEmitter*>(vaEmitterGetUserData(emitter)))
	{
		owner->OnEmitterRemoved(emitter);
		return;
	}

	// The actor already released this handle while its removal was pending
	AVAWorld::OnOrphanedEmitterRemoved(emitter);
}

VAEmitter* VACreateEmitterHandle()
{
	VAEmitter* handle = vaEmitterCreate();

	vaEmitterSetLogCallback(handle, &VASdkEmitterLogCallback);
	vaEmitterSetLogErrorCallback(handle, &VASdkEmitterLogErrorCallback);
	vaEmitterSetOnRaytracingCompleteCallback(handle, &VAOnRaytracingCompleteTrampoline);
	vaEmitterSetOnRaytracedByAnotherEmitterCallback(handle, &VAOnRaytracedByAnotherEmitterTrampoline);
	vaEmitterSetOnRemovedCallback(handle, &VAOnRemovedTrampoline);

	return handle;
}

VAResult VADestroyEmitterHandle(VAEmitter* handle)
{
	vaEmitterSetUserData(handle, nullptr);
	return vaEmitterDestroy(handle);
}

int32 VARandomScatteringSeed()
{
#if UE_VERSION_OLDER_THAN(5, 0, 0)
	// 4.27 has no Rand32, and its Rand() is only 15 bits on MSVC
	return (int32)(FGuid::NewGuid().A & 0x7fffffff);
#else
	return (int32)(FMath::Rand32() & 0x7fffffff);
#endif
}

VALowPassFilter* VAGetListenerMuffling(VAEmitter* handle, const AVAWorld* world)
{
	if (!world || !handle)
		return nullptr;

	AVAListener* listener = world->GetCurrentListener();

	if (!listener || !listener->GetVAEmitter())
		return nullptr;

	VALowPassFilter* filter = nullptr;
	vaEmitterGetTargetFilter(listener->GetVAEmitter(), handle, &filter);
	return filter;
}

const VALowPassFilter* VAGetMufflingResult(VAEmitter* handle, const AVAWorld* world, const FVAHeldMuffling& held)
{
	const VALowPassFilter* heldFilter = held.bHasFilter ? &held.Filter : nullptr;

	if (held.bSuspended)
		return heldFilter;

	const VALowPassFilter* live = VAGetListenerMuffling(handle, world);
	return live ? live : heldFilter;
}

void VASuspendHandle(VAEmitter* handle, const AVAWorld* world, FVAHeldMuffling& held)
{
	vaEmitterSetSuspended(handle, true);

	if (held.bSuspended)
		return;

	// Null if it was resumed and suspended again before the listener raytraced it, so the muffling held from before is kept
	if (const VALowPassFilter* live = VAGetListenerMuffling(handle, world))
	{
		held.Filter = *live;
		held.bHasFilter = true;
	}

	held.bSuspended = true;

	AVAListener* listener = world ? world->GetCurrentListener() : nullptr;

	if (!listener || !listener->GetVAEmitter())
		return;

	VAResult result = vaEmitterRemoveTarget(listener->GetVAEmitter(), handle);

	if (result != VA_SUCCESS && result != VA_NOT_FOUND)
		VAReport(ELogVerbosity::Error, listener, VA_CALL_SITE_KEY(listener), TEXT("Failed to remove a suspended emitter from the listener's targets.") + VA_RESULT_SUFFIX(result));
}

void VAResumeHandle(VAEmitter* handle, const AVAWorld* world, FVAHeldMuffling& held, const FString& name)
{
	vaEmitterSetSuspended(handle, false);

	if (!held.bSuspended)
		return;

	held.bSuspended = false;

	AVAListener* listener = world ? world->GetCurrentListener() : nullptr;

	if (listener && listener->GetVAEmitter())
		listener->AddListenerTarget(handle, name);
}

VAResult VAAddEmitterTarget(VAEmitter* source, VAEmitter* target, const UObject* logContext, const FString& targetName, const TCHAR* sourceKind)
{
	VAResult result = vaEmitterAddTarget(source, target);

	switch (result)
	{
		case VA_SUCCESS:
		case VA_ALREADY_EXISTS:
			break;

		case VA_NOT_ADDED_TO_WORLD:
			VAReport(ELogVerbosity::Error, logContext, VA_CALL_SITE_KEY(logContext), FString::Printf(TEXT("Failed to add target '%s' as it has not been added to the same world as this %s."), *targetName, sourceKind));
			break;

		case VA_FEATURE_DISABLED:
			VAReport(ELogVerbosity::Error, logContext, VA_CALL_SITE_KEY(logContext), FString::Printf(TEXT("Failed to add target '%s' as this %s does not cast occlusion or permeation rays."), *targetName, sourceKind));
			break;

		default:
			VAReport(ELogVerbosity::Error, logContext, VA_CALL_SITE_KEY(logContext), FString::Printf(TEXT("Failed to add target '%s'."), *targetName) + VA_RESULT_SUFFIX(result));
			break;
	}

	return result;
}

void VAUpdateHeldMuffling(VAEmitter* handle, const AVAWorld* world, FVAHeldMuffling& held)
{
	if (held.bHasFilter && !held.bSuspended && VAGetListenerMuffling(handle, world))
		held.bHasFilter = false;
}

bool VAIsHandleOutsideBounds(VAEmitter* handle, const AVAWorld* world)
{
	return world && handle && world->IsOutsideBounds(VAVectorToFVector(vaEmitterGetPosition(handle)), vaEmitterGetClampPosition(handle));
}

// Casts reverb rays but has no reverb yet
static bool VAIsWaitingForReverb(VAEmitter* handle)
{
	return vaEmitterGetReverbEnabled(handle) && !vaEmitterGetReverb(handle);
}

// Its grouped reverb slot, and so its reverb send, isn't known until it casts its own reverb rays
static bool VAIsWaitingForOwnReverb(VAEmitter* handle)
{
	return vaEmitterGetAffectsGroupedReverb(handle) && VAIsWaitingForReverb(handle);
}

bool VAIsListenerReverbReady(const AVAWorld* world)
{
	AVAListener* listener = world ? world->GetCurrentListener() : nullptr;
	VAEmitter* handle = listener ? listener->GetVAEmitter() : nullptr;

	if (!handle)
		return false;

	// Nothing to wait for without a submix, and outside the bounds it isn't raytraced, so it would never get its reverb
	return !listener->ListenerReverbSubmix || !VAIsWaitingForReverb(handle) || VAIsHandleOutsideBounds(handle, world);
}

bool VAHasHandleResults(VAEmitter* handle, const AVAWorld* world, const FVAHeldMuffling& held)
{
	return VAGetMufflingResult(handle, world, held) && !VAIsWaitingForOwnReverb(handle);
}

bool VAIsHandleReadyToPlay(VAEmitter* handle, const AVAWorld* world, const FVAHeldMuffling& held, int32 groupedReverbIndex, bool useListenerReverb)
{
	if (!VAGetMufflingResult(handle, world, held))
		return false;

	// Outside the bounds it isn't raytraced, so it would never get its own reverb. It plays with no reverb until it's back inside
	if (VAIsHandleOutsideBounds(handle, world))
		return true;

	// Sent to the listener's ListenerReverbSubmix (see VAResolveReverbSend), so it waits for the listener's first reverb too
	return !VAIsWaitingForOwnReverb(handle) && !(useListenerReverb && groupedReverbIndex < 0 && !VAIsListenerReverbReady(world));
}

bool VAResolveReverbSend(VAEmitter* handle, const AVAWorld* world, int32 groupedReverbIndex, bool useListenerReverb, const UObject* logContext, USoundSubmix*& outSubmix, float& outSendLevel)
{
	outSubmix = nullptr;
	outSendLevel = 0.0f;

	// Not added to a world yet, or already removed
	if (!world || !handle)
		return false;

	VAWorld* vaWorld = world->GetVAWorld();
	AVAListener* listener = world->GetCurrentListener();

	// The listener ended play
	if (!vaWorld || !listener || !listener->GetVAEmitter())
		return false;

	// Not raytraced outside the bounds, so its grouped reverb would be stale and the listener's reverb isn't where it is
	if (VAIsHandleOutsideBounds(handle, world))
		return true;

	if (groupedReverbIndex >= 0)
	{
		int groupedReverbCount = vaWorldGetGroupedReverbCount(vaWorld);

		if (groupedReverbIndex >= groupedReverbCount)
		{
			VAReport(ELogVerbosity::Warning, logContext, VA_CALL_SITE_KEY(logContext), FString::Printf(TEXT("Has an invalid grouped reverb index: %d. There are only %d grouped reverb submixes available"), groupedReverbIndex, groupedReverbCount));
			return false;
		}

		// A grouped reverb index is only assigned once this emitter's own reverb rays have completed, so its grouped reverb is guaranteed to be available
		const VAReverb* Reverb = vaWorldGetGroupedReverb(vaWorld)[groupedReverbIndex];

		// False until this listener has relative gains. Applied by AVAWorld::OnReverbUpdated with VA_REVERB_GAIN_ON_OUTPUT
		float relativeGainLF = 0.0f;
		float relativeGainHF = 0.0f;

		if (!vaReverbGetRelativeGains(Reverb, listener->GetVAEmitter(), &relativeGainLF, &relativeGainHF))
			return false;

		// Null if the user assigned a null submix to World.groupedReverb[]. A warning is already logged in VAWorld.cpp
		outSubmix = world->GetGroupedSubmix(groupedReverbIndex);
		outSendLevel = VA_REVERB_GAIN_ON_OUTPUT ? 1.0f : relativeGainLF;
		return true;
	}

	if (useListenerReverb && listener->ListenerReverbSubmix)
	{
		outSubmix = listener->ListenerReverbSubmix;
		outSendLevel = 1.0f;
	}

	return true;
}

void VAApplyHandleResults(FVASourcePlayback& playback, VAEmitter* handle, const AVAWorld* world, const FVAHeldMuffling& held, int32 groupedReverbIndex, bool useListenerReverb, const UObject* logContext)
{
	// Null until the listener has raytraced the handle. The last result is kept
	if (const VALowPassFilter* lowPassFilter = VAGetMufflingResult(handle, world, held))
		playback.SetFilter(lowPassFilter->gainLF, lowPassFilter->gainHF, (world ? world : GetDefault<AVAWorld>())->ReferenceFrequencyHF);

	USoundSubmix* submix = nullptr;
	float sendLevel = 0.0f;

	// Set after the filter, as the send level is compensated by gainLF
	if (VAResolveReverbSend(handle, world, groupedReverbIndex, useListenerReverb, logContext, submix, sendLevel))
		playback.SetReverbSend(submix, sendLevel, groupedReverbIndex >= 0 ? VA_MAX_GROUPED_REVERB_SEND_LEVEL : 1.0f);

	// The send is pre distance attenuation, so the grouped reverb applies it to its output
	const float attenuation = playback.GetDistanceAttenuation();

	if (world && groupedReverbIndex >= 0 && playback.GetReverbSubmix() && playback.IsPlaying() && attenuation >= 0.0f)
		world->ReportGroupedReverbDistanceAttenuation(groupedReverbIndex, attenuation);
}
