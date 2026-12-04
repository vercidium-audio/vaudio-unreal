// Human-reviewed

#include "VAListenerDetails.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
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

	// The details panel lists AVAEmitter's reverb properties before AVAListener's, so re-add them with the submix first and the relative reverb thresholds last
	const FName first = GET_MEMBER_NAME_CHECKED(AVAListener, ListenerReverbSubmix);
	const TArray<FName> last =
	{
		GET_MEMBER_NAME_CHECKED(AVAListener, RelativeReverbInnerThreshold),
		GET_MEMBER_NAME_CHECKED(AVAListener, RelativeReverbOuterThreshold),
	};

	// Without a display name, EditCategory shows the raw "Vercidium Audio|Reverb" path instead of "Reverb"
	IDetailCategoryBuilder& reverb = DetailBuilder.EditCategory("Vercidium Audio|Reverb", NSLOCTEXT("VAListenerDetails", "Reverb", "Reverb"));
	TArray<TSharedRef<IPropertyHandle>> properties;
	reverb.GetDefaultProperties(properties);

	auto nameOf = [](const TSharedRef<IPropertyHandle>& handle) { return handle->GetProperty() ? handle->GetProperty()->GetFName() : NAME_None; };

	for (const TSharedRef<IPropertyHandle>& handle : properties)
		if (nameOf(handle) == first)
			reverb.AddProperty(handle);

	for (const TSharedRef<IPropertyHandle>& handle : properties)
	{
		const FName name = nameOf(handle);
		if (name != first && !last.Contains(name) && !hidden.Contains(name))
			reverb.AddProperty(handle);
	}

	for (const FName& name : last)
		for (const TSharedRef<IPropertyHandle>& handle : properties)
			if (nameOf(handle) == name)
				reverb.AddProperty(handle);
}
