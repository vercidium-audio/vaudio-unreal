// AI-created

#include "VAWorld.h"
#include "VAEngineCompat.h"
#include "VAWorldSubsystem.h"
#include "VASubmixEffectDirectionalPan.h"
#include "VAEmitter.h"
#include "VASource.h"
#include "VASourceRelative.h"
#include "VASourceLeech.h"
#include "VASourceAmbient.h"
#include "VAListener.h"
#include "VAMaterial.h"
#include "VAReverbConversion.h"
#include "VASubmixSend.h"
#include "VAConstants.h"
#include "VAEmitterHandle.h"
#include "VAEditorSprite.h"
#include "VALog.h"
#include "VaudioUnrealModule.h"

#include "EngineUtils.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundAttenuation.h"
#include "HAL/IConsoleManager.h"
#include "Components/BillboardComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Materials/MaterialInstance.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "AudioMixerBlueprintLibrary.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameViewportClient.h"
#include "Misc/Paths.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "UnrealClient.h"

#if WITH_EDITOR
#include "Editor.h"
#include "LevelEditorViewport.h"
#endif

extern "C" {
#include "vaudio.h"
}


// List of worlds used by Material assets to reverse-lookup the world(s) they belong to
TArray<TWeakObjectPtr<AVAWorld>> AVAWorld::RunningWorlds;

TMap<VAEmitter*, AVAWorld*> AVAWorld::OrphanedEmitters;

void AVAWorld::OnReverbUpdatedTrampoline(VAWorld* world)
{
	if (AVAWorld* self = static_cast<AVAWorld*>(vaWorldGetUserData(world)))
	{
		self->OnReverbUpdated();
		self->RaytraceCount++;
	}
}

AVAWorld::AVAWorld()
{
	PrimaryActorTick.bCanEverTick = true;

	// Allow components to be attached to this VAWorld
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// Display the world bounds in the editor via a component
	WorldBounds = CreateDefaultSubobject<UVAWorldBoundsComponent>(TEXT("WorldBounds"));
	WorldBounds->SetupAttachment(Root);
	WorldBounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WorldBounds->SetGenerateOverlapEvents(false);
	WorldBounds->SetHiddenInGame(true);

	// The box stays axis-aligned and unscaled whatever the actor's rotation and scale, so RefreshWorldBounds places it in world space
	WorldBounds->SetUsingAbsoluteLocation(true);
	WorldBounds->SetUsingAbsoluteRotation(true);
	WorldBounds->SetUsingAbsoluteScale(true);

#if WITH_EDITORONLY_DATA
	if (UBillboardComponent* sprite = CreateEditorOnlyDefaultSubobject<UBillboardComponent>(TEXT("Sprite")))
	{
		sprite->SetupAttachment(Root);
		VASetEditorSprite(sprite, GetClass());
	}
#endif

	Root->TransformUpdated.AddUObject(this, &AVAWorld::OnRootMoved);
}

void AVAWorld::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	RefreshWorldBounds();
}

void AVAWorld::RefreshWorldBounds()
{
	// Convert min corner + size to location + extent
	WorldBounds->SetWorldLocation(GetBoundsPosition() + BoundsSize * 0.5f);
	WorldBounds->SetBoxExtent(BoundsSize * 0.5f);

	if (WorldBounds->ShapeColor != BoundsColor)
	{
		WorldBounds->ShapeColor = BoundsColor;
		WorldBounds->MarkRenderStateDirty();
	}
}

void AVAWorld::OnRootMoved(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	PushBoundsPosition();
}

void AVAWorld::PushBoundsPosition()
{
	if (World)
		vaWorldSetPositionUnreal(World, GetActorLocation());

	RefreshWorldBounds();
}

bool AVAWorld::IsWithinBounds(const FVector& Position) const
{
	const FVector min = GetActorLocation();
	const FVector max = min + BoundsSize;
	return Position.X >= min.X && Position.Y >= min.Y && Position.Z >= min.Z && Position.X <= max.X && Position.Y <= max.Y && Position.Z <= max.Z;
}

bool AVAWorld::IsOutsideBounds(const FVector& position, bool bClampPosition) const
{
	// A clamped emitter is raytraced from inside the bounds
	return !bClampPosition && !IsWithinBounds(position);
}

bool AVAWorld::IsSilencedByBounds(const FVector& position, bool bClampPosition) const
{
	// With the setting off the SDK hears an outside emitter clearly
	return bEmittersOutsideTheWorldAreMuffled && IsOutsideBounds(position, bClampPosition);
}

// Unreal's audio components have no velocity, so doppler is applied through their pitch
float AVAWorld::GetDopplerPitch(const FVector& Location, const FVector& Velocity) const
{
	if (!CurrentListener || DopplerScale <= 0.0f)
		return 1.0f;

	// In world units per second, like the velocities
	const float speedOfSound = SpeedOfSound / FMath::Max(0.0001f, MetersPerUnit);

	// Kept below the speed of sound, where the pitch would be infinite or 0
	const float maxSpeed = speedOfSound * 0.95f;
	const FVector direction = (CurrentListener->GetActorLocation() - Location).GetSafeNormal();
	const float sourceSpeed = FMath::Min(static_cast<float>(FVector::DotProduct(Velocity, direction)) * DopplerScale, maxSpeed);
	const float listenerSpeed = FMath::Min(static_cast<float>(FVector::DotProduct(CurrentListener->Velocity, direction)) * DopplerScale, maxSpeed);

	return (speedOfSound - listenerSpeed) / (speedOfSound - sourceSpeed);
}

void AVAWorld::FollowListener(bool bForce)
{
	if (!World || BoundsFollow != EVABoundsFollow::Listener || !CurrentListener)
		return;

	const FVector target = CurrentListener->GetActorLocation() - BoundsSize * 0.5;
	const FVector location = GetActorLocation();

	// OnRootMoved pushes the new location to the SDK
	if (target != location && (bForce || FVector::DistSquared(target, location) >= FMath::Square(BoundsUpdateDistance)))
		SetActorLocation(target);
}

FVector AVAWorld::ClampBoundsSize(const FVector& size) const
{
	if (BoundsFollow != EVABoundsFollow::Listener)
		return size;

	return size.ComponentMax(FVector(BoundsUpdateDistance * 2.0f));
}

void AVAWorld::ReclampBoundsSize()
{
	if (ClampBoundsSize(BoundsSize) != BoundsSize)
		SetBoundsSize(BoundsSize);
}

void AVAWorld::SetBoundsSize(const FVector& size)
{
	BoundsSize = ClampBoundsSize(size);
	RefreshWorldBounds();

	if (!World)
		return;

	vaWorldSetSizeUnreal(World, BoundsSize);

	// Stay centred on the listener, where a fixed box keeps its minimum corner
	FollowListener(true);
}

void AVAWorld::SetBoundsFollow(EVABoundsFollow follow)
{
	BoundsFollow = follow;
	ReclampBoundsSize();
	FollowListener(true);
}

void AVAWorld::SetBoundsUpdateDistance(float distance)
{
	BoundsUpdateDistance = FMath::Max(0.0f, distance);
	ReclampBoundsSize();
}

// Logs an error naming the property when the SDK rejects its value, instead of silently keeping the previous one
#define VA_SET_WORLD_SETTING(Setter, SdkValue, Name, Value) { VAResult result = Setter(World, SdkValue); if (result != VA_SUCCESS && result != VA_UNCHANGED) VA_ERROR_NAMED_RESULT(result, TEXT("Failed to set %s to %s, so the previous value is kept."), TEXT(Name), *LexToString(Value)); }

void AVAWorld::UpdateVAWorld()
{
	vaWorldSetName(World, TCHAR_TO_UTF8(*(WorldName.IsEmpty() ? VAActorName(this) : WorldName)));

	// Rendering
	vaWorldSetRenderingEnabled(World, bRenderingEnabled);
	vaWorldSetCameraSpeed(World, CameraSpeed);
	vaWorldSetVisualisationScale(World, VisualisationScale);

	// World bounds. BoundsUpdateDistance can be written directly from Blueprint, so clamp again here
	BoundsSize = ClampBoundsSize(BoundsSize);
	vaWorldSetSizeUnreal(World, BoundsSize);
	PushBoundsPosition();
	FollowListener(true);

	// World config
	VA_SET_WORLD_SETTING(vaWorldSetInverseSpeedOfSound, 1.0f / FMath::Max(0.0001f, SpeedOfSound), "SpeedOfSound", SpeedOfSound);
	VA_SET_WORLD_SETTING(vaWorldSetMetersPerUnit, FMath::Max(0.0001f, MetersPerUnit), "MetersPerUnit", MetersPerUnit);
	VA_SET_WORLD_SETTING(vaWorldSetEpsilon, Epsilon, "Epsilon", Epsilon);
	vaWorldSetEmittersOutsideTheWorldAreMuffled(World, bEmittersOutsideTheWorldAreMuffled);
	vaWorldSetOcclusionRaysLoseEnergyFromWorldBounds(World, bOcclusionRaysLoseEnergyFromWorldBounds);

	// Threading
	vaWorldSetWorkItemCount(World, FMath::Max(1, WorkItemCount));
	int32 concurrencyLevel = MaximumConcurrencyLevel > 0 ? MaximumConcurrencyLevel : FMath::Max(1, FPlatformMisc::NumberOfCoresIncludingHyperthreads() - 1);
	vaWorldSetMaximumConcurrencyLevel(World, concurrencyLevel);
	vaWorldSetPendingShutdown(World, bPendingShutdown);

	// Air absorption
	VA_SET_WORLD_SETTING(vaWorldSetReferenceFrequencyLF, ReferenceFrequencyLF, "ReferenceFrequencyLF", ReferenceFrequencyLF);
	VA_SET_WORLD_SETTING(vaWorldSetReferenceFrequencyHF, ReferenceFrequencyHF, "ReferenceFrequencyHF", ReferenceFrequencyHF);

	if (bAirAbsorptionEnabled)
	{
		VA_SET_WORLD_SETTING(vaWorldSetAirAbsorptionHumidity, Humidity, "Humidity", Humidity);
		VA_SET_WORLD_SETTING(vaWorldSetAirAbsorptionTemperature, Temperature, "Temperature", Temperature);
		VA_SET_WORLD_SETTING(vaWorldSetAirAbsorptionPressure, Pressure, "Pressure", Pressure);
	}
	else
	{
		vaWorldSetAirAbsorption(World, nullptr);
	}
}

#undef VA_SET_WORLD_SETTING

#if WITH_EDITOR
bool UVAWorldBoundsComponent::CanEditChange(const FProperty* InProperty) const
{
	// Grey out the readonly Box Extents fields
	static const FName BoxExtentPropertyName(TEXT("BoxExtent"));

	if (InProperty && InProperty->GetFName() == BoxExtentPropertyName)
		return false;

	return Super::CanEditChange(InProperty);
}

void AVAWorld::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	FName memberName = VAMemberPropertyName(PropertyChangedEvent);

	if (memberName == GET_MEMBER_NAME_CHECKED(AVAWorld, BoundsSize) || memberName == GET_MEMBER_NAME_CHECKED(AVAWorld, BoundsFollow) || memberName == GET_MEMBER_NAME_CHECKED(AVAWorld, BoundsUpdateDistance))
		BoundsSize = ClampBoundsSize(BoundsSize);

	// Unlike the vaWorldSet* calls below, the box should reflect BoundsSize even before BeginPlay (or after EndPlay), since World is null until then
	RefreshWorldBounds();

	// Ignore edits before pressing Play
	if (!World)
		return;

	UpdateVAWorld();

	if (memberName == GET_MEMBER_NAME_CHECKED(AVAWorld, CollisionObjectTypes) || memberName == GET_MEMBER_NAME_CHECKED(AVAWorld, LandscapeLOD) || memberName == GET_MEMBER_NAME_CHECKED(AVAWorld, RenderMaterialMap) || memberName == GET_MEMBER_NAME_CHECKED(AVAWorld, PhysicalMaterialMap))
		RebuildPrimitives();
	else if (memberName == GET_MEMBER_NAME_CHECKED(AVAWorld, Materials) && SyncMaterials())
		RebuildPrimitives();
}
#endif

void AVAWorld::BeginPlay()
{
	Super::BeginPlay();

	UVAWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UVAWorldSubsystem>();

	if (!subsystem)
		return;

	if (!FVaudioUnrealModule::EnsureSdkLoaded())
	{
		VA_ERROR_NAMED(TEXT("Is disabled, as the Vercidium Audio SDK failed to load. Check the log for the reason."));
		SetActorTickEnabled(false);
		return;
	}

	if (AVAWorld* existing = subsystem->GetVAWorld())
	{
		VA_ERROR_NAMED(TEXT("Is ignored, as '%s' is already the VAWorld in this level. A level can only have one VAWorld."), *VAActorName(existing));
		SetActorTickEnabled(false);
		return;
	}

	RunningWorlds.Add(this);

	InitializeVAWorld();

	// Streamed sublevels, World Partition cells and level instances add their geometry once their level is added
	LevelAddedToWorldHandle = FWorldDelegates::LevelAddedToWorld.AddUObject(this, &AVAWorld::OnLevelAddedToWorld);

	// Actors that began play before this one join it now
	subsystem->RegisterWorld(this);

	// Geometry is every mesh with a VAMeshMaterial, in the loaded levels and spawned later
	ActorSpawnedHandle = GetWorld()->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &AVAWorld::OnActorSpawned));
	AddWorldGeometry();
}

AVAWorld* AVAWorld::Find(const UObject* WorldContextObject)
{
	UWorld* world = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	UVAWorldSubsystem* subsystem = world ? world->GetSubsystem<UVAWorldSubsystem>() : nullptr;
	return subsystem ? subsystem->GetVAWorld() : nullptr;
}

// Without a listener a one-shot never becomes ready (a relative one waits for its reverb), and one may never begin play, so it's dropped rather than left waiting. One silenced by the bounds would never be heard, so it isn't created either, unless it's a looping VASource, which waits for the bounds (an actor-free one-shot is removed when it's silenced)
static bool VACanStartOneShot(const AVAWorld* audioWorld, const TCHAR* function, USoundBase* sound, const FVector& position, bool bClampPosition, bool bWaitsForBounds)
{
	if (!audioWorld || !audioWorld->GetCurrentListener())
	{
		VA_WARN(TEXT("%s was dropped, as there's no VAListener that has begun play. One-shots don't wait for a listener"), function);
		return false;
	}

	if (!bWaitsForBounds && audioWorld->IsSilencedByBounds(position, bClampPosition))
	{
		VA_WARN(TEXT("%s of '%s' was dropped, as it's outside the VAWorld's bounds. Only a looping VASource waits for them"), function, *sound->GetName());
		return false;
	}

	return true;
}

static AVASource* VASpawnOneShot(const TCHAR* function, UWorld* world, USoundBase* sound, const FVector& location, const FVAOneShotSettings& settings, bool raytraceOnce)
{
	if (!VACanStartOneShot(AVAWorld::Find(world), function, sound, location, GetDefault<AVASource>()->bClampPosition, sound->IsLooping()))
		return nullptr;

	FActorSpawnParameters spawnParameters;
	spawnParameters.bDeferConstruction = true;
	spawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Never saved, e.g. when spawned while simulating in the editor
	spawnParameters.ObjectFlags |= RF_Transient;

	const FTransform transform(location);
	AVASource* source = world->SpawnActor<AVASource>(AVASource::StaticClass(), transform, spawnParameters);

	if (!source)
		return nullptr;

	source->SourceSound = sound;
	source->bAutoPlay = true;
	source->bRaytraceOnce = raytraceOnce;
	source->MarkSpawnedAsOneShot();

	source->VolumeMultiplier = settings.VolumeMultiplier;
	source->PitchMultiplier = settings.PitchMultiplier;
	source->Velocity = settings.Velocity;
	source->AttenuationSettings = settings.AttenuationSettings;

	source->ReverbRayCount = settings.ReverbRayCount;
	source->ReverbBounceCount = settings.ReverbBounceCount;
	source->ReverbEnergyCap = settings.ReverbEnergyCap;
	source->MinimumReverbEnergy = settings.MinimumReverbEnergy;
	source->MaxVolume = settings.MaxVolume;
	source->MaxEchogramTime = settings.MaxEchogramTime;
	source->EchogramGranularity = settings.EchogramGranularity;
	source->bAffectsGroupedReverb = settings.bAffectsGroupedReverb;
	source->bKeepReverbTailAlive = settings.bKeepReverbTailAlive;
	source->bUseListenerReverb = settings.bUseListenerReverb;

	source->OcclusionEnergyCap = settings.OcclusionEnergyCap;
	source->PermeationEnergyCap = settings.PermeationEnergyCap;

	source->bClusteringEnabled = settings.bClusteringEnabled;
	source->ClusteringDistance = settings.ClusteringDistance;

	source->Type = settings.Type;

	source->FinishSpawning(transform);
	return source;
}

// A Play* sound can't be stopped on its own and is only released when it finishes, so a looping one would play forever
static bool VARejectLooping(const TCHAR* function, USoundBase* sound, const TCHAR* alternative)
{
	if (!sound->IsLooping())
		return false;

	VA_ERROR(TEXT("%s rejected '%s', as it loops, so it would never finish. Use %s for looping sounds"), function, *sound->GetName(), alternative);
	return true;
}

void AVAWorld::PlaySoundAtLocation(const UObject* WorldContextObject, USoundBase* Sound, FVector Location, const FVAOneShotSettings& Settings)
{
	AVAWorld* audioWorld = Find(WorldContextObject);

	if (!Sound || !audioWorld)
	{
		VA_WARN(TEXT("PlaySoundAtLocation needs a sound, and a VAWorld that has begun play in the world context object's level"));
		return;
	}

	if (VARejectLooping(TEXT("PlaySoundAtLocation"), Sound, TEXT("SpawnSoundAtLocation")))
		return;

	audioWorld->StartLocationOneShot(Sound, Location, Settings);
}

AVASource* AVAWorld::SpawnSoundAtLocation(const UObject* WorldContextObject, USoundBase* Sound, FVector Location, const FVAOneShotSettings& Settings)
{
	UWorld* world = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;

	if (!Sound || !world)
	{
		VA_WARN(TEXT("SpawnSoundAtLocation needs a sound and a world context object that's in a world"));
		return nullptr;
	}

	return VASpawnOneShot(TEXT("SpawnSoundAtLocation"), world, Sound, Location, Settings, Settings.bRaytraceOnce);
}

static FVector VAAttachedLocation(const USceneComponent* component, FName attachPointName, const FVector& location, EAttachLocation::Type locationType)
{
	const FTransform socket = component->GetSocketTransform(attachPointName);

	switch (locationType)
	{
		case EAttachLocation::KeepWorldPosition:
			return location;

		case EAttachLocation::KeepRelativeOffset:
			return socket.TransformPosition(location);

		default:
			return socket.GetLocation();
	}
}

AVASource* AVAWorld::SpawnSoundAttached(USoundBase* Sound, USceneComponent* AttachComponent, FName AttachPointName, FVector Location, EAttachLocation::Type LocationType, bool bStopWhenAttachedToDestroyed, const FVAOneShotSettings& Settings)
{
	UWorld* world = AttachComponent ? AttachComponent->GetWorld() : nullptr;

	if (!Sound || !world)
	{
		VA_WARN(TEXT("SpawnSoundAttached needs a sound and a component to attach it to"));
		return nullptr;
	}

	const FVector worldLocation = VAAttachedLocation(AttachComponent, AttachPointName, Location, LocationType);

	// An attached sound moves, so it keeps raytracing
	AVASource* source = VASpawnOneShot(TEXT("SpawnSoundAttached"), world, Sound, worldLocation, Settings, false);

	if (!source)
		return nullptr;

	source->AttachToComponent(AttachComponent, FAttachmentTransformRules::KeepWorldTransform, AttachPointName);

	if (bStopWhenAttachedToDestroyed)
		source->DestroyWithComponent(AttachComponent);

	return source;
}

void AVAWorld::PlaySoundAttached(USoundBase* Sound, USceneComponent* AttachComponent, FName AttachPointName, FVector Location, EAttachLocation::Type LocationType, bool bStopWhenAttachedToDestroyed, const FVAOneShotSettings& Settings)
{
	AVAWorld* audioWorld = Find(AttachComponent);

	if (!Sound || !audioWorld)
	{
		VA_WARN(TEXT("PlaySoundAttached needs a sound, a component to attach it to, and a VAWorld that has begun play in the component's level"));
		return;
	}

	if (VARejectLooping(TEXT("PlaySoundAttached"), Sound, TEXT("SpawnSoundAttached")))
		return;

	audioWorld->StartAttachedOneShot(Sound, VAAttachedLocation(AttachComponent, AttachPointName, Location, LocationType), Settings, AttachComponent, AttachPointName, bStopWhenAttachedToDestroyed);
}

void AVAWorld::PlaySoundRelative(const UObject* WorldContextObject, USoundBase* Sound, float VolumeMultiplier, float PitchMultiplier)
{
	AVAWorld* audioWorld = Find(WorldContextObject);

	if (!Sound || !audioWorld)
	{
		VA_WARN(TEXT("PlaySoundRelative needs a sound, and a VAWorld that has begun play in the world context object's level"));
		return;
	}

	if (VARejectLooping(TEXT("PlaySoundRelative"), Sound, TEXT("a VASourceRelative")))
		return;

	audioWorld->StartRelativeOneShot(Sound, VolumeMultiplier, PitchMultiplier);
}

static FVector VALeechLocation(const AVAEmitter* emitter, EVALeechLocation locationType, const FVector& location)
{
	switch (locationType)
	{
		case EVALeechLocation::LocalOffset:
			return emitter->GetActorTransform().TransformPosition(location);

		case EVALeechLocation::WorldPosition:
			return location;

		default:
			return emitter->GetActorLocation();
	}
}

void AVAWorld::PlaySoundLeech(USoundBase* Sound, AVAEmitter* Emitter, EVALeechLocation LocationType, FVector Location, float VolumeMultiplier, float PitchMultiplier, USoundAttenuation* AttenuationSettings, bool bCullWhenOutOfRange, FVector Velocity)
{
	if (!Sound || !IsValid(Emitter))
	{
		VA_WARN(TEXT("PlaySoundLeech needs a sound and an emitter to leech"));
		return;
	}

	if (Emitter->IsA<AVAListener>())
	{
		VA_WARN(TEXT("PlaySoundLeech can't leech the listener '%s', which has no muffling result. Use PlaySoundRelative instead"), *VAActorName(Emitter));
		return;
	}

	// The emitter may not have joined its VAWorld yet
	AVAWorld* audioWorld = Emitter->GetAudioWorld() ? Emitter->GetAudioWorld() : Find(Emitter);

	if (!audioWorld)
	{
		VA_WARN(TEXT("PlaySoundLeech needs a VAWorld that has begun play in the emitter '%s''s level"), *VAActorName(Emitter));
		return;
	}

	if (VARejectLooping(TEXT("PlaySoundLeech"), Sound, TEXT("a VASourceLeech")))
		return;

	audioWorld->StartLeechOneShot(Sound, Emitter, VALeechLocation(Emitter, LocationType, Location), VolumeMultiplier, PitchMultiplier, AttenuationSettings, bCullWhenOutOfRange, Velocity);
}

// Mirrors FAudioDevice::CreateComponent, which doesn't create short sounds that start out of range of every listener
static bool VAIsAudible(FAudioDevice* audioDevice, UWorld* world, USoundBase* sound, const FVector& location, USoundAttenuation* attenuation)
{
	static IConsoleVariable* maxLengthCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("au.SoundDistanceOptimizationLength"));
	const float maxLength = maxLengthCVar ? maxLengthCVar->GetFloat() : 1.0f;

	if (sound->GetDuration() > FMath::Max(0.0f, maxLength))
		return true;

	const FSoundAttenuationSettings* attenuationSettings = attenuation ? &attenuation->Attenuation : sound->GetAttenuationSettingsToApply();
	float maxDistance = 0.0f;
	float focusFactor = 0.0f;
	audioDevice->GetMaxDistanceAndFocusFactor(sound, world, location, attenuationSettings, maxDistance, focusFactor);
	return audioDevice->SoundIsAudible(sound, world, location, attenuationSettings, maxDistance, focusFactor);
}

UAudioComponent* AVAWorld::AcquireOneShotComponent(USoundBase* sound, USoundAttenuation* attenuation, const FVector* location, bool cullWhenOutOfRange, USceneComponent* attachParent, FName attachPointName)
{
	UWorld* world = GetWorld();
	FAudioDevice* audioDevice = world->GetAudioDeviceRaw();

	// Raytracing doesn't need the sound, so having no audio device (e.g. -nosound) isn't worth a warning
	if (!audioDevice || !world->bAllowAudioPlayback)
		return nullptr;

	if (location && cullWhenOutOfRange && !VAIsAudible(audioDevice, world, sound, *location, attenuation))
		return nullptr;

	UAudioComponent* component = nullptr;

	// Destroyed by the user or with its owner while pooled
	while (!component && AudioComponentPool.Num() > 0)
	{
		UAudioComponent* pooled = AudioComponentPool.Pop();

		if (IsValid(pooled))
			component = pooled;
	}

	if (!component)
	{
		// Owned by this world rather than the leeched emitter, so it can outlive the emitter and be reused
		FAudioDevice::FCreateComponentParams params(world, this);
		component = FAudioDevice::CreateComponent(sound, params);

		if (!component)
			return nullptr;
	}

	// Everything a previous one-shot could have changed. FVASourcePlayback::Play sets the volume, pitch, low pass filter and bAutoDestroy, and the submix sends and dry output live on the active sound that Play() creates
	component->SetSound(sound);
	component->bStopWhenOwnerDestroyed = false;
	component->bAllowSpatialization = location != nullptr;
	component->bIsUISound = location == nullptr;
	component->bOverrideAttenuation = false;
	component->AttenuationSettings = attenuation;
	component->SubtitlePriority = sound->GetSubtitlePriority();

	// Keeps playing where it was if the emitter is destroyed. Snapping takes the parent's rotation, then the location moves it off the parent, e.g. a leech's LocalOffset or WorldPosition
	if (attachParent)
	{
		component->AttachToComponent(attachParent, FAttachmentTransformRules::SnapToTargetNotIncludingScale, attachPointName);

		if (location)
			component->SetWorldLocation(*location);
	}
	else if (location)
		component->SetWorldLocationAndRotation(*location, FRotator::ZeroRotator);

	return component;
}

void AVAWorld::ReleaseOneShotComponent(UAudioComponent* component)
{
	if (!IsValid(component))
		return;

	if (AudioComponentPool.Num() >= MaxPooledAudioComponents)
	{
		component->DestroyComponent();
		return;
	}

	component->Stop();
	component->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);

	// Lets the sound be garbage collected while it waits
	component->SetSound(nullptr);
	AudioComponentPool.Add(component);
}

void AVAWorld::StartRelativeOneShot(USoundBase* sound, float volumeMultiplier, float pitchMultiplier)
{
	// Not raytraced, so the bounds don't apply
	if (!VACanStartOneShot(this, TEXT("PlaySoundRelative"), sound, FVector::ZeroVector, false, true))
		return;

	UAudioComponent* component = AcquireOneShotComponent(sound, nullptr, nullptr, false);

	if (!component)
		return;

	FVAOneShot& oneShot = AddOneShot(volumeMultiplier, pitchMultiplier, FVector::ZeroVector);
	oneShot.bRelative = true;

	WaitToPlayOneShot(oneShot, component);
}

void AVAWorld::StartLeechOneShot(USoundBase* sound, AVAEmitter* emitter, const FVector& location, float volumeMultiplier, float pitchMultiplier, USoundAttenuation* attenuation, bool cullWhenOutOfRange, const FVector& velocity)
{
	// The bounds apply to the emitter, as it's what's raytraced, while the audibility check uses where the sound plays
	if (!VACanStartOneShot(this, TEXT("PlaySoundLeech"), sound, emitter->GetActorLocation(), emitter->bClampPosition, false))
		return;

	UAudioComponent* component = AcquireOneShotComponent(sound, attenuation, &location, cullWhenOutOfRange, emitter->GetRootComponent());

	if (!component)
		return;

	FVAOneShot& oneShot = AddOneShot(volumeMultiplier, pitchMultiplier, velocity);
	oneShot.Emitter = emitter;

	WaitToPlayOneShot(oneShot, component);
}

FVAOneShot* AVAWorld::AddHandleOneShot(const TCHAR* function, USoundBase* sound, const FVector& location, const FVAOneShotSettings& settings, bool raytraceOnce)
{
	// Raytraced with AVASource's defaults, so its bClampPosition too
	if (!VACanStartOneShot(this, function, sound, location, GetDefault<AVASource>()->bClampPosition, false))
		return nullptr;

	const FString name = FString::Printf(TEXT("%s '%s'"), function, *sound->GetName());

	VAEmitter* handle = VACreateEmitterHandle();
	vaEmitterSetName(handle, TCHAR_TO_UTF8(*name));
	vaEmitterSetPositionUnreal(handle, location);

	// AVASource's defaults for what the settings don't cover, and a seed of its own rather than the CDO's
	VAPushNonOneShotProperties(handle, *GetDefault<AVASource>());
	VAPushOneShotProperties(handle, settings);
	vaEmitterSetScatteringSeed(handle, VARandomScatteringSeed());

	if (!AddEmitterToWorld(handle, name))
	{
		VADestroyEmitterHandle(handle);
		return nullptr;
	}

	CurrentListener->AddListenerTarget(handle, name);

	FVAOneShot& oneShot = AddOneShot(settings.VolumeMultiplier, settings.PitchMultiplier, settings.Velocity);
	oneShot.Handle = handle;
	oneShot.Location = location;
	oneShot.Name = name;
	oneShot.bAffectsGroupedReverb = settings.bAffectsGroupedReverb;
	oneShot.bUseListenerReverb = settings.bUseListenerReverb;
	oneShot.bRaytraceOnce = raytraceOnce;
	return &oneShot;
}

void AVAWorld::StartLocationOneShot(USoundBase* sound, const FVector& location, const FVAOneShotSettings& settings)
{
	FVAOneShot* oneShot = AddHandleOneShot(TEXT("PlaySoundAtLocation"), sound, location, settings, settings.bRaytraceOnce);

	// Raytracing doesn't need the sound, so with no audio device (e.g. -nosound) it's raytraced but not heard
	if (oneShot)
		WaitToPlayOneShot(*oneShot, AcquireOneShotComponent(sound, settings.AttenuationSettings, &location, settings.bCullWhenOutOfRange));
}

void AVAWorld::StartAttachedOneShot(USoundBase* sound, const FVector& location, const FVAOneShotSettings& settings, USceneComponent* attachParent, FName attachPointName, bool stopWhenAttachedToDestroyed)
{
	// An attached sound moves, so it keeps raytracing
	FVAOneShot* oneShot = AddHandleOneShot(TEXT("PlaySoundAttached"), sound, location, settings, false);

	if (!oneShot)
		return;

	oneShot->bAttached = true;
	oneShot->bStopWhenAttachedToDestroyed = stopWhenAttachedToDestroyed;
	oneShot->AttachParent = attachParent;
	oneShot->AttachPointName = attachPointName;
	oneShot->AttachOffset = attachParent->GetSocketTransform(attachPointName).InverseTransformPosition(location);

	WaitToPlayOneShot(*oneShot, AcquireOneShotComponent(sound, settings.AttenuationSettings, &location, settings.bCullWhenOutOfRange, attachParent, attachPointName));
}

FVAOneShot& AVAWorld::AddOneShot(float volumeMultiplier, float pitchMultiplier, const FVector& velocity)
{
	FVAOneShot& oneShot = OneShots.AddDefaulted_GetRef();
	oneShot.Playback.bAutoDestroy = false;
	oneShot.Playback.bTrackPlaybackTime = false;
	oneShot.Playback.SetVolumeMultiplier(volumeMultiplier);
	oneShot.PitchMultiplier = pitchMultiplier;
	oneShot.Velocity = velocity;
	oneShot.Playback.SetPitchMultiplier(pitchMultiplier);
	oneShot.Playback.SetDryOutputEnabled(!bReverbOnly);
	return oneShot;
}

void AVAWorld::WaitToPlayOneShot(FVAOneShot& oneShot, UAudioComponent* component)
{
	oneShot.bPending = true;
	oneShot.PendingComponent = component;

	// Waits for the muffling and reverb, so the sound never starts unmuffled or without reverb
	if (IsOneShotReady(oneShot))
	{
		ApplyOneShotResults(oneShot);
		PlayPendingOneShot(oneShot);
	}
}

bool AVAWorld::IsOneShotReady(const FVAOneShot& oneShot) const
{
	if (oneShot.bRelative)
		return VAIsListenerReverbReady(this);

	if (oneShot.Handle)
		return VAIsHandleReadyToPlay(oneShot.Handle, this, oneShot.HeldMuffling, oneShot.bAffectsGroupedReverb ? vaEmitterGetGroupedReverbIndex(oneShot.Handle) : -1, oneShot.bUseListenerReverb);

	AVAEmitter* emitter = oneShot.Emitter.Get();
	return emitter && emitter->IsReadyToPlay();
}

bool AVAWorld::IsOneShotSilencedByBounds(const FVAOneShot& oneShot) const
{
	if (oneShot.Handle)
		return IsSilencedByBounds(oneShot.Location, GetDefault<AVASource>()->bClampPosition);

	// A leech whose emitter was destroyed finishes where it was
	const AVAEmitter* emitter = oneShot.Emitter.Get();
	return emitter && emitter->IsSilencedByBounds();
}

void AVAWorld::ApplyOneShotDoppler(FVAOneShot& oneShot)
{
	// Plays at the listener
	if (oneShot.bRelative)
		return;

	FVector location = oneShot.Location;

	// A leech can play away from its emitter, so only its component knows where it is
	if (!oneShot.Handle)
	{
		const TArray<UAudioComponent*>& components = oneShot.Playback.GetComponents();
		const UAudioComponent* component = oneShot.PendingComponent ? oneShot.PendingComponent : components.Num() > 0 ? components[0] : nullptr;

		if (!IsValid(component))
			return;

		location = component->GetComponentLocation();
	}

	oneShot.Playback.SetPitchMultiplier(oneShot.PitchMultiplier * GetDopplerPitch(location, oneShot.Velocity));
}

void AVAWorld::ApplyOneShotResults(FVAOneShot& oneShot)
{
	ApplyOneShotDoppler(oneShot);

	if (oneShot.bRelative)
	{
		AVASourceRelative::ApplyListenerReverbSend(oneShot.Playback, this, this, OneShotWarnedListener);
	}
	else if (oneShot.Handle)
	{
		const int32 groupedReverbIndex = oneShot.bAffectsGroupedReverb ? vaEmitterGetGroupedReverbIndex(oneShot.Handle) : -1;
		VAApplyHandleResults(oneShot.Playback, oneShot.Handle, this, oneShot.HeldMuffling, groupedReverbIndex, oneShot.bUseListenerReverb, this);
	}
	// A leech keeps its emitter's last results once the emitter is destroyed
	else if (AVAEmitter* emitter = oneShot.Emitter.Get())
	{
		emitter->ApplyResultsToPlayback(oneShot.Playback);
	}
}

// Its results and muffling stay once suspended, and its reverb tail keeps feeding grouped reverb. One playing outside the bounds has no reverb yet, so it waits to be raytraced inside first
static void VASuspendIfRaytracedOnce(FVAOneShot& oneShot, const AVAWorld* world)
{
	if (oneShot.Handle && oneShot.bRaytraceOnce && !vaEmitterGetSuspended(oneShot.Handle) && VAHasHandleResults(oneShot.Handle, world, oneShot.HeldMuffling))
		VASuspendHandle(oneShot.Handle, world, oneShot.HeldMuffling);
}

void AVAWorld::PlayPendingOneShot(FVAOneShot& oneShot)
{
	oneShot.bPending = false;
	VASuspendIfRaytracedOnce(oneShot, this);

	if (UAudioComponent* component = oneShot.PendingComponent)
	{
		oneShot.PendingComponent = nullptr;
		oneShot.Playback.Play(component);
	}
}

static void VADetachOneShotComponent(UAudioComponent* component)
{
	if (IsValid(component))
		component->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
}

bool AVAWorld::FollowAttachParent(FVAOneShot& oneShot)
{
	const USceneComponent* parent = oneShot.AttachParent.Get();

	if (AVASource::IsComponentAlive(parent))
	{
		oneShot.Location = parent->GetSocketTransform(oneShot.AttachPointName).TransformPosition(oneShot.AttachOffset);
		vaEmitterSetPositionUnreal(oneShot.Handle, oneShot.Location);
		return true;
	}

	if (oneShot.bStopWhenAttachedToDestroyed)
		return false;

	// Unreal attaches a destroyed component's children to the component it was attached to, so they're detached to stay where the sound is raytraced from
	oneShot.bAttached = false;
	VADetachOneShotComponent(oneShot.PendingComponent);

	for (UAudioComponent* component : oneShot.Playback.GetComponents())
		VADetachOneShotComponent(component);

	return true;
}

void AVAWorld::RemoveOneShot(int32 index)
{
	FVAOneShot& oneShot = OneShots[index];
	const TArray<UAudioComponent*> components = oneShot.Playback.GetComponents();
	oneShot.Playback.Stop();

	for (UAudioComponent* component : components)
		ReleaseOneShotComponent(component);

	ReleaseOneShotComponent(oneShot.PendingComponent);

	if (oneShot.Handle)
		ReleaseEmitterHandle(oneShot.Handle, oneShot.Name);

	OneShots.RemoveAtSwap(index);
}

void AVAWorld::UpdateOneShots()
{
	for (int32 i = OneShots.Num() - 1; i >= 0; i--)
	{
		FVAOneShot& oneShot = OneShots[i];

		// Its parent was destroyed, or it left the bounds or they moved away from it, so it's cut off, or never plays if it's pending
		if ((oneShot.bAttached && !FollowAttachParent(oneShot)) || IsOneShotSilencedByBounds(oneShot))
		{
			RemoveOneShot(i);
			continue;
		}

		ApplyOneShotResults(oneShot);

		if (oneShot.bPending)
		{
			// Destroyed by the user to cancel it, or with its owner
			if (oneShot.PendingComponent && !IsValid(oneShot.PendingComponent))
			{
				RemoveOneShot(i);
				continue;
			}

			if (!IsOneShotReady(oneShot))
			{
				// The last listener left, or the leeched emitter was destroyed, before it was ready. Like a new one-shot, it doesn't wait for a listener
				if (!CurrentListener || (!oneShot.bRelative && !oneShot.Handle && !oneShot.Emitter.IsValid()))
					RemoveOneShot(i);

				continue;
			}

			PlayPendingOneShot(oneShot);
		}
		else
		{
			VASuspendIfRaytracedOnce(oneShot, this);
		}

		// With no audio device nothing plays, so it's released as soon as it's ready
		if (!oneShot.Playback.HasSound())
			RemoveOneShot(i);
	}
}

void AVAWorld::StopOneShots()
{
	for (int32 i = OneShots.Num() - 1; i >= 0; i--)
		RemoveOneShot(i);
}

void AVAWorld::InitializeVAWorld()
{
	// Already initialised, all is good
	if (World)
		return;

	World = vaWorldCreate();
	vaWorldSetUserData(World, this);
	vaWorldSetOnReverbUpdatedCallback(World, &OnReverbUpdatedTrampoline);

	// Logging
	vaWorldSetLogCallback(World, &VASdkWorldLogCallback);
	vaWorldSetLogMemoryAllocationWarnings(World, true);

	// Coordinate system
	vaWorldSetCoordinateSystem(World, VACoordinateSystemUnreal);

	// Size / air absorption / etc
	UpdateVAWorld();

	// Create presets for each submix
	int32 GroupedReverbCount = GroupedSubmixes.Num();
	vaWorldSetMaximumGroupedReverbCount(World, GroupedReverbCount);

	for (int32 i = 0; i < GroupedReverbCount; i++)
	{
		USoundSubmix* Sub = GroupedSubmixes[i];
		// Silent until its first grouped reverb
		USubmixEffectReverbPreset* Preset = VACreateSilentReverbPreset(this);
		UVASubmixEffectReverbTonePreset* TonePreset = NewObject<UVASubmixEffectReverbTonePreset>(this);
		UVASubmixEffectDirectionalPanPreset* PanPreset = NewObject<UVASubmixEffectDirectionalPanPreset>(this);

		if (Sub)
		{
			VAAddSubmixEffect(this, Sub, Preset);
			VAAddSubmixEffect(this, Sub, TonePreset);
			VAAddSubmixEffect(this, Sub, PanPreset);
		}
		else
			VA_WARN_NAMED(TEXT("Has a null grouped submix at index %d. Please assign a submix"), i);

		// Each index is its own grouped reverb, so a shared submix stacks several reverbs on one bus
		int32 FirstIndex = Sub ? GroupedSubmixes.Find(Sub) : INDEX_NONE;

		if (FirstIndex != INDEX_NONE && FirstIndex < i)
			VA_ERROR_NAMED(TEXT("Grouped submix '%s' at index %d is also at index %d. Assign a unique submix to each index of GroupedSubmixes"), *Sub->GetName(), i, FirstIndex);

		GroupedReverbPresets.Add(Preset);
		GroupedReverbTonePresets.Add(TonePreset);
		GroupedReverbPanPresets.Add(PanPreset);
	}

	GroupedReverbAttenuationSums.Init(0.0f, GroupedReverbCount);
	GroupedReverbAttenuationCounts.Init(0, GroupedReverbCount);

	SyncMaterials();
}

// Pan follows what the player hears, which is the player controller's audio listener rather than the listener actor
static FRotator GetAudioListenerRotation(AVAListener* Listener)
{
	APlayerController* PlayerController = nullptr;

	if (APawn* Pawn = Cast<APawn>(Listener->GetAttachParentActor()))
		PlayerController = Cast<APlayerController>(Pawn->GetController());

	if (!PlayerController)
		PlayerController = Listener->GetWorld()->GetFirstPlayerController();

	if (PlayerController)
	{
		FVector Location, Front, Right;
		PlayerController->GetAudioListenerPosition(Location, Front, Right);
		return Front.Rotation();
	}

	return Listener->GetActorRotation();
}

bool AVAWorld::IsGroupedReverbHeard(int32 index) const
{
	auto isHeard = [this, index](VAEmitter* handle)
	{
		return handle && vaEmitterGetGroupedReverbIndex(handle) == index && VAGetListenerMuffling(handle, this);
	};

	for (const AVAEmitter* emitter : RegisteredEmitters)
		if (isHeard(emitter->GetVAEmitter()))
			return true;

	for (const FVAOneShot& oneShot : OneShots)
		if (isHeard(oneShot.Handle))
			return true;

	return false;
}

// Runs on the game thread during vaWorldUpdate, once per completed raytracing pass
void AVAWorld::OnReverbUpdated()
{
	AVAListener* Listener = GetCurrentListener();
	VAEmitter* ListenerVA = Listener ? Listener->GetVAEmitter() : nullptr;

	if (ListenerVA)
		Listener->ApplyListenerReverb();

	const VAReverb** GroupedReverb = vaWorldGetGroupedReverb(World);
	int32 Count = vaWorldGetGroupedReverbCount(World);

	FRotator ListenerRotation = ListenerVA ? GetAudioListenerRotation(Listener) : FRotator::ZeroRotator;

	for (int32 i = 0; i < Count; ++i)
	{
		USubmixEffectReverbPreset* Preset = GetGroupedReverbPreset(i);

		// ALready logged above
		if (!Preset)
			continue;

		const VAReverb* reverb = GroupedReverb[i];

		VASetReverbPresetSettings(Preset, vaReverbToSubmixSettings(reverb));

		if (UVASubmixEffectReverbTonePreset* TonePreset = GetGroupedReverbTonePreset(i))
			TonePreset->SetSettings(vaReverbToToneSettings(reverb));

		if (ListenerVA)
		{
			UVASubmixEffectDirectionalPanPreset* PanPreset = GroupedReverbPanPresets.IsValidIndex(i) ? GroupedReverbPanPresets[i] : nullptr;
			float RelativeGainLF = 0.0f;
			float RelativeGainHF = 0.0f;

			// The gains are 0 when only suspended or removed emitters are left, so the last ones are kept rather than cutting off their tails
			if (PanPreset && vaReverbGetRelativeGains(reverb, ListenerVA, &RelativeGainLF, &RelativeGainHF) && (RelativeGainLF > 0.0f || RelativeGainHF > 0.0f || IsGroupedReverbHeard(i)))
			{
				const float GainLF = FMath::Clamp(RelativeGainLF, 0.0f, 1.0f);
				const float GainHF = FMath::Clamp(RelativeGainHF, 0.0f, 1.0f);

				// 4.27 already sends at gainLF, so only the low pass is left for the output
				if (VA_REVERB_GAIN_ON_OUTPUT)
					PanPreset->SetGains(GainLF, GainHF, reverb->hfReference);
				else
					PanPreset->SetGains(1.0f, GainLF > 0.0f ? FMath::Min(GainHF / GainLF, 1.0f) : 1.0f, reverb->hfReference);
			}

			VAVector* Direction = vaReverbGetRelativeDirection(reverb, ListenerVA);

			if (Direction)
			{
				// Listener space is X+ right. Magnitude is strength (OpenAL Soft EAX style), so it isn't normalised
				VAVector panVector = {};
				vaWorldCalculateListenerRelativePan(World, *Direction, FMath::DegreesToRadians(ListenerRotation.Pitch), FMath::DegreesToRadians(ListenerRotation.Yaw), &panVector);
				float pan = FMath::Clamp((float)panVector.x, -1.0f, 1.0f);

				if (PanPreset)
					PanPreset->SetPan(pan);
			}
		}
	}
}

static FRotator GetListenerControlRotation(AVAListener* Listener)
{
	if (APawn* Pawn = Cast<APawn>(Listener->GetAttachParentActor()))
		if (AController* Controller = Pawn->GetController())
			return Controller->GetControlRotation();

	if (APlayerController* PlayerController = Listener->GetWorld()->GetFirstPlayerController())
		return PlayerController->GetControlRotation();

	return Listener->GetActorRotation();
}

template<typename TSource>
static void VANotifyWorldEnded(UWorld* world)
{
	for (TActorIterator<TSource> it(world); it; ++it)
		it->OnAudioWorldEnded();
}

void AVAWorld::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	RunningWorlds.RemoveSingleSwap(this);
	FWorldDelegates::LevelAddedToWorld.Remove(LevelAddedToWorldHandle);
	GetWorld()->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
	PendingSpawnedActors.Empty();

	StopOneShots();

	// Emitter sources stop as they leave the world, while these only find the VAWorld each tick
	VANotifyWorldEnded<AVASourceLeech>(GetWorld());
	VANotifyWorldEnded<AVASourceRelative>(GetWorld());
	VANotifyWorldEnded<AVASourceAmbient>(GetWorld());

	for (UAudioComponent* component : AudioComponentPool)
		if (IsValid(component))
			component->DestroyComponent();

	AudioComponentPool.Empty();

	for (int32 i = 0; i < GroupedReverbPresets.Num(); i++)
	{
		USoundSubmix* Sub = GroupedSubmixes.IsValidIndex(i) ? GroupedSubmixes[i] : nullptr;

		if (!Sub)
			continue;

		if (USubmixEffectReverbPreset* Preset = GroupedReverbPresets[i])
			UAudioMixerBlueprintLibrary::RemoveSubmixEffect(this, Sub, Preset);

		if (UVASubmixEffectReverbTonePreset* TonePreset = GetGroupedReverbTonePreset(i))
			UAudioMixerBlueprintLibrary::RemoveSubmixEffect(this, Sub, TonePreset);

		if (UVASubmixEffectDirectionalPanPreset* PanPreset = GroupedReverbPanPresets[i])
			UAudioMixerBlueprintLibrary::RemoveSubmixEffect(this, Sub, PanPreset);
	}

	GroupedReverbPresets.Empty();
	GroupedReverbTonePresets.Empty();
	GroupedReverbPanPresets.Empty();
	GroupedReverbAttenuationSums.Empty();
	GroupedReverbAttenuationCounts.Empty();

	if (World)
	{
		// Blocks until the raytracing threads finish, after which no primitive is in use
		vaWorldWait(World);
		DestroyPrimitives();
		CustomMaterialIds.Empty();
		AppliedMaterials.Empty();
		ClearMaterialCache();

		// Invokes OnRemoved for the emitters whose removal was waiting on raytracing results
		VAResult result = vaWorldDestroy(World);

		if (result != VA_SUCCESS)
			VA_ERROR_NAMED_RESULT(result, TEXT("Failed to destroy the world."));

		World = nullptr;
		DestroyRemovedEmitters();

		// vaWorldDestroy unlinked the emitters still waiting on a reverb tail, so they can be freed now
		for (auto it = OrphanedEmitters.CreateIterator(); it; ++it)
		{
			if (it.Value() != this)
				continue;

			vaEmitterDestroy(it.Key());
			it.RemoveCurrent();
		}
	}

	// Emitters that end play after this see GetVAWorld() == nullptr and destroy their own handles
	RegisteredEmitters.Empty();
	Listeners.Empty();
	CurrentListener = nullptr;
	PendingEventEmitters.Empty();

	// Last, so the emitters still playing free their handles against a destroyed vaWorld and wait for the next VAWorld
	if (UVAWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UVAWorldSubsystem>())
		subsystem->UnregisterWorld(this);
}

// Unreal FOVs are horizontal, the debug window's is vertical
static float VerticalFOVRadians(float horizontalDegrees, FIntPoint viewportSize)
{
	if (viewportSize.X <= 0 || viewportSize.Y <= 0)
		return 0.0f;

	float aspect = (float)viewportSize.X / (float)viewportSize.Y;
	return 2.0f * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(horizontalDegrees) * 0.5f) / aspect);
}

// The debug window can still free fly with F1
void AVAWorld::SyncDebugCamera()
{
	// With sync off the debug window's camera is left alone, like Godot's sync_viewport
	if (!bRenderingEnabled || !bSyncViewport)
		return;

	FVector position;
	FRotator rotation;
	float fieldOfView = 0.0f;

#if WITH_EDITOR
	// Simulate, or PIE after ejecting with F8, is driven from the level editor viewport rather than the player
	FLevelEditorViewportClient* viewportClient = GCurrentLevelEditingViewportClient;

	if (GEditor && GEditor->bIsSimulatingInEditor && viewportClient && viewportClient->IsPerspective())
	{
		position = viewportClient->GetViewLocation();
		rotation = viewportClient->GetViewRotation();

		if (viewportClient->Viewport)
			fieldOfView = VerticalFOVRadians(viewportClient->ViewFOV, viewportClient->Viewport->GetSizeXY());
	}
	else
#endif
	{
		APlayerController* playerController = GetWorld()->GetFirstPlayerController();
		APlayerCameraManager* cameraManager = playerController ? playerController->PlayerCameraManager : nullptr;

		// Follow the camera even when the listener doesn't auto-follow it. The camera location is (0, 0, 0) until its first UpdateCamera()
		if (cameraManager && cameraManager->GetCameraCacheTime() > 0.0f)
		{
			position = cameraManager->GetCameraLocation();
			rotation = cameraManager->GetCameraRotation();
		}
		else
		{
			AVAListener* currentListener = GetCurrentListener();
			VAEmitter* listenerVA = currentListener ? currentListener->GetVAEmitter() : nullptr;

			if (!listenerVA)
				return;

			VAVector listenerPosition = vaEmitterGetPosition(listenerVA);
			position = VAVectorToFVector(listenerPosition);
			rotation = GetListenerControlRotation(currentListener);
		}

		UGameViewportClient* gameViewport = GetWorld()->GetGameViewport();

		if (cameraManager && gameViewport && gameViewport->Viewport)
			fieldOfView = VerticalFOVRadians(cameraManager->GetFOVAngle(), gameViewport->Viewport->GetSizeXY());
	}

	vaWorldSetCameraPosition(World, FVectorToVAVector(position));
	vaWorldSetCameraPitch(World, FMath::DegreesToRadians(rotation.Pitch));
	vaWorldSetCameraYaw(World, FMath::DegreesToRadians(rotation.Yaw));

	if (fieldOfView > 0.0f && fieldOfView < PI)
		vaWorldSetFieldOfView(World, fieldOfView);
}

void AVAWorld::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (World)
	{
		FollowListener(false);

		SyncDebugCamera();
		AddSpawnedGeometry();

		vaWorldUpdate(World);

		// OnRemoved has been invoked for these, so the raytracing threads no longer read them
		DestroyRemovedEmitters();

		// Broadcast the Blueprint events the SDK callbacks queued during vaWorldUpdate. A handler may destroy emitters, hence the weak pointers
		TArray<TWeakObjectPtr<AVAEmitter>> eventEmitters = MoveTemp(PendingEventEmitters);

		for (const TWeakObjectPtr<AVAEmitter>& emitter : eventEmitters)
			if (AVAEmitter* alive = emitter.Get())
				alive->FlushPendingEvents();

		UpdateOneShots();

		// Sources tick before or after this, so each one has reported once since the last update either way
		UpdateGroupedReverbDistanceGains();

		if (bReverbOnly != bWasReverbOnly)
		{
			bWasReverbOnly = bReverbOnly;

			for (FVAOneShot& oneShot : OneShots)
				oneShot.Playback.SetDryOutputEnabled(!bReverbOnly);
		}

		if (bShowDebugMessages && GEngine)
			ShowDebugMessages();
	}
}

void AVAWorld::ShowDebugMessages()
{
	// Only configuration problems are shown. Initialising, waiting to be raytraced and not playing yet are normal states, e.g. every one-shot passes through them
	for (int32 i = 0; i < RegisteredEmitters.Num(); ++i)
	{
		AVASource* source = Cast<AVASource>(RegisteredEmitters[i]);

		if (!source)
			continue;

		if (!source->SourceSound)
			VAShowMessage(VAMessageKey(source, EVAMessageSlot::SourceStatus), 0.0f, FColor::Orange, FString::Printf(TEXT("[VA] Source Emitter %d '%s' has no sound file assigned"), i, *VAActorName(source)));
		else if (!source->SourceSound->AttenuationSettings && !source->AttenuationSettings)
			VAShowMessage(VAMessageKey(source, EVAMessageSlot::AttenuationStatus), 0.0f, FColor::Orange, FString::Printf(TEXT("[VA] Source Emitter %d '%s' has no Sound Attenuation - it will not fall off with distance"), i, *VAActorName(source)));
	}

	// Per-target LPF from the main listener, the same filter each source applies to itself
	if (AVAListener* MessageListener = GetCurrentListener())
	{
		VAEmitter* ListenerVA = MessageListener->GetVAEmitter();

		if (ListenerVA)
		{
			for (int32 i = 0; i < RegisteredEmitters.Num(); ++i)
			{
				AVAEmitter* Target = RegisteredEmitters[i];

				uint64 messageID = VAMessageKey(MessageListener, EVAMessageSlot::TargetStatus, i);

				if (!Target->GetVAEmitter())
				{
					VAShowMessage(messageID, 0.0f, FColor::Orange, FString::Printf(TEXT("[VA] Listener '%s' target '%s' has no emitter. Ensure the target emitter is assigned to the same World"), *VAActorName(MessageListener), *VAActorName(Target)));
					continue;
				}

				// Not raytraced yet is a normal state, and it has no filter to check until it is
				if (vaEmitterHasRaytracedTarget(ListenerVA, Target->GetVAEmitter()) != VA_TRUE)
					continue;

				VALowPassFilter* lowPassFilter = nullptr;

				if (vaEmitterGetTargetFilter(ListenerVA, Target->GetVAEmitter(), &lowPassFilter) != VA_SUCCESS)
				{
					VAShowMessage(messageID, 0.0f, FColor::Orange, FString::Printf(TEXT("[VA] Listener '%s' has raytraced the '%s' emitter, but has an invalid low pass filter"), *VAActorName(MessageListener), *VAActorName(Target)));
					continue;
				}
			}
		}
	}

	// Per-grouped-reverb data (mirrors the settings OnReverbUpdated() sends to each preset - recomputed here purely for display).
	const VAReverb** GroupedReverb = vaWorldGetGroupedReverb(World);
	int32 GroupedReverbCount = vaWorldGetGroupedReverbCount(World);

	if (GroupedReverb)
	{
		for (int32 i = 0; i < GroupedReverbCount; ++i)
		{
			const VAReverb* reverb = GroupedReverb[i];

			uint64 messageID = VAMessageKey(this, EVAMessageSlot::GroupedReverb, i);
			if (!reverb)
			{
				VAShowMessage(messageID, 0.0f, FColor::Orange,
					FString::Printf(TEXT("[VA] GroupedReverb[%d]: invalid"), i));

				continue;
			}
		}
	}

	if (GroupedSubmixes.Num() == 0)
	{
		VAShowMessage(VAMessageKey(this, EVAMessageSlot::NoGroupedReverb), 0.0f, FColor::Orange, FString::Printf(TEXT("[VA] World '%s' has no Grouped Submixes. Ensure at least one is added"), *VAActorName(this)));
	}

	if (!GetCurrentListener())
		VAShowMessage(VAMessageKey(this, EVAMessageSlot::ListenerStatus), 0.0f, FColor::Orange, FString::Printf(TEXT("[VA] There is no main listener. Ensure a VAListener actor is placed and assigned to this world")));
	
	if (ActorsWithInvalidMaterials.Num() > 0)
	{
		VAShowMessage(VAMessageKey(this, EVAMessageSlot::InvalidMaterials), 0.0f, FColor::Orange,
			FString::Printf(TEXT("[VA] %d actor(s) were not added to the world: %s. See Output Log for details."),
				ActorsWithInvalidMaterials.Num(), *FString::Join(ActorsWithInvalidMaterials, TEXT(", "))));
	}
}

USoundSubmix* AVAWorld::GetGroupedSubmix(int32 Index) const
{
	return GroupedSubmixes.IsValidIndex(Index) ? GroupedSubmixes[Index] : nullptr;
}

USubmixEffectReverbPreset* AVAWorld::GetGroupedReverbPreset(int32 Index) const
{
	return GroupedReverbPresets.IsValidIndex(Index) ? GroupedReverbPresets[Index] : nullptr;
}

UVASubmixEffectReverbTonePreset* AVAWorld::GetGroupedReverbTonePreset(int32 Index) const
{
	return GroupedReverbTonePresets.IsValidIndex(Index) ? GroupedReverbTonePresets[Index] : nullptr;
}

float AVAWorld::GetGroupedReverbPan(int32 Index) const
{
	UVASubmixEffectDirectionalPanPreset* PanPreset = GroupedReverbPanPresets.IsValidIndex(Index) ? GroupedReverbPanPresets[Index] : nullptr;
	return PanPreset ? PanPreset->GetSettings().Pan : 0.0f;
}

float AVAWorld::GetGroupedReverbOutputGainLF(int32 Index) const
{
	UVASubmixEffectDirectionalPanPreset* PanPreset = GroupedReverbPanPresets.IsValidIndex(Index) ? GroupedReverbPanPresets[Index] : nullptr;
	return PanPreset ? PanPreset->GetSettings().GainLF : 1.0f;
}

float AVAWorld::GetGroupedReverbOutputGainHF(int32 Index) const
{
	UVASubmixEffectDirectionalPanPreset* PanPreset = GroupedReverbPanPresets.IsValidIndex(Index) ? GroupedReverbPanPresets[Index] : nullptr;
	return PanPreset ? PanPreset->GetSettings().GainHF : 1.0f;
}

float AVAWorld::GetGroupedReverbDistanceGain(int32 Index) const
{
	UVASubmixEffectDirectionalPanPreset* PanPreset = GroupedReverbPanPresets.IsValidIndex(Index) ? GroupedReverbPanPresets[Index] : nullptr;
	return PanPreset ? PanPreset->GetSettings().DistanceGain : 1.0f;
}

void AVAWorld::ReportGroupedReverbDistanceAttenuation(int32 Index, float Attenuation) const
{
	if (!GroupedReverbAttenuationSums.IsValidIndex(Index))
		return;

	GroupedReverbAttenuationSums[Index] += Attenuation;
	GroupedReverbAttenuationCounts[Index]++;
}

void AVAWorld::UpdateGroupedReverbDistanceGains()
{
	for (int32 i = 0; i < GroupedReverbAttenuationCounts.Num(); i++)
	{
		// Nothing is playing into it, so the last gain is kept while its tail rings out
		if (GroupedReverbAttenuationCounts[i] == 0)
			continue;

		const float average = GroupedReverbAttenuationSums[i] / GroupedReverbAttenuationCounts[i];
		GroupedReverbAttenuationSums[i] = 0.0f;
		GroupedReverbAttenuationCounts[i] = 0;

		UVASubmixEffectDirectionalPanPreset* PanPreset = GroupedReverbPanPresets.IsValidIndex(i) ? GroupedReverbPanPresets[i] : nullptr;

		if (PanPreset && PanPreset->GetSettings().DistanceGain != average)
			PanPreset->SetDistanceGain(average);
	}
}

bool AVAWorld::AddEmitterToWorld(AVAEmitter* emitter)
{
	return AddEmitterToWorld(emitter->GetVAEmitter(), VAActorName(emitter));
}

bool AVAWorld::AddEmitterToWorld(VAEmitter* handle, const FString& name)
{
	VAResult result = vaWorldAddEmitter(World, handle);

	switch (result)
	{
		case VA_SUCCESS:
			return true;

		case VA_ALREADY_EXISTS:
			VA_ERROR_NAMED(TEXT("Failed to register emitter '%s' as it is already added to this world."), *name);
			return false;

		case VA_WORLD_CONFLICT:
			VA_ERROR_NAMED(TEXT("Failed to register emitter '%s' as it is already added to a different world."), *name);
			return false;

		default:
			VA_ERROR_NAMED_RESULT(result, TEXT("Failed to register emitter '%s'."), *name);
			return false;
	}
}

void AVAWorld::ReleaseEmitterHandle(VAEmitter* handle, const FString& name, bool bAlreadyRemoved)
{
	// The world ended first, and vaWorldDestroy unlinked this emitter from it, so it can be freed now
	if (!World)
	{
		VAResult result = VADestroyEmitterHandle(handle);

		if (result != VA_SUCCESS)
			VA_ERROR_NAMED_RESULT(result, TEXT("Failed to destroy emitter '%s' after its world ended."), *name);

		return;
	}

	// OnRemoved fires once the in-flight raytracing results are handled, or once its reverb tail finishes (VA_PENDING_REMOVAL). It's orphaned first, as OnRemoved fires during vaWorldRemoveEmitter when no results are pending
	vaEmitterSetUserData(handle, nullptr);
	AddOrphanedEmitter(handle);

	// vaWorldRemoveEmitter returns VA_NOT_FOUND once the tail has finished but the in-flight results haven't been handled, and OnRemoved is still to come
	if (bAlreadyRemoved)
		return;

	VAResult result = vaWorldRemoveEmitter(World, handle);

	switch (result)
	{
		case VA_SUCCESS:
		case VA_PENDING_REMOVAL:
			break;

		// Never added to the world
		case VA_NOT_FOUND:
			OrphanedEmitters.Remove(handle);
			VADestroyEmitterHandle(handle);
			break;

		default:
			VA_ERROR_NAMED_RESULT(result, TEXT("Failed to remove emitter '%s' from its world."), *name);
			break;
	}
}

bool AVAWorld::RegisterEmitter(AVAEmitter* emitter)
{
	if (!AddEmitterToWorld(emitter))
		return false;

	RegisteredEmitters.Add(emitter);

	// If no listener has begun play yet, SetCurrentListener wires this emitter up when one does
	if (CurrentListener)
		CurrentListener->AddListenerTarget(emitter);

	return true;
}

void AVAWorld::UnregisterEmitter(AVAEmitter* emitter)
{
	RegisteredEmitters.Remove(emitter);
}

bool AVAWorld::RegisterListener(AVAListener* listener)
{
	if (!CurrentListener)
	{
		if (!SetCurrentListener(listener))
			return false;

		Listeners.Add(listener);
		return true;
	}

	Listeners.Add(listener);

	// A listener that begins play with bCurrent enabled takes over, e.g. a spawned player pawn's listener
	if (listener->IsCurrent())
	{
		VA_WARN_NAMED(TEXT("VAListener '%s' has bCurrent enabled, so it replaced '%s' as the current listener. Disable bCurrent on listeners that shouldn't take over when they begin play, and call MakeCurrent() on the one that should be used."), *VAActorName(listener), *VAActorName(CurrentListener));
		SetCurrentListener(listener);
	}

	return true;
}

void AVAWorld::UnregisterListener(AVAListener* listener)
{
	Listeners.Remove(listener);

	if (CurrentListener != listener)
		return;

	if (Listeners.Num() > 0)
	{
		SetCurrentListener(Listeners[0]);
		return;
	}

	// Last listener in this world, so it keeps the shared handle and releases it in EndPlay
	CurrentListener = nullptr;
}

bool AVAWorld::SetCurrentListener(AVAListener* listener)
{
	if (CurrentListener == listener)
		return true;

	AVAListener* previous = CurrentListener;
	VAEmitter* sharedHandle = previous ? previous->GetVAEmitter() : nullptr;

	if (previous)
		previous->Deactivate();

	CurrentListener = listener;

	if (!listener->Activate(sharedHandle))
	{
		CurrentListener = nullptr;
		return false;
	}

	// Set up the emitters that began play before the first listener
	if (!sharedHandle)
		WirePendingTargets();

	// A new current listener gets centred bounds whatever BoundsUpdateDistance is
	FollowListener(true);

	return true;
}

void AVAWorld::ReleaseCurrentListener(AVAListener* listener)
{
	if (CurrentListener != listener)
	{
		listener->Deactivate();
		return;
	}

	for (AVAListener* other : Listeners)
	{
		if (other != listener)
		{
			SetCurrentListener(other);
			return;
		}
	}

	VA_WARN_NAMED(TEXT("VAListener '%s' is the only listener in this world, so it stays current."), *VAActorName(listener));
	listener->bCurrent = true;
}

void AVAWorld::WirePendingTargets()
{
	if (!CurrentListener)
		return;

	for (AVAEmitter* emitter : RegisteredEmitters)
	{
		if (emitter->GetVAEmitter() && emitter->IsListenerTarget())
			CurrentListener->AddListenerTarget(emitter);
	}

	for (const FVAOneShot& oneShot : OneShots)
	{
		if (oneShot.Handle && !oneShot.HeldMuffling.bSuspended)
			CurrentListener->AddListenerTarget(oneShot.Handle, oneShot.Name);
	}
}

void AVAWorld::OnOrphanedEmitterRemoved(VAEmitter* handle)
{
	AVAWorld* world = nullptr;

	if (OrphanedEmitters.RemoveAndCopyValue(handle, world))
		world->DeferEmitterDestroy(handle);
}

void AVAWorld::QueueEmitterEvents(AVAEmitter* emitter)
{
	PendingEventEmitters.AddUnique(emitter);
}

void AVAWorld::DestroyRemovedEmitters()
{
	for (VAEmitter* handle : PendingEmitterDestroys)
	{
		VAResult result = vaEmitterDestroy(handle);

		if (result != VA_SUCCESS)
			VA_ERROR_NAMED_RESULT(result, TEXT("Failed to destroy a removed emitter."));
	}

	PendingEmitterDestroys.Empty();
}

int32 AVAWorld::GetOrphanedEmitterCount() const
{
	int32 count = 0;

	for (const TPair<VAEmitter*, AVAWorld*>& pair : OrphanedEmitters)
		if (pair.Value == this)
			count++;

	return count;
}

int32 AVAWorld::GetTotalOrphanedEmitterCount()
{
	return OrphanedEmitters.Num();
}

void AVAWorld::ExportWorld()
{
	ExportWorldToPath(TEXT("vaudio_export.va"));
}

bool AVAWorld::ExportWorldToPath(const FString& Path)
{
	if (!World)
	{
		VA_WARN_NAMED(TEXT("Cannot export world (press Play first)"));
		return false;
	}

	FString fullPath = FPaths::ConvertRelativePathToFull(FPaths::IsRelative(Path) ? FPaths::ProjectDir() / Path : Path);
	VAResult result = vaWorldExport(World, TCHAR_TO_UTF8(*fullPath));

	if (result != VA_SUCCESS)
	{
		VA_ERROR_NAMED_RESULT(result, TEXT("Failed to export the world to '%s'."), *fullPath);
		return false;
	}

	VA_LOG_NAMED(TEXT("Exported the world to '%s'."), *fullPath);
	return true;
}

VABlueprintReal AVAWorld::GetMainThreadTime() const
{
	return (VABlueprintReal)vaWorldGetMainThreadTime(World);
}

VABlueprintReal AVAWorld::GetPreparationTime() const
{
	return (VABlueprintReal)vaWorldGetPreparationTime(World);
}

VABlueprintReal AVAWorld::GetRaytracingTime() const
{
	return (VABlueprintReal)vaWorldGetRaytracingTime(World);
}

VABlueprintReal AVAWorld::GetAnalysisTime() const
{
	return (VABlueprintReal)vaWorldGetAnalysisTime(World);
}

int32 AVAWorld::GetGroupedReverbCount() const
{
	return World ? vaWorldGetGroupedReverbCount(World) : 0;
}

static const VAReverb* GetGroupedReverb(VAWorld* world, int32 index)
{
	if (!world || index < 0 || index >= vaWorldGetGroupedReverbCount(world))
		return nullptr;

	const VAReverb** groupedReverb = vaWorldGetGroupedReverb(world);
	return groupedReverb ? groupedReverb[index] : nullptr;
}

float AVAWorld::GetGroupedReverbGainLF(int32 Index) const
{
	const VAReverb* reverb = GetGroupedReverb(World, Index);
	return reverb ? reverb->gainLF : 0.0f;
}

float AVAWorld::GetGroupedReverbGainHF(int32 Index) const
{
	const VAReverb* reverb = GetGroupedReverb(World, Index);
	return reverb ? reverb->gainHF : 0.0f;
}

float AVAWorld::GetGroupedReverbDecayTime(int32 Index) const
{
	const VAReverb* reverb = GetGroupedReverb(World, Index);
	return reverb ? reverb->decayTime : 0.0f;
}

static constexpr int32 FirstCustomMaterialId = 1000;

bool AVAWorld::SyncMaterials()
{
	if (!World)
		return false;

	// Custom material IDs may change, which changes what the maps resolve to
	ClearMaterialCache();
	bool changed = false;

	for (UVAMaterialBase* material : AppliedMaterials)
	{
		if (!material || Materials.Contains(material))
			continue;

		changed = true;

		if (const UVADefaultMaterial* defaultMaterial = Cast<UVADefaultMaterial>(material))
			defaultMaterial->RestoreWorldDefaults(this);
		else
			VA_ERROR_NAMED(TEXT("Custom material '%s' was removed from Materials during play. Custom materials can't be removed at runtime - primitives using it keep its last values until the level is reloaded"), *material->GetName());
	}

	TArray<UVAMaterialBase*> applied;

	for (UVAMaterialBase* material : Materials)
	{
		if (!material || applied.Contains(material))
			continue;

		applied.Add(material);

		if (!AppliedMaterials.Contains(material))
			changed = true;

		UVACustomMaterial* customMaterial = Cast<UVACustomMaterial>(material);

		if (customMaterial && !CustomMaterialIds.Contains(customMaterial))
		{
			// One past the highest ID this world has assigned, so a removed material's ID is never reused by another
			int32 materialId = FirstCustomMaterialId;

			for (const auto& pair : CustomMaterialIds)
				materialId = FMath::Max(materialId, pair.Value + 1);

			VAResult result = vaWorldCreateMaterial(World, materialId);

			if (result != VA_SUCCESS)
			{
				VA_ERROR_NAMED_RESULT(result, TEXT("Failed to create custom material '%s'."), *customMaterial->GetName());
				continue;
			}

			CustomMaterialIds.Add(customMaterial, materialId);
		}

		// Re-applies every default material too, so a removed duplicate doesn't leave the SDK defaults in place
		material->ApplyToWorld(this);
	}

	AppliedMaterials = MoveTemp(applied);
	return changed;
}

void AVAWorld::SetMaterials(const TArray<UVAMaterialBase*>& newMaterials)
{
	Materials = newMaterials;

	if (SyncMaterials())
		RebuildPrimitives();
}

int32 AVAWorld::GetCustomMaterialId(const UVACustomMaterial* material) const
{
	if (World)
	{
		const int32* materialId = CustomMaterialIds.Find(material);
		return materialId ? *materialId : 0;
	}

	// Before play, the ID SyncMaterials will assign at BeginPlay: 1000 and up, in Materials order, skipping duplicates
	if (!material)
		return 0;

	TArray<const UVACustomMaterial*> assigned;

	for (const UVAMaterialBase* listed : Materials)
	{
		const UVACustomMaterial* customMaterial = Cast<UVACustomMaterial>(listed);

		if (!customMaterial || assigned.Contains(customMaterial))
			continue;

		if (customMaterial == material)
			return FirstCustomMaterialId + assigned.Num();

		assigned.Add(customMaterial);
	}

	return 0;
}

bool AVAWorld::HasMaterial(const UVAMaterialBase* material) const
{
	if (Materials.Contains(material))
		return true;

	const UVACustomMaterial* customMaterial = Cast<UVACustomMaterial>(material);
	return customMaterial && GetCustomMaterialId(customMaterial) != 0;
}

bool AVAWorld::ResolveRenderMaterial(const UMaterialInterface* material, int32& outMaterialID) const
{
	// The material, then its parents up to the base UMaterial
	TArray<const UMaterialInterface*> visited;

	for (const UMaterialInterface* current = material; current && !visited.Contains(current);)
	{
		if (const FVAMaterialChoice* choice = RenderMaterialMap.Find(const_cast<UMaterialInterface*>(current)))
			return choice->GetMaterialID(this, this, FString::Printf(TEXT(" (RenderMaterialMap entry for '%s')"), *current->GetName()), outMaterialID);

		visited.Add(current);
		const UMaterialInstance* instance = Cast<UMaterialInstance>(current);

		if (instance)
			current = instance->Parent;
		else
			current = nullptr;
	}

	return false;
}

void AVAWorld::ClearMaterialCache()
{
	RenderMaterialCache.Reset();
	PhysicalMaterialCache.Reset();
}

bool AVAWorld::ResolvePhysicalMaterial(const UPhysicalMaterial* material, int32& outMaterialID) const
{
	// Unset physical materials fall back to the engine's default, which says nothing about the surface
	if (!material || (GEngine && material == GEngine->DefaultPhysMaterial))
		return false;

	if (const FVAMaterialChoice* choice = PhysicalMaterialMap.Find(const_cast<UPhysicalMaterial*>(material)))
		return choice->GetMaterialID(this, this, FString::Printf(TEXT(" (PhysicalMaterialMap entry for '%s')"), *material->GetName()), outMaterialID);

	return false;
}
