// AI-created

#include "VAMeshMaterialUserData.h"
#include "VAWorld.h"
#include "VAEngineCompat.h"
#include "VALog.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "Components/PrimitiveComponent.h"
#include "LandscapeProxy.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"

#if UE_VERSION_OLDER_THAN(5, 0, 0)
#include "Misc/ITransaction.h"
#else
#include "Misc/TransactionObjectEvent.h"
#endif
#endif

FString UVAMeshMaterialUserData::GetContext() const
{
	return FString::Printf(TEXT(" (VAMeshMaterial on mesh '%s')"), *GetNameSafe(GetOuter()));
}

bool UVAMeshMaterialUserData::GetMaterialID(const AVAWorld* world, const UObject* reporter, int32& outMaterialId) const
{
	return Material.GetMaterialID(world, reporter, GetContext(), outMaterialId);
}

bool UVAMeshMaterialUserData::FindSlotMaterialID(const AVAWorld* world, const UObject* reporter, FName slotName, bool& outFound, int32& outMaterialID) const
{
	const FVAMeshMaterialSlot* slot = SlotMaterials.FindByPredicate([&](const FVAMeshMaterialSlot& entry) { return entry.SlotName == slotName; });
	outFound = slot != nullptr;

	if (!slot)
		return true;

	if (slot->bIgnore)
	{
		outMaterialID = INDEX_NONE;
		return true;
	}

	return slot->Material.GetMaterialID(world, reporter, FString::Printf(TEXT(" (slot '%s' of the VAMeshMaterial on mesh '%s')"), *slot->SlotName.ToString(), *GetNameSafe(GetOuter())), outMaterialID);
}

bool UVAMeshMaterialUserData::GetPermeationMaterialID(const AVAWorld* world, const UObject* reporter, int32& outMaterialId) const
{
	outMaterialId = 0;
	return !bOverridePermeationMaterial || PermeationMaterial.GetMaterialID(world, reporter, FString::Printf(TEXT(" (PermeationMaterial of the VAMeshMaterial on mesh '%s')"), *GetNameSafe(GetOuter())), outMaterialId);
}

TArray<FString> UVAMeshMaterialUserData::GetMaterialSlotNames() const
{
	TArray<FString> names;

	if (const UStaticMesh* mesh = GetTypedOuter<UStaticMesh>())
		for (const FStaticMaterial& staticMaterial : mesh->GetStaticMaterials())
			names.Add(staticMaterial.MaterialSlotName.ToString());

	return names;
}

UVAMeshMaterialUserData* UVAMeshMaterialUserData::Find(const UStaticMesh* mesh)
{
	// GetAssetUserDataOfClass isn't const
	return mesh ? Cast<UVAMeshMaterialUserData>(const_cast<UStaticMesh*>(mesh)->GetAssetUserDataOfClass(UVAMeshMaterialUserData::StaticClass())) : nullptr;
}

// (mesh, slot) pairs already warned about, as these checks run many times per component and VAReport doesn't dedupe the log
static TSet<TPair<TObjectKey<UStaticMesh>, uint32>> GWarnedMeshes;

void UVAMeshMaterialUserData::WarnOncePerMesh(const UStaticMesh* mesh, uint32 slot, bool bBroken, TFunctionRef<FString()> message)
{
	TPair<TObjectKey<UStaticMesh>, uint32> key(mesh, slot);

	if (!bBroken)
	{
		if (GWarnedMeshes.Num() > 0)
			GWarnedMeshes.Remove(key);

		return;
	}

	bool alreadyWarned = false;
	GWarnedMeshes.Add(key, &alreadyWarned);

	if (!alreadyWarned)
		VAReport(ELogVerbosity::Warning, mesh, VAMessageKey(mesh, slot), message());
}

UStaticMesh* UVAMeshMaterialUserData::GetAudioMesh(const UStaticMesh* mesh)
{
	const UVAMeshMaterialUserData* meshDefault = Find(mesh);
	UStaticMesh* audioMesh = meshDefault ? meshDefault->AudioMesh : nullptr;

	const UVAMeshMaterialUserData* audioDefault = audioMesh && audioMesh != mesh ? Find(audioMesh) : nullptr;
	bool isSelf = audioMesh && audioMesh == mesh;
	bool isChain = audioDefault && audioDefault->AudioMesh;

	WarnOncePerMesh(mesh, VACallSiteSlot(__FILE__, __LINE__), isSelf || isChain, [&]
	{
		return isSelf
			? FString(TEXT("Its VAMeshMaterial's AudioMesh is the mesh itself, so it's ignored. Clear AudioMesh or set it to a different mesh."))
			: FString::Printf(TEXT("Its VAMeshMaterial's AudioMesh '%s' sets its own AudioMesh '%s', which isn't followed, so '%s' is raytraced with its own geometry and settings. Set this mesh's AudioMesh to '%s' directly, or clear the AudioMesh on '%s'."), *audioMesh->GetName(), *GetNameSafe(audioDefault->AudioMesh), *audioMesh->GetName(), *GetNameSafe(audioDefault->AudioMesh), *audioMesh->GetName());
	});

	return !audioMesh || isSelf ? const_cast<UStaticMesh*>(mesh) : audioMesh;
}

void UVAMeshMaterialUserData::WarnIfOnComponent(const UActorComponent* component)
{
	if (!component || !const_cast<UActorComponent*>(component)->GetAssetUserDataOfClass(UVAMeshMaterialUserData::StaticClass()))
		return;

	const UStaticMeshComponent* meshComponent = Cast<UStaticMeshComponent>(component);
	FString meshName = meshComponent && meshComponent->GetStaticMesh() ? FString::Printf(TEXT(" '%s'"), *meshComponent->GetStaticMesh()->GetName()) : FString();
	const UObject* reporter = component->GetOwner() ? static_cast<const UObject*>(component->GetOwner()) : component;

	VAReport(ELogVerbosity::Warning, reporter, VA_CALL_SITE_KEY(reporter), FString::Printf(TEXT("A VAMeshMaterial on a component is ignored (component '%s'). Remove it from the component and add it to the Static Mesh asset%s instead."), *component->GetName(), *meshName));
}

#if WITH_EDITOR
void UVAMeshMaterialUserData::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RefreshRunningWorlds(GetTypedOuter<UStaticMesh>());
}

void UVAMeshMaterialUserData::OnObjectPropertyChanged(UObject* object, FPropertyChangedEvent& event)
{
	static const FName assetUserDataName(TEXT("AssetUserData"));
	static const FName parentName(TEXT("Parent"));
	static const FName physMaterialName(TEXT("PhysMaterial"));

	// Renaming, adding or removing a material slot changes which slot each SlotMaterials entry matches, and changing a slot's render material can change what it's matched to
	FName propertyName = VAMemberPropertyName(event);

	if (propertyName == assetUserDataName || propertyName == UStaticMesh::GetStaticMaterialsName())
		RefreshRunningWorlds(Cast<UStaticMesh>(object));

	if (propertyName == assetUserDataName)
		WarnIfOnComponent(Cast<UActorComponent>(object));

	static const FName defaultPhysMaterialName(TEXT("DefaultPhysMaterial"));
	static const FName bodyInstanceName(TEXT("BodyInstance"));

	// A render material's parent or physical material decides what its slots are matched to, for every mesh using it. A body setup's or component's physical material decides simple collision and shapes, and a landscape's its heightmaps
	bool renderMaterialChanged = Cast<UMaterialInterface>(object) && (propertyName == parentName || propertyName == physMaterialName);
	bool bodyMaterialChanged = (Cast<UBodySetup>(object) && propertyName == physMaterialName) || (Cast<UPrimitiveComponent>(object) && propertyName == bodyInstanceName) || (Cast<ALandscapeProxy>(object) && propertyName == defaultPhysMaterialName);

	if (renderMaterialChanged || bodyMaterialChanged)
	{
		for (const TWeakObjectPtr<AVAWorld>& weakWorld : AVAWorld::RunningWorlds)
			if (AVAWorld* world = weakWorld.Get())
				world->RebuildPrimitives();
	}
}

void UVAMeshMaterialUserData::OnObjectTransacted(UObject* object, const FTransactionObjectEvent& event)
{
	if (event.GetEventType() == ETransactionObjectEventType::Snapshot)
		return;

	if (UBodySetup* bodySetup = Cast<UBodySetup>(object))
		RefreshRunningWorlds(Cast<UStaticMesh>(bodySetup->GetOuter()));
}

static TMap<TObjectKey<UStaticMesh>, FGuid> GBodySetupGuids;

static FGuid GetBodySetupGuid(const UStaticMesh* mesh)
{
	const UBodySetup* bodySetup = mesh->GetBodySetup();
	return bodySetup ? bodySetup->BodySetupGuid : FGuid();
}

void UVAMeshMaterialUserData::CheckBodySetupChanges(const TArray<UObject*>& assets)
{
	TMap<TObjectKey<UStaticMesh>, FGuid> checked;

	for (UObject* asset : assets)
	{
		UStaticMesh* mesh = Cast<UStaticMesh>(asset);

		if (!mesh)
			continue;

		FGuid guid = GetBodySetupGuid(mesh);
		const FGuid* previous = GBodySetupGuids.Find(mesh);

		if (previous && *previous != guid)
			RefreshRunningWorlds(mesh);

		checked.Add(mesh, guid);
	}

	GBodySetupGuids = MoveTemp(checked);
}

bool UVAMeshMaterialUserData::TickEditedMeshes(float deltaTime)
{
	if (GEditor && AVAWorld::RunningWorlds.Num() > 0)
		CheckBodySetupChanges(GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->GetAllEditedAssets());
	else
		GBodySetupGuids.Reset();

	return true;
}

void UVAMeshMaterialUserData::RefreshRunningWorlds(const UStaticMesh* mesh)
{
	if (!mesh)
		return;

	// Edits that are already notified, e.g. Remove Collision, also change the GUID, so the poll doesn't refresh them a second time
	if (FGuid* polled = GBodySetupGuids.Find(mesh))
		*polled = GetBodySetupGuid(mesh);

	for (const TWeakObjectPtr<AVAWorld>& weakWorld : AVAWorld::RunningWorlds)
	{
		if (AVAWorld* world = weakWorld.Get())
			world->RefreshMeshDefaults(mesh);
	}
}
#endif
