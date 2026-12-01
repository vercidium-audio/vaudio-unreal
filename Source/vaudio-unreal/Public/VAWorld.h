// AI-created

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SubmixEffects/AudioMixerSubmixEffectReverb.h"
#include "Sound/SoundSubmix.h"
#include "Components/SceneComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/EngineTypes.h"
#include "VASourcePlayback.h"
#include "VAHeldMuffling.h"
#include "VAMaterialTypes.h"
#include "UObject/ObjectKey.h"
#include "VAWorld.generated.h"

struct VAWorld;
struct VAEmitter;
struct VAMesh;
class AVAEmitter;
class AVAListener;
class AVASource;
class UAudioComponent;
class USoundBase;
class USoundAttenuation;
class UVAMaterialBase;
class UVACustomMaterial;
class UVAMeshMaterialUserData;
class UShapeComponent;
class UStaticMeshComponent;
class UStaticMesh;
class UPrimitiveComponent;
class ULandscapeHeightfieldCollisionComponent;
class UMaterialInterface;
class UPhysicalMaterial;
class UBodySetup;
struct FBodyInstance;
class UVASubmixEffectDirectionalPanPreset;

UCLASS(NotBlueprintType, NotBlueprintable)
class VAUDIOUNREAL_API UVAWorldBoundsComponent : public UBoxComponent
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual bool CanEditChange(const FProperty* InProperty) const override;
#endif

	// UShapeComponent ignores editor focus, so pressing F would only frame the sprite at the min corner
#if 0 // VA_UE4
#if WITH_EDITOR
	virtual bool IgnoreBoundsForEditorFocus() const override { return false; }
#endif
#else // VA_UE4
	virtual bool GetIgnoreBoundsForEditorFocus() const override { return false; }
#endif // VA_UE4
};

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
	TWeakObjectPtr<const UObject> Mesh;

	// The render LOD, or 0 for a convex hull
	int32 LOD = 0;

	// A convex hull's index in the mesh's simple collision, or INDEX_NONE for the render triangles
	int32 ConvexIndex = INDEX_NONE;

	// The render triangles' SDK material per material slot: 0 (Air) for slots that use the primitive's material, INDEX_NONE for ignored slots. Empty for convex hulls
	TArray<int32> SlotMaterials;

	bool operator==(const FVAMeshKey& other) const { return Mesh == other.Mesh && LOD == other.LOD && ConvexIndex == other.ConvexIndex && SlotMaterials == other.SlotMaterials; }

	friend uint32 GetTypeHash(const FVAMeshKey& key)
	{
		uint32 hash = HashCombine(GetTypeHash(key.Mesh), HashCombine(GetTypeHash(key.LOD), GetTypeHash(key.ConvexIndex)));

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

UENUM(BlueprintType)
enum class EVABoundsFollow : uint8
{
	// The actor's location is the bounds' minimum corner
	None,

	// The bounds are centred on the current listener during play
	Listener,
};

// Settings for a sound played by AVAWorld::PlaySoundAtLocation, SpawnSoundAtLocation or SpawnSoundAttached. Each field sets the AVASource (or, for PlaySoundAtLocation, SDK emitter) property of the same name
USTRUCT(BlueprintType)
struct VAUDIOUNREAL_API FVAOneShotSettings
{
	GENERATED_BODY()

	// --- Source ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ClampMin = "0.0", UIMax = "1.0"))
	float VolumeMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source", meta = (ClampMin = "0.01", UIMax = "4.0"))
	float PitchMultiplier = 1.0f;

	// Used instead of the sound's own Sound Attenuation when set
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	USoundAttenuation* AttenuationSettings = nullptr;

	// Raytraces the sound once, then reuses its reverb, ambience and muffling for the rest of its lifetime and its reverb tail, so its muffling doesn't follow the listener. Only used by PlaySoundAtLocation and SpawnSoundAtLocation, as an attached sound moves and keeps raytracing
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Source")
	bool bRaytraceOnce = true;

	// --- Reverb ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0"))
	int32 ReverbRayCount = 64;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0"))
	int32 ReverbBounceCount = 64;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.001", ClampMax = "1.0"))
	float ReverbEnergyCap = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.001"))
	float MinimumReverbEnergy = 0.01f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxVolume = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "1"))
	int32 MaxEchogramTime = 5000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb", meta = (ClampMin = "1"))
	int32 EchogramGranularity = 100;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bAffectsGroupedEAX = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bKeepReverbTailAlive = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	bool bUseListenerReverb = false;

	// --- Muffling ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", UIMax = "1.0", Delta = "0.001"))
	float OcclusionEnergyCap = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Muffling", meta = (ClampMin = "0.0", UIMax = "1.0", Delta = "0.001"))
	float PermeationEnergyCap = 0.15f;

	// --- Clustering ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Clustering")
	bool bClusteringEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Clustering", meta = (ClampMin = "0.01"))
	float ClusteringDistance = 500.0f;

	// --- Advanced ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Advanced")
	int32 Type = 0;
};

// A sound started by AVAWorld::PlaySoundAtLocation, PlaySoundRelative or PlaySoundLeech, which the world updates every tick instead of spawning an actor for it
USTRUCT()
struct FVAOneShot
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	FVASourcePlayback Playback;

	// The component to play once the results are ready. Null once it plays, or if there's no audio device
	UPROPERTY(Transient)
	UAudioComponent* PendingComponent = nullptr;

	// The leeched emitter, or null for a relative or location sound
	TWeakObjectPtr<AVAEmitter> Emitter;

	// A location sound's own SDK emitter, owned by the world and released to its orphans when the sound ends
	VAEmitter* Handle = nullptr;

	// A location sound's position, checked against the bounds every tick
	FVector Location = FVector::ZeroVector;

	// Names the handle in errors and the debug window
	FString Name;

	bool bRelative = false;

	// Waiting for the results before playing
	bool bPending = false;

	// A location sound's settings that are read every tick
	bool bAffectsGroupedEAX = false;
	bool bUseListenerReverb = false;
	bool bRaytraceOnce = true;

	// A location sound's muffling once bRaytraceOnce has suspended it
	FVAHeldMuffling HeldMuffling;
};

UCLASS(DisplayName = "VAWorld", HideCategories = (Shape, Collision, Rendering, Physics, HLOD, Navigation, VirtualTexture, Tags, Cooking, LOD, AssetUserData, Mobile, RayTracing))
class VAUDIOUNREAL_API AVAWorld : public AActor
{
	GENERATED_BODY()

public:
	AVAWorld();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	// 4.27 UHT rejects version #ifs in class scope, so this needs a marker block even though it isn't reflected
#if 0 // VA_UE4
	virtual void PreSave(const class ITargetPlatform* TargetPlatform) override;
#else // VA_UE4
	virtual void PreSave(FObjectPreSaveContext ObjectSaveContext) override;
#endif // VA_UE4

	// The bounds are always an axis-aligned box, so the rotate and scale gizmos do nothing
	virtual void EditorApplyRotation(const FRotator& DeltaRotation, bool bAltDown, bool bShiftDown, bool bCtrlDown) override {}
	virtual void EditorApplyScale(const FVector& DeltaScale, const FVector* PivotLocation, bool bAltDown, bool bShiftDown, bool bCtrlDown) override {}
#endif

public:
	virtual void Tick(float DeltaTime) override;

	// --- World bounds ---

	// Size of the raytraced box. The actor's location is the box's minimum corner, like Godot's VAWorld, and its rotation and scale are ignored
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.0001"))
	FVector BoundsSize = FVector(30000.f, 30000.f, 30000.f);

	// What the bounds follow during play. With Listener, set BoundsSize to cover the area that's loaded around the player, e.g. twice the World Partition loading range, and the actor's location only places the box in the editor and until a listener begins play
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World")
	EVABoundsFollow BoundsFollow = EVABoundsFollow::None;

	// How far the actor (or the current listener, with BoundsFollow Listener) must move during play, in world units, before the bounds follow it. Every move of the bounds re-checks all raytraced trails, so moving bounds should update in steps. With BoundsFollow Listener, BoundsSize is clamped to at least twice this on every axis, so the listener can't walk out of the bounds before they recentre. The default is 100 m at the default MetersPerUnit. 0 follows every move
#if 0 // VA_UE4
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.0"))
	float BoundsUpdateDistance = 10000.0f;
#else // VA_UE4
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.0"))
	double BoundsUpdateDistance = 10000.0;
#endif // VA_UE4

	// The bounds' minimum corner: the position last pushed to the SDK during play, otherwise the actor's location
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	FVector GetBoundsPosition() const { return World ? BoundsPosition : GetActorLocation(); }

	// Whether Position is inside the bounds, edges included like the SDK's own test
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	bool IsWithinBounds(const FVector& Position) const;

	// Whether an emitter at position isn't raytraced, as it's outside the bounds and unclamped. It has no reverb there, and plays clear (or is silenced, see IsSilencedByBounds)
	bool IsOutsideBounds(const FVector& position, bool bClampPosition) const;

	// Whether a raytraced sound at position is silenced by the bounds: it's outside them, unclamped, and bEmittersOutsideTheWorldAreMuffled is on. Such a sound isn't started, and stops when it leaves
	bool IsSilencedByBounds(const FVector& position, bool bClampPosition) const;

	// Changes BoundsSize during play
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetBoundsSize(const FVector& size);

	// Changes BoundsFollow during play, moving the bounds straight away
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetBoundsFollow(EVABoundsFollow follow);

	// Changes BoundsUpdateDistance during play, growing BoundsSize if it's now under twice this with BoundsFollow Listener
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetBoundsUpdateDistance(float distance);

	// With BoundsFollow Listener, the listener can move just under BoundsUpdateDistance along one axis before the bounds recentre, so each half of the box must be at least that wide
	FVector ClampBoundsSize(const FVector& size) const;

	UPROPERTY(VisibleInstanceOnly, Category = "Vercidium Audio|World", meta = (AllowPrivateAccess = "true"))
	UVAWorldBoundsComponent* WorldBounds;

	// Colour of the bounds box drawn in the editor
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vercidium Audio|World")
	FColor BoundsColor = FColor(223, 149, 157, 255);

	// Name displayed in the debug window and log messages. Uses the actor's name when empty.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World")
	FString WorldName;

	// --- Physics ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.0001", Delta = "0.001"))
	float MetersPerUnit = 0.01f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.0001", Delta = "1.0"))
	float SpeedOfSound = 343.0f;

	// Epsilon value used for ray offsets, world bounds clamping and line-of-sight tests.
#if 0 // VA_UE4
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World")
	float Epsilon = 0.01f;
#else // VA_UE4
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World")
	double Epsilon = 0.01;
#endif // VA_UE4

	// --- Air Absorption ---

	// Relative humidity as a percentage.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.01"))
	float Humidity = 0.1f;

	// Air temperature in degrees Celsius.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption", meta = (ClampMin="-273.151", Delta = "1.0"))
	float Temperature = 26.0f;

	// Atmospheric pressure in Pascals.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption", meta = (ClampMin = "0.0", Delta = "10.0"))
	float Pressure = 101325.0f;

	// Whether air absorption is applied at all. When false, Humidity/Temperature/Pressure below are ignored.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption")
	bool bAirAbsorptionEnabled = true;

	// Low-frequency reference (Hz) for air absorption, reverb, and material scattering.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption", meta = (ClampMin = "0.0001", Delta = "1.0"))
	float ReferenceFrequencyLF = 300.0f;

	// High-frequency reference (Hz) for air absorption, reverb, and material scattering.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption", meta = (ClampMin = "0.0001", Delta = "1.0"))
	float ReferenceFrequencyHF = 4000.0f;

	// --- Reverb ---

	// One submix per grouped EAX. The SDK assigns each source emitter a grouped EAX index, which selects the submix its audio is sent to. Must have at least 2 entries. Each submix's reverb is silent until its first grouped EAX, rather than the engine's default reverb.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	TArray<USoundSubmix*> GroupedSubmixes;

	// --- Emitters ---

	// Whether emitters outside the world have 0 occlusion/permeation energy (true) or maximum energy (false). While true, raytraced sounds outside the bounds (unless bClampPosition is on) are also stopped, see IsSilencedByBounds. While false they play clear with no reverb until they're back inside
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Emitters")
	bool bEmittersOutsideTheWorldAreMuffled = true;

	// Whether occlusion rays should be affected by the world bounds material.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Emitters")
	bool bOcclusionRaysLoseEnergyFromWorldBounds = false;

	// --- Threading ---

	// Number of work items to split trails across for load balancing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Threading", meta = (ClampMin = "1"))
	int32 WorkItemCount = 128;

	// Maximum number of background threads used for raytracing. 0 uses one less than the number of logical cores
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Threading", meta = (ClampMin = "0", UIMax = "32"))
	int32 MaximumConcurrencyLevel = 0;

	// When true, stops submitting work to background threads. Safe to destroy the world once threads have drained.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Threading")
	bool bPendingShutdown = false;

	// --- Debug ---

	// Whether to render the raytraced world to a separate debug window.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug")
	bool bRenderingEnabled = true;

	// Free-fly speed of the debug window's camera
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug", meta = (ClampMin = "0.01", ClampMax="1000"))
	float CameraSpeed = 10;

	// Multiplier for the size of visualisation rays in the debug window
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug", meta = (ClampMin = "0", UIMax = "10"))
	float VisualisationScale = 1;

	// While simulating or ejected from PIE, the debug window's camera follows the level editor viewport instead of the current listener
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug")
	bool bSyncViewport = true;

	// Shows emitter, grouped EAX and timing status lines on screen every tick
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug")
	bool bShowDebugMessages = true;

	// --- Mode ---

	// Silences the direct audio of every source and one-shot but keeps their reverb submix sends active, for auditioning the acoustic response of a space in isolation. Each source also has its own bReverbOnly
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World")
	bool bReverbOnly = false;

	// Finished PlaySoundAtLocation, PlaySoundRelative and PlaySoundLeech audio components are kept for reuse, up to this many. Any beyond it are destroyed
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0"))
	int32 MaxPooledAudioComponents = 64;

	// --- Debug ---

	// Exports to vaudio_export.va in the project directory
	UFUNCTION(CallInEditor, Category = "Vercidium Audio", meta = (DisplayName = "Export World"))
	void ExportWorld();

	// Writes the world's settings, materials, primitives and emitters to a file (dev SDK build only). A relative path is relative to the project directory
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	bool ExportToFile(const FString& Path);

	// --- Stats ---

#if 0 // VA_UE4
	// Average milliseconds vaWorldUpdate spends on the game thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetMainThreadTime() const;

	// Average milliseconds spent in the preparation thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetPreparationTime() const;

	// Average milliseconds spent in the raytracing threads
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetRaytracingTime() const;

	// Average milliseconds spent in the analysis thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetAnalysisTime() const;
#else // VA_UE4
	// Average milliseconds vaWorldUpdate spends on the game thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	double GetMainThreadTime() const;

	// Average milliseconds spent in the preparation thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	double GetPreparationTime() const;

	// Average milliseconds spent in the raytracing threads
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	double GetRaytracingTime() const;

	// Average milliseconds spent in the analysis thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	double GetAnalysisTime() const;
#endif // VA_UE4

	// Number of grouped EAX reverbs the SDK produced in the last raytracing pass
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	int32 GetGroupedEAXCount() const;

	// The grouped EAX reverb's values, or 0 if Index is out of range
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetGroupedEAXGainLF(int32 Index) const;

	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetGroupedEAXGainHF(int32 Index) const;

	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetGroupedEAXDecayTime(int32 Index) const;

	// --- Baked geometry (shipping fallback) ---

#if WITH_EDITOR
	UFUNCTION(CallInEditor, Category = "Vercidium Audio", meta = (DisplayName = "Bake Geometry For Shipping"))
	void BakeGeometry();

	// Moves and resizes the bounds to fit every static mesh, shape and landscape in the loaded, visible levels, whether it's raytraced or not, skipping components with collision disabled (e.g. sky sphere meshes) and actors that aren't level bounds relevant (lights, reflection captures, or anything with Relevant for Level Bounds unticked), then shrinks each axis by 1m (if possible), so rays can't travel around the outside of the level (e.g. under a landscape). The editor module runs it when a VAWorld with default bounds is added to an editor level. Unloaded World Partition cells aren't included
	UFUNCTION(CallInEditor, Category = "Vercidium Audio", meta = (DisplayName = "Fit Bounds To Level"))
	void FitBoundsToLevel();

	// The box FitBoundsToLevel fits, before the inset. Invalid if the level has no geometry
	FBox GetLevelGeometryBounds() const;

	// How far FitBoundsToLevel moves each side in, for level geometry of this size: 1m on axes at least 3m long, else 0
	FVector GetFitBoundsInset(const FVector& size) const;

	// True if BakeGeometry would now produce something different: a mesh was added, removed, swapped or edited, or its VAMeshMaterial changed. Always false if nothing is baked. Only looks at loaded actors, so it's checked when the level is saved or cooked without loading World Partition cells
	bool IsBakedGeometryStale(FString* OutReason = nullptr) const;
#endif

	// One entry per static mesh + LOD whose render triangles are raytraced, shared by every placement. Populated by BakeGeometry and saved with the level, and used when a cooked build has dropped the mesh's CPU render data
	UPROPERTY(VisibleAnywhere, Category = "Vercidium Audio", AdvancedDisplay)
	TArray<FVABakedMesh> BakedMeshes;

	const FVABakedMesh* FindBakedMesh(const UStaticMesh* mesh, int32 lod) const;

	// --- Materials ---

	// Material assets applied to this world on BeginPlay. An asset can be shared by several worlds, as custom material IDs are assigned per world. Use SetMaterials to change this during play from Blueprint
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Materials")
	TArray<UVAMaterialBase*> Materials;

	// Changes Materials during play. Added materials are applied, removed default materials restore the SDK's built-in values, and every primitive is rebuilt. Custom materials can't be removed at runtime
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetMaterials(const TArray<UVAMaterialBase*>& newMaterials);

	// The SDK ID this world assigned to a custom material, or 0 if it hasn't applied it. Before play, a custom material in Materials returns a placeholder ID (1000), so the bake can tell which geometry it matches
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	int32 GetCustomMaterialId(const UVACustomMaterial* material) const;

	// Whether geometry can use this material asset: it's in Materials, or it's a custom material this world applied before it was removed
	bool HasMaterial(const UVAMaterialBase* material) const;

	// Render materials (or their parent materials) that use a specific material. Render materials that aren't listed here, and have no listed parent, are ignored
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Materials")
	TMap<UMaterialInterface*, FVAMaterialChoice> RenderMaterialMap;

	// Physical materials that use a specific material. Physical materials that aren't listed here are ignored
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Materials")
	TMap<UPhysicalMaterial*, FVAMaterialChoice> PhysicalMaterialMap;

	// The material for a render material: its RenderMaterialMap entry, else the nearest parent's. Returns false if it isn't matched
	bool ResolveRenderMaterial(const UMaterialInterface* material, int32& outMaterialID) const;

	// The material for a physical material: its PhysicalMaterialMap entry. The engine's default physical material is never matched. Returns false if it isn't matched
	bool ResolvePhysicalMaterial(const UPhysicalMaterial* material, int32& outMaterialID) const;

	// Only colliders (shape components and static mesh simple collision) whose collision object type is listed here become raytracing geometry, like Godot's VAWorld.collision_layers. Empty adds every collider
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Materials")
	TArray<TEnumAsByte<ECollisionChannel>> CollisionObjectTypes;

	// Rebuilds an actor's raytracing geometry and that of its attached children, e.g. after changing its meshes or instances
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SyncPrimitive(AActor* actor);

	// How much every landscape's collision is simplified before it's raytraced. LOD N splits each side of a component into 1/2^N as many equal cells (rounded up), so 1 halves the resolution and 2 quarters it, with heights taken from the collision's surface. Neighbouring components still meet without gaps. Higher LODs use less memory. The default of 3 turns 1 m quads into roughly 8 m ones
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Geometry", meta = (ClampMin = "0", ClampMax = "7"))
	int32 LandscapeLOD = 3;

	// Changes CollisionObjectTypes during play, rebuilding every primitive
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetCollisionObjectTypes(const TArray<TEnumAsByte<ECollisionChannel>>& objectTypes);

	// Changes LandscapeLOD during play, rebuilding every primitive
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetLandscapeLOD(int32 lod);

	// Rebuilds all of this world's raytracing geometry
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void RebuildPrimitives();

	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	int32 GetPrimitiveCount() const { return PrimitiveBindings.Num(); }

	const TArray<FVAPrimitiveBinding>& GetPrimitiveBindings() const { return PrimitiveBindings; }

	// Re-adds only the mesh components using this mesh, after its VAMeshMaterial or material slots were added, removed or edited
	void RefreshMeshDefaults(const UStaticMesh* mesh);

	// How many distinct meshes the mesh primitives were built from. Every placement of the same static mesh shares one
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	int32 GetSharedMeshCount() const { return SharedMeshes.Num(); }

	// The triangles in every shared mesh, each counted once however many primitives use it
	int32 GetSharedMeshTriangleCount() const;

	// The mesh-space render triangles this component's mesh primitive is built from, with the SDK material of each triangle (its slot's material, else the primitive's). Ignored slots are left out. False if the component's render triangles aren't raytraced or can't be read
	bool GetMeshTriangles(UStaticMeshComponent* meshComponent, TArray<FVector>& outVertices, TArray<int32>& outTriangleMaterials) const;

	// What a static mesh component's primitives would be added with. Each material slot is its VAMeshMaterial SlotMaterials entry, else its render material (RenderMaterialMap, then its name), else that render material's physical material (PhysicalMaterialMap, then its name), else the VAMeshMaterial's Material, else ignored. The primitive's material is the VAMeshMaterial's Material. For a mesh without one, it's its simple collision's physical material if the mesh has simple collision and that's matched (BodyInstance override, then the body setup's), else the material most of its slots use. Returns false if nothing would be added, with outInvalid true if that's because a VAMeshMaterial names a material asset missing from Materials (which warns)
	bool ResolvePrimitiveSettings(const UStaticMeshComponent* meshComponent, FVAPrimitiveSettings& outSettings, bool* outInvalid = nullptr) const;

	// The triangles in every landscape component's heightmap, including holes
	int32 GetHeightmapTriangleCount() const;

	static TArray<TWeakObjectPtr<AVAWorld>> RunningWorlds;

	// The VAWorld in the context object's level, once it has begun play. Every VA actor and component uses this, so none of them need a reference to it
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio", meta = (WorldContext = "WorldContextObject"))
	static AVAWorld* Find(const UObject* WorldContextObject);

	// Whether a source plays only its reverb: its own bReverbOnly, or this VAWorld's. AudioWorld may be null
	static bool IsReverbOnly(const AVAWorld* AudioWorld, bool bSourceReverbOnly) { return bSourceReverbOnly || (AudioWorld && AudioWorld->bReverbOnly); }

	// --- One-shot sounds ---

	// Like UGameplayStatics::PlaySoundAtLocation: no actor is spawned, the VAWorld raytraces the sound from the location and plays it once it has been, then releases it when it finishes, keeping its reverb tail alive if bKeepReverbTailAlive is set. It's dropped with a warning if no VAListener has begun play, rather than waiting for one, or if IsSilencedByBounds says it's outside the bounds, and cut off if the bounds move away from it. Needs a VAWorld that has begun play in the world context object's level. Use SpawnSoundAtLocation to read its results, stop it, or for looping sounds
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio", meta = (WorldContext = "WorldContextObject", AutoCreateRefTerm = "Settings"))
	static void PlaySoundAtLocation(const UObject* WorldContextObject, USoundBase* Sound, FVector Location, const FVAOneShotSettings& Settings);

	// Like UGameplayStatics::SpawnSoundAtLocation: spawns a VASource that plays the sound once it has been raytraced, then destroys itself when it finishes, or is stopped by leaving the bounds (a looping one waits outside them and plays again from the start once back inside). It's destroyed without playing if the last listener leaves while it waits. Returns the source, for reading its results or stopping it, or null if the sound or world is missing, no VAListener has begun play, or the sound doesn't loop and IsSilencedByBounds says the location is outside the bounds
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio", meta = (WorldContext = "WorldContextObject", AutoCreateRefTerm = "Settings"))
	static AVASource* SpawnSoundAtLocation(const UObject* WorldContextObject, USoundBase* Sound, FVector Location, const FVAOneShotSettings& Settings);

	// Like UGameplayStatics::SpawnSoundAttached: a VASource attached to the component (and socket) that keeps raytracing as it moves, and destroys itself when the sound finishes. It follows the same bounds and listener rules as SpawnSoundAtLocation. Location is an offset from the socket with KeepRelativeOffset, a world position with KeepWorldPosition, and ignored with the snap options. Returns null if the sound or component is missing, no VAListener has begun play, or the sound doesn't loop and IsSilencedByBounds says its location is outside the bounds
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio", meta = (AutoCreateRefTerm = "Settings"))
	static AVASource* SpawnSoundAttached(USoundBase* Sound, USceneComponent* AttachComponent, FName AttachPointName, FVector Location, EAttachLocation::Type LocationType, bool bStopWhenAttachedToDestroyed, const FVAOneShotSettings& Settings);

	// Like UGameplayStatics::PlaySound2D, for the player's own sounds such as footsteps, like a VASourceRelative: plays unmuffled and with the current listener's reverb, once the listener has its first EAX (see AVASourceRelative::IsReadyToPlay), so straight away after that. No actor is spawned, the VAWorld updates the sound until it finishes. It's dropped without playing if the last listener leaves while it waits. Does nothing if the sound or VAWorld is missing, no VAListener has begun play, or there's no audio device. Use a VASourceRelative to stop it or for looping sounds
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio", meta = (WorldContext = "WorldContextObject"))
	static void PlaySoundRelative(const UObject* WorldContextObject, USoundBase* Sound, float VolumeMultiplier = 1.0f, float PitchMultiplier = 1.0f);

	// Like a VASourceLeech: plays the sound at the emitter with its muffling and reverb, instead of casting rays of its own, e.g. an enemy's footsteps and gunshots all reusing the VAEmitter on that enemy. No actor is spawned, the VAWorld updates the sound until it finishes. Plays straight away if the emitter has been raytraced, otherwise as soon as it is, or is dropped without playing if the emitter is destroyed first. AttenuationSettings is used instead of the sound's own when set. If the emitter is destroyed mid-sound, the sound finishes where it was, and it's cut off if the emitter's IsSilencedByBounds becomes true. Does nothing if the sound or emitter is missing, the emitter is a listener, no VAListener has begun play, the emitter's IsSilencedByBounds is true, or there's no audio device. Use a VASourceLeech to stop it or for looping sounds
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	static void PlaySoundLeech(USoundBase* Sound, AVAEmitter* Emitter, float VolumeMultiplier = 1.0f, float PitchMultiplier = 1.0f, USoundAttenuation* AttenuationSettings = nullptr);

	// Sounds started by PlaySoundAtLocation, PlaySoundRelative and PlaySoundLeech that are waiting or playing
	int32 GetOneShotCount() const { return OneShots.Num(); }

	const TArray<FVAOneShot>& GetOneShots() const { return OneShots; }

	// Idle one-shot audio components waiting to be reused
	int32 GetPooledAudioComponentCount() const { return AudioComponentPool.Num(); }

	// Stops and drops every sound started by PlaySoundAtLocation, PlaySoundRelative and PlaySoundLeech, the only way to stop a looping one
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void StopOneShots();

	// --- Internal API used by emitters ---

	void InitializeVAWorld();

	// Repositions/resizes WorldBounds from GetBoundsPosition() and BoundsSize
	void RefreshWorldBounds();

	// Update the vaWorld with the latest properties
	void UpdateVAWorld();

	VAWorld* GetVAWorld() const { return World; }
	USoundSubmix* GetGroupedSubmix(int32 Index) const;
	USubmixEffectReverbPreset* GetGroupedEAXPreset(int32 Index) const;

	// The pan last pushed to this grouped EAX's submix, from -1 (left) to 1 (right) relative to the player's audio listener
	float GetGroupedEAXPan(int32 Index) const;
	int32 GetGroupedEAXPresetCount() const { return GroupedEAXPresets.Num(); }
	int32 GetMaximumGroupedEAXCount() const { return GroupedSubmixes.Num(); }
	// Adds a non-listener emitter to the vaWorld. It automatically becomes a target of the current listener, whichever of the two begins play first. Returns false (and logs why) if the SDK rejected it
	bool RegisterEmitter(AVAEmitter* emitter);
	void UnregisterEmitter(AVAEmitter* emitter);

	// Calls vaWorldAddEmitter on the emitter's handle. Returns false (and logs why) if the SDK rejected it
	bool AddEmitterToWorld(AVAEmitter* emitter);

	// For a handle with no actor. name is only used in errors
	bool AddEmitterToWorld(VAEmitter* handle, const FString& name);

	// Takes over a handle its owner has let go of: removes it from the vaWorld and destroys it once the SDK invokes OnRemoved (after the in-flight results, and the reverb tail if it's kept alive). bAlreadyRemoved skips the removal, for a handle already in its final removal
	void ReleaseEmitterHandle(VAEmitter* handle, const FString& name, bool bAlreadyRemoved = false);

	// Every listener in a world shares one SDK emitter. The first listener creates it, and it's handed over whenever the current listener changes, so targets stay connected. Returns false if the SDK rejected the first listener's handle
	bool RegisterListener(AVAListener* listener);

	// Promotes the first remaining listener if this one was current. The last listener takes the shared handle with it
	void UnregisterListener(AVAListener* listener);

	bool SetCurrentListener(AVAListener* listener);

	// Hands the shared handle to another listener. The only listener in the world stays current
	void ReleaseCurrentListener(AVAListener* listener);

	// The current listener
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	AVAListener* GetMainListener() const { return MainListener; }

	const TArray<AVAListener*>& GetListeners() const { return Listeners; }
	const TArray<AVAEmitter*>& GetRegisteredEmitters() const { return RegisteredEmitters; }

	// Called from the OnRemoved callback, after which the raytracing threads no longer read the emitter. Destroyed after the next vaWorldUpdate returns
	void DeferEmitterDestroy(VAEmitter* handle) { PendingEmitterDestroys.Add(handle); }

	// For a handle whose actor ended play while its removal was still pending (reverb tail). The world destroys it once OnRemoved fires, or when the world ends
	void AddOrphanedEmitter(VAEmitter* handle) { OrphanedEmitters.Add(handle, this); }
	static void OnOrphanedEmitterRemoved(VAEmitter* handle);

	int32 GetOrphanedEmitterCount() const;

	// Across every VAWorld in the process, as each map (UWorld) has its own
	static int32 GetTotalOrphanedEmitterCount();
	int32 GetPendingEmitterDestroyCount() const { return PendingEmitterDestroys.Num(); }

	// Called from the SDK callbacks, so FlushPendingEvents runs after vaWorldUpdate returns
	void QueueEmitterEvents(AVAEmitter* emitter);

	// Number of completed raytracing passes, so tests can wait for fresh results after changing the scene
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	int32 GetRaytraceCount() const { return RaytraceCount; }

private:
	VAWorld* World = nullptr;

	// The bounds' minimum corner last pushed to the SDK
	FVector BoundsPosition = FVector::ZeroVector;

	// Where BoundsFollow wants the bounds' minimum corner. Following a listener while there is none leaves the bounds where they are
	FVector GetBoundsTarget() const;

	// Moves the bounds to GetBoundsTarget()
	void PlaceBounds();

	// PlaceBounds once the target is BoundsUpdateDistance from the bounds
	void FollowBounds();

	void ReclampBoundsSize();

	// Transient: populated in BeginPlay from NewObject() and must never be saved into the level —
	// saving these as real exports corrupts the package (they don't round-trip through a reload).
	UPROPERTY(Transient)
	TArray<USubmixEffectReverbPreset*> GroupedEAXPresets;

	UPROPERTY(Transient)
	TArray<UVASubmixEffectDirectionalPanPreset*> GroupedEAXPanPresets;

	TArray<FVAPrimitiveBinding> PrimitiveBindings;

	TMap<USceneComponent*, TArray<int32>> PrimitiveBindingsByComponent;

	// One SDK mesh per static mesh LOD or convex hull, shared by every mesh primitive placed from it and destroyed when the last one goes
	TMap<FVAMeshKey, FVASharedMesh> SharedMeshes;

	// Streamed sublevels, World Partition cells and level instances add their geometry when their level is added
	FDelegateHandle LevelAddedToWorldHandle;

	// Actors spawned since the last Tick, checked for geometry then, as a spawned actor's mesh is usually set after spawning
	TArray<TWeakObjectPtr<AActor>> PendingSpawnedActors;
	FDelegateHandle ActorSpawnedHandle;

	// Non-listener emitters, which are all targets of the main listener. Raw pointers are safe as emitters unregister in EndPlay
	TArray<AVAEmitter*> RegisteredEmitters;

	// Every listener that has begun play, current or not. Raw pointers are safe as listeners unregister in EndPlay
	TArray<AVAListener*> Listeners;

	// The current listener, which holds the shared SDK handle
	AVAListener* MainListener = nullptr;

	TArray<VAEmitter*> PendingEmitterDestroys;
	static TMap<VAEmitter*, AVAWorld*> OrphanedEmitters;

	TArray<TWeakObjectPtr<AVAEmitter>> PendingEventEmitters;

	int32 RaytraceCount = 0;
	static void OnReverbUpdatedTrampoline(VAWorld* world);

	UPROPERTY(Transient)
	TArray<FVAOneShot> OneShots;

	// The listener the relative one-shots last warned had no ListenerReverbSubmix
	TWeakObjectPtr<AVAListener> OneShotWarnedListener;

	// Stopped one-shot components, owned by this actor
	UPROPERTY(Transient)
	TArray<UAudioComponent*> AudioComponentPool;

	// Looping sounds a Play* function has already warned about
	TSet<TWeakObjectPtr<USoundBase>> LoopingWarnedSounds;

	// A Play* sound is only released when it finishes, so a looping one plays until StopOneShots(). Warns once per sound, and it's still played, as that may be intended
	void WarnIfLooping(const TCHAR* function, USoundBase* sound, const TCHAR* alternative);

	// A pooled or new component reset for the sound: 2D with no location, otherwise 3D at the location, attached to attachParent if set. Null with no audio device, or if a short sound starts out of range of every listener
	UAudioComponent* AcquireOneShotComponent(USoundBase* sound, USoundAttenuation* attenuation, const FVector* location, USceneComponent* attachParent = nullptr);

	// Stops it, and keeps it for reuse unless the pool is full
	void ReleaseOneShotComponent(UAudioComponent* component);

	void StartRelativeOneShot(USoundBase* sound, float volumeMultiplier, float pitchMultiplier);
	void StartLeechOneShot(USoundBase* sound, AVAEmitter* emitter, float volumeMultiplier, float pitchMultiplier, USoundAttenuation* attenuation);
	void StartLocationOneShot(USoundBase* sound, const FVector& location, const FVAOneShotSettings& settings);

	// A new one-shot with the world's dry output state
	FVAOneShot& AddOneShot(float volumeMultiplier, float pitchMultiplier);

	// Parks the component until the results are ready, or plays it straight away if they already are
	void WaitToPlayOneShot(FVAOneShot& oneShot, UAudioComponent* component);

	bool IsOneShotReady(const FVAOneShot& oneShot) const;
	bool IsOneShotSilencedByBounds(const FVAOneShot& oneShot) const;
	void ApplyOneShotResults(FVAOneShot& oneShot);
	void PlayPendingOneShot(FVAOneShot& oneShot);

	// Stops it, returns its components to the pool, and releases its handle to the orphans
	void RemoveOneShot(int32 index);

	// Pushes each one-shot's reverb send and filter, starts pending ones whose results are ready, and drops finished ones
	void UpdateOneShots();

	void WirePendingTargets();
	void DestroyRemovedEmitters();

	TArray<FString> ActorsWithInvalidMaterials;

	// Mirrors bReverbOnly as of the last Tick(), so the one-shots' dry output is only updated on the tick it changes. Sources apply it themselves every tick
	bool bWasReverbOnly = false;

	// Custom material IDs (1000 and up) assigned by this world, like Godot's VAWorld.custom_materials. Removed custom materials keep their ID, so re-adding one reuses it
	TMap<TWeakObjectPtr<const UVACustomMaterial>, int32> CustomMaterialIds;

	// ResolveSlotMaterial's result per render material, and ResolveBodyMaterial's per physical material, INDEX_NONE for no match. Only filled during play (custom IDs are placeholders before it), and cleared by ClearMaterialCache
	mutable TMap<TObjectKey<UMaterialInterface>, int32> RenderMaterialCache;
	mutable TMap<TObjectKey<UPhysicalMaterial>, int32> PhysicalMaterialCache;

	// After anything that can change what a render or physical material resolves to: the maps, Materials, a render material's parent or physical material
	void ClearMaterialCache();

	// The materials applied by the last SyncMaterials, to find removed ones
	UPROPERTY(Transient)
	TArray<UVAMaterialBase*> AppliedMaterials;

	// Applies Materials to the SDK world, and undoes materials removed since the last call. Returns whether anything was added or removed
	bool SyncMaterials();
	void DestroyPrimitives();

	// Moves the debug window's camera to the level editor viewport (bSyncViewport) or the current listener
	void SyncDebugCamera();

	void ShowDebugMessages();
	// Pushes the listener and grouped EAX reverb to their submixes
	void OnReverbUpdated();

	void OnLevelAddedToWorld(ULevel* level, UWorld* world);
	void OnActorSpawned(AActor* actor);
	// Adds the actor's geometry unless it's already added
	void AddActorGeometry(AActor* actor);
	void AddLevelGeometry(ULevel* level);
	// Every visible level's geometry
	void AddWorldGeometry();
	void AddSpawnedGeometry();
	void AddActorPrimitives(AActor* actor);
	void AddComponentPrimitives(UActorComponent* component);
	// A slot's material from its render material, then that render material's physical material, else fallbackID
	int32 ResolveSlotMaterial(const UMaterialInterface* renderMaterial, int32 fallbackID) const;
	// ResolvePhysicalMaterial through PhysicalMaterialCache
	bool ResolveBodyMaterial(const UPhysicalMaterial* physicalMaterial, int32& outMaterialID) const;
	// The material of a shape's or a static mesh's simple collision, from its physical material: the component's BodyInstance override, else its body setup's. False if neither is matched
	bool ResolveCollisionMaterial(const FBodyInstance& bodyInstance, const UBodySetup* bodySetup, int32& outMaterialID) const;
	// The actor and every actor attached below it
	static void CollectActorTree(AActor* actor, TSet<AActor*>& tree);
	void AddShapePrimitive(UShapeComponent* shape, const FVAPrimitiveSettings& settings);
	void AddStaticMeshPrimitives(UStaticMeshComponent* meshComponent, const FVAPrimitiveSettings& settings, const FTransform& meshTransform);
	void AddLandscapePrimitive(ULandscapeHeightfieldCollisionComponent* landscapeComponent, const FVAPrimitiveSettings& settings);
	// Fills one material per triangle, from the material of each triangle's slot in key.SlotMaterials. Left empty if every triangle uses the primitive's material. Returns false if there are no render triangles, warning if the mesh has no render data or bake
	bool ReadRenderTriangles(UStaticMesh* staticMesh, const FVAMeshKey& key, TArray<FVector>& outVertices, TArray<int32>& outTriangleMaterials) const;
	// The render triangles' key, or false if every slot is ignored
	static bool MakeRenderMeshKey(UStaticMesh* staticMesh, const FVAPrimitiveSettings& settings, FVAMeshKey& outKey);
	// readVertices is only called when no placement of this mesh exists yet. It fills the triangle list in mesh space and optionally one SDK material per triangle (empty for none), or returns false if there is none
	bool AddMeshPrimitive(const FVAMeshKey& key, TFunctionRef<bool(TArray<FVector>&, TArray<int32>&)> readVertices, UPrimitiveComponent* meshComponent, const FVAPrimitiveSettings& settings, const FTransform& meshTransform, bool useFlatTransmission);
	bool PassesCollisionFilter(const UPrimitiveComponent* component) const;

	// Sets the primitive's transform, adds it to the vaWorld and tracks its component's movement. Destroys it if the SDK rejects it
	bool AddBinding(FVAPrimitiveBinding binding, const TCHAR* typeName);

	void RemoveBindings(TFunctionRef<bool(const FVAPrimitiveBinding&)> predicate);
	void DestroyPrimitive(const FVAPrimitiveBinding& binding);
	VAMesh* AcquireSharedMesh(const FVAMeshKey& key, TFunctionRef<bool(TArray<FVector>&, TArray<int32>&)> readVertices, const UPrimitiveComponent* meshComponent);
	void ReleaseSharedMesh(const FVAMeshKey& key);
	static void RefreshPrimitiveTransform(const FVAPrimitiveBinding& Binding);

	void OnPrimitiveComponentMoved(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport);

	// The bounds follow the actor in the editor, and during play unless they follow the listener
	void OnRootMoved(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport);

	// Bound to the OnEndPlay of every actor that contributed primitives, so destroyed or streamed-out geometry stops affecting raytracing
	UFUNCTION()
	void OnGeometryActorEndPlay(AActor* actor, EEndPlayReason::Type endPlayReason);

};
