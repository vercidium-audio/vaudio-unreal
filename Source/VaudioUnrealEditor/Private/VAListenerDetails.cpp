// Human-reviewed

#include "VAListenerDetails.h"
#include "DetailLayoutBuilder.h"
#include "VAListener.h"

TSharedRef<IDetailCustomization> FVAListenerDetails::MakeInstance()
{
	return MakeShareable(new FVAListenerDetails);
}

void FVAListenerDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	// Hide VAListener properties that the user should not be able to customise
	const TArray<FName> hidden =
	{
		GET_MEMBER_NAME_CHECKED(AVAEmitter, bClusteringEnabled),
		GET_MEMBER_NAME_CHECKED(AVAEmitter, ClusteringDistance),
		GET_MEMBER_NAME_CHECKED(AVAEmitter, bHasRelativeReverb),
		GET_MEMBER_NAME_CHECKED(AVAEmitter, bAffectsGroupedReverb),
		GET_MEMBER_NAME_CHECKED(AVAEmitter, bKeepReverbTailAlive),
		GET_MEMBER_NAME_CHECKED(AVAEmitter, OcclusionEnergyCap),
		GET_MEMBER_NAME_CHECKED(AVAEmitter, PermeationEnergyCap),
		GET_MEMBER_NAME_CHECKED(AVAEmitter, bRaytraceOnce),
		GET_MEMBER_NAME_CHECKED(AVAEmitter, bUseListenerReverb),
		GET_MEMBER_NAME_CHECKED(AVAEmitter, MaxVolume),
	};

	for (const FName& name : hidden)
		DetailBuilder.HideProperty(name, AVAEmitter::StaticClass());

	// Don't EditCategory "Vercidium Audio|Reverb" here: a customised category is pulled out to the top level instead of staying a subcategory of "Vercidium Audio". The reverb order comes from DisplayPriority/DisplayAfter in VAListener.h
}
