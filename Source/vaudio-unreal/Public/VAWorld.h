// AI-created

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SubmixEffects/AudioMixerSubmixEffectReverb.h"
#include "Sound/SoundSubmix.h"
#include "Components/SceneComponent.h"
#include "VAWorldBoundsComponent.h"
#include "Engine/EngineTypes.h"
#include "VAOneShot.h"
#include "VAWorldPrimitiveTypes.h"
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
class ALandscapeProxy;
class UMaterialInterface;
class UPhysicalMaterial;
class UBodySetup;
struct FBodyInstance;
class UVASubmixEffectDirectionalPanPreset;
class UVASubmixEffectReverbTonePreset;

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

	// The size of the world.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.0001"))
	FVector BoundsSize = FVector(30000.f, 30000.f, 30000.f);

	// Whether to remain static or follow the listener.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World")
	EVABoundsFollow BoundsFollow = EVABoundsFollow::None;

	// With BoundsFollow = Listener, how far the listener must move before the VAWorld moves to recentre the bounds on it
#if 0 // VA_UE4
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.0"))
	float BoundsUpdateDistance = 10000.0f;
#else // VA_UE4
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.0"))
	double BoundsUpdateDistance = 10000.0;
#endif // VA_UE4

	// The bounds' minimum corner, which is always the actor's location. Moving the actor moves the bounds, so a custom follow script can just move the VAWorld
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	FVector GetBoundsPosition() const { return GetActorLocation(); }

	// Whether a Position is inside or on the edge of the world bounds.
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	bool IsWithinBounds(const FVector& Position) const;

	// Whether a position is outside the world bounds, factoring in position clamping.
	bool IsOutsideBounds(const FVector& position, bool bClampPosition) const;

	// Whether a position is silenced by the world bounds, factoring in position clamping and bEmittersOutsideTheWorldAreMuffled.
	bool IsSilencedByBounds(const FVector& position, bool bClampPosition) const;

	// Set the size of the world bounds.
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetBoundsSize(const FVector& size);

	// Set the BoundsFollow property.
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetBoundsFollow(EVABoundsFollow follow);

	// Set how far the listener must move before the bounds follows. Increases BoundsSize if it's less than twice the new distance.
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetBoundsUpdateDistance(float distance);

	// If following the listener, ensure BoundsSize is large enough to accommodate BoundsUpdateDistance.
	FVector ClampBoundsSize(const FVector& size) const;

	// World bounds gizmo in the editor.
	UPROPERTY(VisibleInstanceOnly, Category = "Vercidium Audio|World", meta = (AllowPrivateAccess = "true"))
	UVAWorldBoundsComponent* WorldBounds;

	// The colour of the world in the editor.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vercidium Audio|World")
	FColor BoundsColor = FColor(223, 149, 157, 255);

	// The name displayed in the debug window and log messages. Uses the actor's name when empty.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World")
	FString WorldName;


	// --- Physics ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.0001", ClampMax = "1000.0", Delta = "0.001"))
	float MetersPerUnit = 0.01f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "1.0", ClampMax = "100000.0", Delta = "1.0"))
	float SpeedOfSound = 343.0f;

	// Scales the doppler pitch shift of moving sources and listeners. 0 turns doppler off
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.0", UIMax = "4.0"))
	float DopplerScale = 1.0f;

#if 0 // VA_UE4
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.000000001"))
	float Epsilon = 0.01f;
#else // VA_UE4
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0.000000001"))
	double Epsilon = 0.01;
#endif // VA_UE4


	// --- Air Absorption ---

	// Humidity as a percentage.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption", meta = (ClampMin = "0.0", ClampMax = "1.0", Delta = "0.01"))
	float Humidity = 0.1f;

	// Air temperature in degrees Celsius.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption", meta = (ClampMin = "-273.14", ClampMax = "1000.0", Delta = "1.0"))
	float Temperature = 26.0f;

	// Atmospheric pressure in Pascals.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption", meta = (ClampMin = "0.0001", ClampMax = "10000000.0", Delta = "10.0"))
	float Pressure = 101325.0f;

	// Whether air absorption is enabled.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption")
	bool bAirAbsorptionEnabled = true;

	// Low-frequency reference (Hz) for air absorption, reverb, and material scattering. The reverb's low shelf sits here.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption", meta = (ClampMin = "0.0001", ClampMax = "100000.0", Delta = "1.0"))
	float ReferenceFrequencyLF = 300.0f;

	// High-frequency reference (Hz) for air absorption, reverb, and material scattering. Each source's muffling low pass and the reverb's low pass are tuned so this frequency comes through at the raytraced gainHF.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|AirAbsorption", meta = (ClampMin = "0.0001", ClampMax = "100000.0", Delta = "1.0"))
	float ReferenceFrequencyHF = 4000.0f;

	// --- Reverb ---

	// One submix per grouped reverb. Must have at least 2 entries, and each one must be a different submix.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Reverb")
	TArray<USoundSubmix*> GroupedSubmixes;

	// --- Emitters ---

	// Whether emitters outside the world should be completely muffled.
	// If true, sounds are stopped when they are outside the world bounds (unless bClampPosition is on)
	// If false, they play with no reverb.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Emitters")
	bool bEmittersOutsideTheWorldAreMuffled = true;

	// Whether occlusion rays should lose energy when bouncing off the world bounds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Emitters")
	bool bOcclusionRaysLoseEnergyFromWorldBounds = false;

	// --- Threading ---

	// The number of work items to split raytracing across for load balancing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Threading", meta = (ClampMin = "1"))
	int32 WorkItemCount = 128;

	// The maximum number of background threads used for raytracing. Defaults to 0, which evaluates to the number of logical cores minus 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Threading", meta = (ClampMin = "0", UIMax = "32"))
	int32 MaximumConcurrencyLevel = 0;

	// When true, stops submitting work to background threads.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Threading")
	bool bPendingShutdown = false;

	// --- Debug ---

	// Whether to render the raytraced world to a separate debug window.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug")
	bool bRenderingEnabled = true;

	// The speed of the debug window's camera.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug", meta = (ClampMin = "0.01", ClampMax="1000"))
	float CameraSpeed = 10;

	// The size of visualisation dots in the debug window.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug", meta = (ClampMin = "0", UIMax = "10"))
	float VisualisationScale = 1;

	// Whether to sync the debug window's camera to the unreal viewport. When off, the debug window's camera is never moved by Unreal.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug")
	bool bSyncViewport = true;

	// Whether to display on-screen debug messages.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Debug")
	bool bShowDebugMessages = true;

	// --- Mode ---

	// Silences the dry path of every sound, so only reverb is audible.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World")
	bool bReverbOnly = false;

	// How many audio components are recycled for PlaySoundAtLocation, PlaySoundAttached, PlaySoundRelative and PlaySoundLeech.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|World", meta = (ClampMin = "0"))
	int32 MaxPooledAudioComponents = 64;

	// --- Debug ---

	// Exports the world, primitives, emitters and settings to a vaudio_export.va file in the project directory.
	UFUNCTION(CallInEditor, Category = "Vercidium Audio", meta = (DisplayName = "Export World"))
	void ExportWorld();

	// Exports the world, primitives, emitters and settings to a .va file. A relative Path is relative to the project directory
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	bool ExportWorldToPath(const FString& Path);

	// --- Stats ---

#if 0 // VA_UE4
	// Average milliseconds spent by the SDK on the main thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetMainThreadTime() const;

	// Average milliseconds spent by the SDK on the preparation thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetPreparationTime() const;

	// Average milliseconds spent by the SDK on the raytracing threads
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetRaytracingTime() const;

	// Average milliseconds spent by the SDK on the analysis thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetAnalysisTime() const;
#else // VA_UE4
	// Average milliseconds spent by the SDK on the main thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	double GetMainThreadTime() const;

	// Average milliseconds spent by the SDK on the preparation thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	double GetPreparationTime() const;

	// Average milliseconds spent by the SDK on the raytracing threads
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	double GetRaytracingTime() const;

	// Average milliseconds spent by the SDK on the analysis thread
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	double GetAnalysisTime() const;
#endif // VA_UE4

	// The number of grouped reverb produced by the SDK last frame
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	int32 GetGroupedReverbCount() const;

	// Get the low-frequency gain for a specific reverb preset. Returns 0 if the index is out of range
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetGroupedReverbGainLF(int32 Index) const;

	// Get the high-frequency gain for a specific reverb preset. Returns 0 if the index is out of range
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetGroupedReverbGainHF(int32 Index) const;

	// Get the decay time for a specific reverb preset. Returns 0 if the index is out of range
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio|Stats")
	float GetGroupedReverbDecayTime(int32 Index) const;

	// --- Baked geometry (shipping fallback) ---

#if WITH_EDITOR
	UFUNCTION(CallInEditor, Category = "Vercidium Audio", meta = (DisplayName = "Bake Geometry For Shipping"))
	void BakeGeometry();

	// True if BakeGeometry would now produce something different: a mesh was added, removed, swapped or edited, or its VAMeshMaterial changed.
	// Always false if nothing is baked. Only looks at loaded actors, so it's checked when the level is saved or cooked without loading World Partition cells.
	bool IsBakedGeometryStale(FString* OutReason = nullptr) const;

	// Start fetching the saved BVH data of every mesh in the loaded levels in the background, so they're in memory before Play is pressed
	void PrefetchMeshBVHs() const;

	// Move and resize the bounds to fit every static mesh, shape and landscape in the loaded, visible levels.
	// Skips components with collision disabled and unloaded World Partition cells.
	// Then insets X and Y by 1m (if possible), so rays can't travel around the level, and grows Z by 1m above and below, so the bounds cover a landscape.
	UFUNCTION(CallInEditor, Category = "Vercidium Audio", meta = (DisplayName = "Fit Bounds To Level"))
	void FitBoundsToLevel();

	// The box that FitBoundsToLevel fits to, before the inset is applied. Invalid if the level has no geometry.
	FBox GetLevelGeometryBounds() const;

	// How far to inset each side of the world bounds. X and Y: 1m on axes that are at least 3m long, else 0m. Z: always -1m, i.e. grown by 1m.
	FVector GetFitBoundsInset(const FVector& size) const;
#endif

	// One entry per static mesh + LOD whose render triangles are raytraced, shared by every placement.
	// Populated by BakeGeometry and saved with the level, and used when a cooked build has dropped the mesh's CPU render data
	UPROPERTY(VisibleAnywhere, Category = "Vercidium Audio", AdvancedDisplay)
	TArray<FVABakedMesh> BakedMeshes;

	// BVH data of every render mesh, convex hull and spline mesh, so packaged games don't build them when a mesh loads. Populated by BakeGeometry and saved with the level.
	// The key is the mesh's path and what its triangles depend on, which is the same in the editor and a packaged game
	UPROPERTY()
	TMap<FString, FVABakedMeshBVH> BakedMeshBVHs;

	const FVABakedMesh* FindBakedMesh(const UStaticMesh* mesh, int32 lod) const;

	// --- Materials ---

	// Material assets for this world. Material assets can be shared by multiple worlds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Materials")
	TArray<UVAMaterialBase*> Materials;

	// Override all materials. Removed default materials will revert to their default values. Custom materials can't be removed at runtime.
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetMaterials(const TArray<UVAMaterialBase*>& newMaterials);

	// Get the SDK ID that was assigned to a custom material. Returns 0 if it hasn't been assigned one yet.
	// Before play, it returns the ID BeginPlay will assign (1000 and up, in Materials order), so the editor bake can resolve custom materials
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	int32 GetCustomMaterialId(const UVACustomMaterial* material) const;

	// Whether the provided material asset is added to this world.
	bool HasMaterial(const UVAMaterialBase* material) const;

	// Mapping from render materials to SDK materials
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Materials")
	TMap<UMaterialInterface*, FVAMaterialChoice> RenderMaterialMap;

	// Mapping from physics materials to SDK materials
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Materials")
	TMap<UPhysicalMaterial*, FVAMaterialChoice> PhysicalMaterialMap;

	// Get the SDK material to use for the provided render material. Returns false if it is not mapped.
	bool ResolveRenderMaterial(const UMaterialInterface* material, int32& outMaterialID) const;

	// Get the SDK material to use for the provided physics material. Returns false if it is not mapped.
	bool ResolvePhysicalMaterial(const UPhysicalMaterial* material, int32& outMaterialID) const;

	// Only colliders (shape components and static mesh simple collision) whose collision object type is listed here become raytracing geometry, like Godot's VAWorld.collision_layers. Empty adds every collider
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Materials")
	TArray<TEnumAsByte<ECollisionChannel>> CollisionObjectTypes;

	// Rebuilds an actor's raytracing geometry and that of its attached children, e.g. after changing its meshes or instances
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SyncPrimitive(AActor* actor);

	// How much every landscape's collision is simplified before it's raytraced. Add a VALandscapeSettings component to a landscape to override it for that landscape. LOD N splits each side of a component into 1/2^N as many equal cells (rounded up), so 1 halves the resolution and 2 quarters it, with heights taken from the collision's surface. Neighbouring components still meet without gaps. Higher LODs use less memory. The default of 3 turns 1 m quads into roughly 8 m ones
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vercidium Audio|Geometry", meta = (ClampMin = "0", ClampMax = "7"))
	int32 LandscapeLOD = 3;

	// Changes CollisionObjectTypes during play, rebuilding every primitive
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetCollisionObjectTypes(const TArray<TEnumAsByte<ECollisionChannel>>& objectTypes);

	// Set which LOD to use for landscape meshes
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void SetLandscapeLOD(int32 lod);

	// Scan all levels and actors and add all geometry with VA materials to the raytracing simulation
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void RebuildPrimitives();

	// Get the number of primitives in the raytracing simulation
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	int32 GetPrimitiveCount() const { return PrimitiveBindings.Num(); }

	const TArray<FVAPrimitiveBinding>& GetPrimitiveBindings() const { return PrimitiveBindings; }

	// Re-adds only the mesh components using this mesh. Invoke after changing the mesh's materials
	void RefreshMeshDefaults(const UStaticMesh* mesh);

	// Re-adds only this landscape and its streaming proxies. Invoked when a VALandscapeSettings on it changes
	void RefreshLandscape(const ALandscapeProxy* landscape);

	// Get the number of distinct meshes in the raytracing simulation.
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	int32 GetSharedMeshCount() const { return SharedMeshes.Num(); }

	// Get the number of triangles in every distinct mesh.
	int32 GetSharedMeshTriangleCount() const;

	// Whether the mesh with this key used saved BVH data, rather than building its BVH when it loaded. False if it isn't loaded
	bool SharedMeshUsedSavedBVH(const FVAMeshKey& key) const;

	// Get the render triangles from a mesh component, as well as the SDK material of each triangle.
	// Returns false if the component's render triangles can't be read
	bool GetMeshRenderTriangles(UStaticMeshComponent* meshComponent, TArray<FVector>& outVertices, TArray<int32>& outTriangleMaterials) const;

	// Get the material settings for a mesh. Handles all material resolution / cascading
	bool ResolvePrimitiveSettings(const UStaticMeshComponent* meshComponent, FVAPrimitiveSettings& outSettings, bool* outInvalid = nullptr) const;

	// Get the number of triangles in every landscape component's heightmap, including holes. Used by tests to check heightmap resolution when switching LODs
	int32 GetHeightmapTriangleCount() const;

	static TArray<TWeakObjectPtr<AVAWorld>> RunningWorlds;

	// Get the VAWorld in the context object's level, once it has begun play. Every VA actor and component uses this, so none of them need a reference to it
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio", meta = (WorldContext = "WorldContextObject"))
	static AVAWorld* Find(const UObject* WorldContextObject);

	// The doppler pitch multiplier for a source at this location moving at this velocity, relative to the current listener. 1 when there's no listener
	float GetDopplerPitch(const FVector& Location, const FVector& Velocity) const;

	// Whether a source plays only its reverb: its own bReverbOnly, or this VAWorld's
	bool IsReverbOnly(bool bSourceReverbOnly) const { return bSourceReverbOnly || bReverbOnly; }

	// --- One-shot sounds ---

	// Play a sound without spawning an actor. Looping sounds are rejected with an error, as one-shots can't be stopped individually.
	// It's dropped with a warning if no VAListener has begun play, it's silenced by the world bounds, or there's no audio device
	// Needs a VAWorld that has begun play in the world context object's level.
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio", meta = (WorldContext = "WorldContextObject", AutoCreateRefTerm = "Settings"))
	static void PlaySoundAtLocation(const UObject* WorldContextObject, USoundBase* Sound, FVector Location, const FVAOneShotSettings& Settings);

	// Spawns a VASource that plays its sound once it has been raytraced. 
	// Returns the source, or null if the sound or world is missing, no VAListener has begun play, or the sound doesn't loop and is silenced by the world bounds.
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio", meta = (WorldContext = "WorldContextObject", AutoCreateRefTerm = "Settings"))
	static AVASource* SpawnSoundAtLocation(const UObject* WorldContextObject, USoundBase* Sound, FVector Location, const FVAOneShotSettings& Settings);

	// Spawns a VASource attached to a component. It follows the same bounds and listener rules as SpawnSoundAtLocation.
	// Location is an offset from the socket with KeepRelativeOffset, a world position with KeepWorldPosition, and ignored with the snap options.
	// Returns null if the sound or component is missing, no VAListener has begun play, or the sound doesn't loop and is silenced by the world bounds.
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio", meta = (AutoCreateRefTerm = "Settings"))
	static AVASource* SpawnSoundAttached(USoundBase* Sound, USceneComponent* AttachComponent, FName AttachPointName, FVector Location, EAttachLocation::Type LocationType, bool bStopWhenAttachedToDestroyed, const FVAOneShotSettings& Settings);

	// Play a sound that follows a component or socket, without spawning an actor. Looping sounds are rejected with an error, as one-shots can't be stopped individually.
	// It's raytraced separately, so it costs the same raytracing as SpawnSoundAttached. PlaySoundLeech is cheaper for many sounds on one emitter.
	// Location is an offset from the socket with KeepRelativeOffset, a world position with KeepWorldPosition, and ignored with the snap options. The sound follows the component in every mode.
	// It stops when the component is destroyed if bStopWhenAttachedToDestroyed is set, otherwise it finishes where it was.
	// Does nothing if the sound or component is missing, there's no VAWorld, no VAListener has begun play, or it's silenced by the world bounds.
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio", meta = (AutoCreateRefTerm = "Settings"))
	static void PlaySoundAttached(USoundBase* Sound, USceneComponent* AttachComponent, FName AttachPointName, FVector Location, EAttachLocation::Type LocationType, bool bStopWhenAttachedToDestroyed, const FVAOneShotSettings& Settings);

	// Play a listener-relative sound without spawning an actor. Looping sounds are rejected with an error, as one-shots can't be stopped individually.
	// It's dropped without playing if the last listener leaves while it waits, no VAListener has begun play, or there's no audio device.
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio", meta = (WorldContext = "WorldContextObject"))
	static void PlaySoundRelative(const UObject* WorldContextObject, USoundBase* Sound, float VolumeMultiplier = 1.0f, float PitchMultiplier = 1.0f);

	// Play an emitter-relative sound without spawning an actor. Looping sounds are rejected with an error, as one-shots can't be stopped individually.
	// Plays straight away if the emitter is already raytraced, else it plays when raytracing completes.
	// LocationType picks where the sound plays (see EVALeechLocation), e.g. one emitter in the middle of a room can play sounds anywhere in it. The muffling and reverb always come from the emitter's position.
	// Does nothing if the sound or emitter is missing, the emitter is a listener, no VAListener has begun play, the emitter is silenced by world bounds, or there's no audio device.
	// bCullWhenOutOfRange works like FVAOneShotSettings::bCullWhenOutOfRange.
	// Velocity is how fast the sound is moving, in world units per second, for the doppler effect. It doesn't move the sound.
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	static void PlaySoundLeech(USoundBase* Sound, AVAEmitter* Emitter, EVALeechLocation LocationType = EVALeechLocation::EmitterPosition, FVector Location = FVector::ZeroVector, float VolumeMultiplier = 1.0f, float PitchMultiplier = 1.0f, USoundAttenuation* AttenuationSettings = nullptr, bool bCullWhenOutOfRange = true, FVector Velocity = FVector::ZeroVector);

	// Get the number of sounds started by PlaySoundAtLocation, PlaySoundAttached, PlaySoundRelative and PlaySoundLeech
	int32 GetOneShotCount() const { return OneShots.Num(); }

	const TArray<FVAOneShot>& GetOneShots() const { return OneShots; }

	// Get the number of idle one-shot audio components waiting to be reused
	int32 GetPooledAudioComponentCount() const { return AudioComponentPool.Num(); }

	// Stop and drop every sound started by PlaySoundAtLocation, PlaySoundAttached, PlaySoundRelative and PlaySoundLeech
	UFUNCTION(BlueprintCallable, Category = "Vercidium Audio")
	void StopOneShots();

	// --- Internal API used by emitters ---

	void InitializeVAWorld();

	// Reposition and resize WorldBounds from GetBoundsPosition() and BoundsSize
	void RefreshWorldBounds();

	// Update the vaWorld with the latest properties
	void UpdateVAWorld();

	VAWorld* GetVAWorld() const { return World; }
	USoundSubmix* GetGroupedSubmix(int32 Index) const;
	USubmixEffectReverbPreset* GetGroupedReverbPreset(int32 Index) const;

	// The tone effect after the grouped reverb's plate, for its own HF and LF
	UVASubmixEffectReverbTonePreset* GetGroupedReverbTonePreset(int32 Index) const;

	// The pan last pushed to this grouped reverb's submix, from -1 (left) to 1 (right) relative to the player's audio listener
	float GetGroupedReverbPan(int32 Index) const;

	// The level and low pass last pushed to this grouped reverb's submix output: the relative gainLF and gainHF, or 1 and gainHF / gainLF when the sends are scaled by gainLF instead (see VA_REVERB_GAIN_ON_OUTPUT)
	float GetGroupedReverbOutputGainLF(int32 Index) const;
	float GetGroupedReverbOutputGainHF(int32 Index) const;

	// The distance gain last pushed to this grouped reverb's submix output: the average distance attenuation of the sounds playing into it, kept while nothing is
	float GetGroupedReverbDistanceGain(int32 Index) const;

	// Called each tick by every sound playing into a grouped reverb, with its distance attenuation. Sends are pre distance attenuation, so the average is applied to the grouped reverb's output instead
	void ReportGroupedReverbDistanceAttenuation(int32 Index, float Attenuation) const;

	int32 GetGroupedReverbPresetCount() const { return GroupedReverbPresets.Num(); }
	int32 GetMaximumGroupedReverbCount() const { return GroupedSubmixes.Num(); }

	// Add a non-listener emitter to the vaWorld. It automatically becomes a target of the current listener, whichever of the two begins play first.
	// Returns false and logs the reason if the SDK rejected it
	bool RegisterEmitter(AVAEmitter* emitter);
	void UnregisterEmitter(AVAEmitter* emitter);

	// Calls vaWorldAddEmitter on the emitter's handle. Returns false and logs the reason if the SDK rejected it
	bool AddEmitterToWorld(AVAEmitter* emitter);

	// For a handle with no actor. name is only used in errors
	bool AddEmitterToWorld(VAEmitter* handle, const FString& name);


	// Removes an emitter or one-shot's handle from the vaWorld once its owner is done with it. This VAWorld then owns the handle, and destroys it once the SDK invokes OnRemoved (after the in-flight results, and the reverb tail if it's kept alive).
	// bAlreadyRemoved skips the removal, for a handle already in its final removal
	void ReleaseEmitterHandle(VAEmitter* handle, const FString& name, bool bAlreadyRemoved = false);

	// Every listener in the world shares one SDK emitter. The first listener creates it, and it swaps to the current listener so targets stay connected.
	// Returns false if the SDK rejected the first listener's handle
	bool RegisterListener(AVAListener* listener);

	// Unregister a listener and promotes the first remaining listener if it was current.
	void UnregisterListener(AVAListener* listener);

	bool SetCurrentListener(AVAListener* listener);

	// Hands the shared handle to another listener.
	void ReleaseCurrentListener(AVAListener* listener);

	// The current listener
	UFUNCTION(BlueprintPure, Category = "Vercidium Audio")
	AVAListener* GetCurrentListener() const { return CurrentListener; }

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

	// Sends the actor's location to the SDK as the bounds' minimum corner, and moves the bounds box
	void PushBoundsPosition();

	// With BoundsFollow = Listener, moves the actor so the bounds are centred on the current listener, once it's BoundsUpdateDistance away or straight away with bForce. Does nothing with no current listener
	void FollowListener(bool bForce);

	void ReclampBoundsSize();

	// Transient: populated in BeginPlay from NewObject() and must never be saved into the level —
	// saving these as real exports corrupts the package (they don't round-trip through a reload).
	UPROPERTY(Transient)
	TArray<USubmixEffectReverbPreset*> GroupedReverbPresets;

	UPROPERTY(Transient)
	TArray<UVASubmixEffectReverbTonePreset*> GroupedReverbTonePresets;

	UPROPERTY(Transient)
	TArray<UVASubmixEffectDirectionalPanPreset*> GroupedReverbPanPresets;

	// The sum and count of the distance attenuations reported since the last UpdateGroupedReverbDistanceGains, per grouped reverb
	mutable TArray<float> GroupedReverbAttenuationSums;
	mutable TArray<int32> GroupedReverbAttenuationCounts;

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
	AVAListener* CurrentListener = nullptr;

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

	// A pooled or new component reset for the sound: 2D with no location, otherwise 3D at the location, attached to attachParent (or its socket) if set. Null with no audio device, or with cullWhenOutOfRange if a short sound starts out of range of every listener
	UAudioComponent* AcquireOneShotComponent(USoundBase* sound, USoundAttenuation* attenuation, const FVector* location, bool cullWhenOutOfRange, USceneComponent* attachParent = nullptr, FName attachPointName = NAME_None);

	// Stops it, and keeps it for reuse unless the pool is full
	void ReleaseOneShotComponent(UAudioComponent* component);

	void StartRelativeOneShot(USoundBase* sound, float volumeMultiplier, float pitchMultiplier);
	void StartLeechOneShot(USoundBase* sound, AVAEmitter* emitter, const FVector& location, float volumeMultiplier, float pitchMultiplier, USoundAttenuation* attenuation, bool cullWhenOutOfRange, const FVector& velocity);
	// A new one-shot with its own SDK emitter at the location, targeted by the listener. function names it in warnings and the debug window. Null if it can't start
	FVAOneShot* AddHandleOneShot(const TCHAR* function, USoundBase* sound, const FVector& location, const FVAOneShotSettings& settings, bool raytraceOnce);

	void StartLocationOneShot(USoundBase* sound, const FVector& location, const FVAOneShotSettings& settings);
	void StartAttachedOneShot(USoundBase* sound, const FVector& location, const FVAOneShotSettings& settings, USceneComponent* attachParent, FName attachPointName, bool stopWhenAttachedToDestroyed);

	// A new one-shot with the world's dry output state
	FVAOneShot& AddOneShot(float volumeMultiplier, float pitchMultiplier, const FVector& velocity);

	// Parks the component until the results are ready, or plays it straight away if they already are
	void WaitToPlayOneShot(FVAOneShot& oneShot, UAudioComponent* component);

	bool IsOneShotReady(const FVAOneShot& oneShot) const;
	bool IsOneShotSilencedByBounds(const FVAOneShot& oneShot) const;
	void ApplyOneShotResults(FVAOneShot& oneShot);
	void ApplyOneShotDoppler(FVAOneShot& oneShot);
	void PlayPendingOneShot(FVAOneShot& oneShot);

	// Moves an attached one-shot's SDK emitter to its parent. False if the parent was destroyed and it should stop with it
	bool FollowAttachParent(FVAOneShot& oneShot);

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

	// ResolveSlotMaterial's result per render material, and ResolveBodyMaterial's per physical material, INDEX_NONE for no match. Only filled during play (Materials can still change the custom IDs before it), and cleared by ClearMaterialCache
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

	// With bSyncViewport, moves the debug window's camera to the level editor viewport (Simulate) or the player camera / current listener
	void SyncDebugCamera();

	void ShowDebugMessages();
	// Pushes the listener and grouped reverb to their submixes
	void OnReverbUpdated();

	// Pushes the average distance attenuation reported to each grouped reverb to its output, then starts a new average
	void UpdateGroupedReverbDistanceGains();

	// Whether the listener is raytracing anything in this grouped reverb, i.e. not only suspended or removed emitters
	bool IsGroupedReverbHeard(int32 index) const;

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

	// The LOD of the landscape's VALandscapeSettings, or else this world's LandscapeLOD
	int32 ResolveLandscapeLOD(const ALandscapeProxy* landscape) const;

	// Removes these components' primitives and adds them again with their current settings
	void RefreshComponents(const TArray<USceneComponent*>& affected);

	// The actor and every actor attached below it
	static void CollectActorTree(AActor* actor, TSet<AActor*>& tree);

	void AddShapePrimitive(UShapeComponent* shape, const FVAPrimitiveSettings& settings);
	void AddStaticMeshPrimitives(UStaticMeshComponent* meshComponent, const FVAPrimitiveSettings& settings, const FTransform& meshTransform);
	void AddLandscapePrimitive(ULandscapeHeightfieldCollisionComponent* landscapeComponent, const FVAPrimitiveSettings& settings);
	// Fills one material per triangle, from the material of each triangle's slot in key.SlotMaterials. Left empty if every triangle uses the primitive's material. Returns false if there are no render triangles, warning if the mesh has no render data or bake
	bool ReadRenderTriangles(UStaticMesh* staticMesh, const FVAMeshKey& key, TArray<FVector>& outVertices, TArray<int32>& outTriangleMaterials) const;

	// The triangles of the mesh with this key, as they're raytraced. bodySetup is the simple collision a convex hull is in, and isn't used for render triangles
	bool ReadMeshTriangles(UStaticMesh* staticMesh, const FVAMeshKey& key, const UBodySetup* bodySetup, TArray<FVector>& outVertices, TArray<int32>& outTriangleMaterials) const;

#if WITH_EDITOR
	// Called with a component, its audio mesh, the key of a mesh it adds, and the simple collision if that mesh is a convex hull, else null
	using FVAMeshVisitor = TFunctionRef<void(UStaticMeshComponent*, UStaticMesh*, const FVAMeshKey&, const UBodySetup*)>;

	// Visits every mesh the actor adds with AddStaticMeshPrimitives. Render triangles are visited even if every slot is ignored
	void ForEachMeshOnActor(AActor* actor, FVAMeshVisitor visit) const;

	// Visits every mesh in every loaded actor, including those in sublevels hidden in the editor. With loadAll, level instances that aren't loaded are loaded for the call and unloaded after, and so is every World Partition actor
	void ForEachMeshInLevels(bool loadAll, FVAMeshVisitor visit) const;
#endif

	// The render triangles' key, or false if every slot is ignored
	static bool MakeRenderMeshKey(UStaticMesh* staticMesh, const FVAPrimitiveSettings& settings, FVAMeshKey& outKey);

	// geometryKey identifies the triangles, and the permeation material from settings is added to it. readVertices is only called when no placement of this mesh exists yet. It fills the triangle list in mesh space and optionally one SDK material per triangle (empty for none), or returns false if there is none
	bool AddMeshPrimitive(const FVAMeshKey& geometryKey, TFunctionRef<bool(TArray<FVector>&, TArray<int32>&)> readVertices, UPrimitiveComponent* meshComponent, const FVAPrimitiveSettings& settings, const FTransform& meshTransform, bool useFlatTransmission);
	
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
