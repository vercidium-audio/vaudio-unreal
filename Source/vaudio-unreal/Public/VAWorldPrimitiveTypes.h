// Human-reviewed

#pragma once

#include "CoreMinimal.h"
#include "VAMaterialTypes.h"
#include "VAWorldPrimitiveTypes.generated.h"

struct VAMesh;
class UStaticMesh;

enum class EVAPrimitiveKind : uint8
{
	Mesh,
	Capsule,
	Sphere,
	Prism,
	CapsuleFromMesh,
	SphereFromMesh,
	PrismFromMesh,
	PlaneFromMesh,
	Heightmap,
};

// Identifies triangle data that every placement of a static mesh can share
struct FVAMeshKey
{
	// The static mesh, or the spline mesh component for a spline mesh, as its triangles are bent along its own spline
	TWeakObjectPtr<const UObject> Mesh;

	// The render LOD, or 0 for a convex hull
	int32 LOD = 0;

	// A convex hull's index in the mesh's simple collision, or INDEX_NONE for the render triangles
	int32 ConvexIndex = INDEX_NONE;

	// The render triangles' SDK material per material slot: 0 (Air) for slots that use the primitive's material, INDEX_NONE for ignored slots. Empty for convex hulls
	TArray<int32> SlotMaterials;

	// The mesh's permeation material, as the SDK sets it per mesh rather than per primitive. 0 (Air) uses the primitive's material
	int32 PermeationMaterial = 0;

	bool operator==(const FVAMeshKey& other) const { return Mesh == other.Mesh && LOD == other.LOD && ConvexIndex == other.ConvexIndex && SlotMaterials == other.SlotMaterials && PermeationMaterial == other.PermeationMaterial; }

	friend uint32 GetTypeHash(const FVAMeshKey& key)
	{
		uint32 hash = HashCombine(GetTypeHash(key.Mesh), HashCombine(GetTypeHash(key.LOD), HashCombine(GetTypeHash(key.ConvexIndex), GetTypeHash(key.PermeationMaterial))));

		for (int32 material : key.SlotMaterials)
			hash = HashCombine(hash, GetTypeHash(material));

		return hash;
	}
};

struct FVASharedMesh
{
	VAMesh* Mesh = nullptr;
	int32 ReferenceCount = 0;
	int32 TriangleCount = 0;

	// Whether its BVH came from saved data, rather than being built by the SDK
	bool bUsedSavedBVH = false;
};

// What one component's primitives are added with, resolved per component by AVAWorld::ResolvePrimitiveSettings
struct FVAPrimitiveSettings
{
	// The primitive's material, used by simple collision and by render triangles in slots without their own
	int32 MaterialId = 0;

	// The SDK material of each material slot (StaticMaterials order), or INDEX_NONE if the slot is ignored
	TArray<int32> SlotMaterialIDs;

	// The material permeation rays use inside the mesh, or 0 (Air) for MaterialId
	int32 PermeationMaterialID = 0;

	bool bUseFlatTransmission = false;
	EVAPropagateMode PropagateMode{};
	int32 MeshLOD = 0;

	// Landscapes only, from AVAWorld::ResolveLandscapeLOD
	int32 LandscapeLOD = 0;
};

struct FVAPrimitiveBinding
{
	TWeakObjectPtr<USceneComponent> Component;

	void* Primitive = nullptr;
	EVAPrimitiveKind Kind = EVAPrimitiveKind::Mesh;

	// The shared mesh a Mesh primitive was created from
	FVAMeshKey MeshKey;

	// Mesh space relative to the component, i.e. an instanced static mesh's instance transform. Identity otherwise
	FTransform MeshTransform = FTransform::Identity;

	// A simple collision element's rotation and translation in mesh space
	FTransform ElementTransform = FTransform::Identity;

	// A simple collision element's unscaled size, or a landscape heightmap's unscaled sample spacing in X and Y (Z is 1)
	FVector LocalExtent = FVector::ZeroVector;

	FDelegateHandle Handle;
};

USTRUCT()
struct FVABakedMesh
{
	GENERATED_BODY()

	// Soft, so the VAWorld doesn't keep every baked mesh loaded, e.g. ones in unloaded World Partition cells
	UPROPERTY()
	TSoftObjectPtr<UStaticMesh> Mesh;

	// The VAMeshMaterial's MeshLOD, as requested rather than clamped to the mesh's LOD count
	UPROPERTY()
	int32 LOD = 0;

	// Mesh-space triangle-list vertices, i.e. Vertices[i] is triangle-list index i
#if 0 // VA_UE4
	UPROPERTY()
	TArray<FVector> Vertices;
#else // VA_UE4
	UPROPERTY()
	TArray<FVector3f> Vertices;
#endif // VA_UE4

	// The material slot (StaticMaterials index) of each triangle, so a cooked build can resolve the VAMeshMaterial's slot materials. Empty means every triangle is in slot 0
	UPROPERTY()
	TArray<int32> TriangleSlots;
};

// One mesh's BVH data in AVAWorld::BakedMeshBVHs
USTRUCT()
struct FVABakedMeshBVH
{
	GENERATED_BODY()

	// From vaMeshCreateBVHData
	UPROPERTY()
	TArray<uint8> Data;

#if WITH_EDITORONLY_DATA
	// The mesh's FVAMeshBVHCache key when it was baked, so an edited mesh can be noticed. Empty for a mesh built at runtime
	UPROPERTY()
	FString EditorKey;
#endif
};
