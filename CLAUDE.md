# Overview

This is a public repo for the Vercidium Audio Unreal Engine plugin. It wraps the Vercidium Audio 3D C SDK (`vaudionative`), and plays sound through Unreal's own audio mixer. Muffling is a low-pass filter and volume on each audio component, and reverb uses `USubmixEffectReverbPreset`.

Supports Unreal Engine 4.27, 5.5, 5.6, 5.7, 5.8 and 5.9, on Windows (x64 and ARM64 on 5.7 onwards), Linux (x64 and ARM64 on 5.x) and Mac (x86_64 for 4.27, universal for 5.x). Use `UE_VERSION_OLDER_THAN` (e.g. in `VAEngineCompat.h`) where engine APIs differ, so one source tree builds on all of them, and see "Unreal Engine 4.27" and "Unreal Engine 5.5 and 5.6" below.

The SDK is vendored in `Source/ThirdParty/vaudio/{include,lib}` and is git-ignored, never commit it. `VAudioUnreal.Build.cs` links and stages it (plus the debug window and GLFW for the dev SDK). A Blueprint-only project never builds, so nothing is staged and each platform falls back to loading it from `Source/ThirdParty/vaudio/lib/<platform>`. `FVaudioUnrealModule::StartupModule` checks the SDK's version and precision, and `FVaudioUnrealModule::IsSdkLoaded()` gates every entry point that doesn't go through a world.

The SDK's precision matches `FVector`'s: 5.x uses the double precision SDK and 4.27 the single precision one, picked in `VAEngineCompat.h` and guarded by a `static_assert` in `VAConstants.h` and the `StartupModule` check. Geometry is `VAFloat` in `vaudio.h`, so Unreal positions pass straight through (`FVectorToVAVector`, `VAVectorToFVector`), never cast them with `(float)`. Acoustic values (gains, EAX, materials) are `float`.

# Modules and layout

- `Source/vaudio-unreal` is the `VaudioUnreal` runtime module. `Public/` has one header per class, `Private/` has the implementations plus internal helpers (`VALog.h`, `VASubmixSend.h`, `VAReverbConversion.h`, `VAMaterialConversion.h`, `VAConstants.h`, `VAEditorSprite.h`)
- `Source/VaudioUnrealEditor` is the editor module: material asset factories, "Convert to VASource" for `AAmbientSound`, details customisations, `VAEditorStyle`, `FVAWorldBoundsVisualizer` and `UVABakeCommandlet` (`-run=VABake`)
- `Content/Icons` holds the billboard sprite textures, generated from `Resources/Icons/*.png`. Change the PNGs and re-import them rather than editing the textures in the editor
- `AVAWorld` is split across `VAWorld.cpp` (lifecycle, bounds, emitters, listeners, reverb, materials), `VAWorldPrimitives.cpp` (building geometry) and `VAWorldPrimitiveTracking.cpp` (transforms and removal)

# Classes

Reflected names are exactly the Godot node names. There is no backward compatibility with the pre-1.11 `AVAudio*` names, and no CoreRedirects should be added for them. Renamed properties since then get a `[CoreRedirects]` entry in `Config/Defaultvaudio-unreal.ini` (e.g. `GroupedReverbSubmixes` -> `GroupedSubmixes` in 1.12.0), so levels saved with older versions keep their values.

| Class | Godot equivalent | What it is |
|---|---|---|
| `AVAWorld` | `VAWorld` | Owns the SDK world. One per map |
| `AVAEmitter` | `VAEmitter` | A raytraced point with no sound. Base of the listener and the raytraced sources |
| `AVAListener : AVAEmitter` | `VAListener` | The point everything is muffled relative to |
| `AVARaytracedSource : AVAEmitter` (abstract) | `VARaytracedSource` | Base for sources that are emitters themselves. Owns the playback |
| `AVASource : AVARaytracedSource` | `VASource` | Plays a `USoundBase` |
| `AVAStreamSource : AVARaytracedSource` | `VAStreamSource` | Plays PCM pushed at runtime |
| `AVAInputStreamSource : AVAStreamSource` | `VAInputStreamSource` | A stream fed by a capture device |
| `AVANetworkedStreamSource : AVAStreamSource` | `VANetworkedStreamSource` | An empty subclass, so netcode can find it |
| `AVASourceRelative` | `VASourceRelative` | A 2D sound with the listener's reverb. Not raytraced |
| `AVASourceLeech` | `VASourceLeech` | A spatialised sound that reuses another emitter's muffling and reverb |
| `AVASourceAmbient` | `VASourceAmbient` | A 2D sound filtered by the listener's ambient filter |
| `UVAVisualisation` | `VAVisualisation` | Scene component on an emitter that draws where its rays land |
| `UVALandscapeSettingsComponent` ("VALandscapeSettings") | none | Component on a landscape that overrides the VAWorld's `LandscapeLOD` for it and its streaming proxies |
| `UVAMeshMaterialUserData` ("VAMeshMaterial") | none (Godot tags nodes with `vercidium_audio_material` metadata) | Asset User Data on a `UStaticMesh` (one on a component is ignored and warns, `WarnIfOnComponent`): a default material, per-slot materials, permeation material, `PropagateMode` and `MeshLOD` for every placement of the mesh, or an `AudioMesh` raytraced in its place |
| `FVAMaterialChoice` (`VAMaterialTypes.h`) | none | A built-in `EVAMaterial` or a material asset, used by VAMeshMaterial and the VAWorld's material maps |
| `UVADefaultMaterial`, `UVACustomMaterial` | `VADefaultMaterial`, `VACustomMaterial` | DataAssets listed in `AVAWorld::Materials` |
| `UVAWorldSubsystem` | `find_va_world()` | Tracks the map's `AVAWorld` |
| `FVASourcePlayback` | `ALSource` | Owns a source's audio components, filter and reverb send |

Property names are the Godot names in PascalCase (`b` prefix for bools), in the categories `Reverb`, `Muffling`, `Ambience`, `Advanced` and `Debug Rendering` under `Vercidium Audio|`.

# Architecture

## Finding the world

Nothing holds a reference to the `AVAWorld`. It registers with the map's `UVAWorldSubsystem` on BeginPlay, and everything else calls `AVAWorld::Find`. An emitter that begins play first binds `OnWorldRegistered` and joins when the world arrives. A second `AVAWorld` in the same map logs an error and is ignored. Geometry doesn't register at all, the `AVAWorld` finds it (see "Geometry").

`OnWorldUnregistered` is broadcast last, after `vaWorldDestroy`, and emitters wait for the next `AVAWorld`. Seamless travel moves kept actors with no EndPlay or BeginPlay, so emitters rebind through `BoundSubsystem` (`AVAEmitter::PostRename`). The new `AVAWorld` finds kept geometry through the new level's `Actors`.

## Emitter lifecycle

1. `TryInitializeEmitter` resolves the world, runs `ValidateConfig`, then `AttachToWorld`: `CreateEmitter`, `InitializeTypeSpecific` (pushes properties) and `AVAWorld::RegisterEmitter`. Properties are pushed before the handle joins the world
2. Every non-listener emitter is automatically a target of the current listener. There is no target list to configure
3. `LeaveWorld` runs `DeinitializeTypeSpecific`, detaches and calls `ReleaseEmitter`, which calls `vaWorldRemoveEmitter`
4. The SDK calls `OnRemoved` once no raytracing thread reads the emitter (possibly after the reverb tail). The handle goes to `AVAWorld::DeferEmitterDestroy`, or `OrphanedEmitters` if the actor is gone, and is destroyed after the next `vaWorldUpdate`. Never call `vaEmitterDestroy` before `OnRemoved` has fired, it returns `VA_ERROR_IN_USE`
5. `AVAWorld::EndPlay` runs `vaWorldWait`, destroys primitives, `vaWorldDestroy`, then every handle it still owns

`bAutoDestroy` on `AVASource` uses `BeginFinalRemoval`, which keeps the handle so `OnRemoved` reaches the actor, which then destroys itself. If it ends play during that wait, `ReleaseEmitter` must not call `vaWorldRemoveEmitter` again (it returns `VA_NOT_FOUND`).

`bRaytraceOnce` and `SetSuspended(true)` are applied in `AVAEmitter::Tick` on the first tick where `IsReadyToPlay()` is true, never earlier, or the emitter has no reverb or muffling to keep. Suspending (`VASuspendHandle`) also removes the handle from the listener's targets and holds its last muffling in an `FVAHeldMuffling`, which `VAGetMufflingResult` returns instead of the live filter. `SetSuspended(false)` (`VAResumeHandle`) re-adds the target, keeps the held muffling until the listener has raytraced it again so `IsReadyToPlay()` never drops, and clears `bRaytraceOnce`. `WirePendingTargets` skips suspended handles. `PlaySoundAtLocation` one-shots do the same through `FVAOneShot::HeldMuffling`.

SDK callbacks run inside `vaWorldUpdate`. They only set flags or queue, and `AVAWorld::Tick` broadcasts the Blueprint delegates after `vaWorldUpdate` returns, so a handler can't re-enter the SDK.

With `bEmittersOutsideTheWorldAreMuffled` on, `AVAWorld::IsSilencedByBounds` is the one check for silencing sounds outside the world bounds (`VACanStartOneShot`, `UpdateOneShots`, `VAApplyBoundsRules`). `AVAWorld::IsOutsideBounds` is the same test without the setting. Don't use `vaEmitterGetWithinWorldBounds` for this, it's false until the emitter is first processed.

## Listeners

Every listener in a world shares one SDK emitter, held by the current listener (`bCurrent`, `MakeCurrent()`). `AVAWorld::SetCurrentListener` hands the handle over, so targets stay connected. When the current listener leaves, the first remaining one is promoted. A `UVAVisualisation` on a listener follows the handle (the Godot plugin doesn't do this yet).

## Geometry

There is no registration point: the `AVAWorld` scans for geometry itself (`VAWorldPrimitives.cpp`). `AddWorldGeometry` (BeginPlay and `RebuildPrimitives`, every visible level) -> `AddLevelGeometry` (also from `OnLevelAddedToWorld`, which covers streamed sublevels, World Partition cells and level instances, as a level instance's level is added like any other) -> `AddActorGeometry` -> `AddActorPrimitives` -> `AddComponentPrimitives`. Only add the contents of a visible level, as `AddBinding` doesn't dedupe.
- `AddActorGeometry` considers actors with a static mesh, shape or landscape collision component, and skips an actor if any of its static mesh components is already bound. `OnEndPlay` is only bound once a binding was actually added, so untagged actors don't all get the delegate
- `SetStaticMesh` has no event and usually runs after `SpawnActor`, so the `AddOnActorSpawnedHandler` callback only queues actors (`PendingSpawnedActors`), added in `AVAWorld::Tick` (`AddSpawnedGeometry`). Tests that spawn and count primitives need a `Tick()` first
- `SyncPrimitive(actor)` removes and re-adds the actor and every actor attached below it (`CollectActorTree`, which doesn't look into level instances)
- Untagged geometry (no material from any source below) is ignored. There's no actor-level material, no inheritance down attach chains or into level instances, and no per-placement override

Materials are resolved per static mesh component by `AVAWorld::ResolvePrimitiveSettings(meshComponent, outSettings, outInvalid)`, which fills an `FVAPrimitiveSettings` (material id, `SlotMaterialIDs`, `PermeationMaterialID`, flat transmission, `PropagateMode`, `MeshLOD`) for the `Add*Primitive(s)` functions. The bake (`ForEachBakeTargetOnActor`) uses it too. Each `StaticMaterials` slot resolves to the first of:
1. The VAMeshMaterial's `SlotMaterials` entry by `MaterialSlotName` (`FindSlotMaterialID`). `bIgnore` gives `INDEX_NONE`
2. The slot's render material (`ResolveRenderMaterial`): `RenderMaterialMap` over the `UMaterialInstance::Parent` chain, child first. Component `OverrideMaterials` aren't read
3. That render material's `GetPhysicalMaterial()` (`ResolvePhysicalMaterial`): `PhysicalMaterialMap`. The engine's `DefaultPhysicalMaterial` never matches, even if mapped
4. The VAMeshMaterial's `Material`
5. Otherwise `INDEX_NONE` (ignored). A mesh with every slot ignored adds nothing

The primitive's material (`MaterialId`, used by simple collision and convex hulls, and by the SDK for Air triangles) is the VAMeshMaterial's `Material`. Without a VAMeshMaterial it's the collision physical material if the mesh has simple collision and that's matched (`ResolveCollisionMaterial`: the BodyInstance override if set, even if unmatched, else the BodySetup's `PhysMaterial`), else the material most slots resolve to (ties go to the earliest slot). Untagged meshes use `PropagateMode All`, LOD 0 and no flat transmission. A mesh whose `GetCollisionTraceFlag()` is `CTF_UseComplexAsSimple` (set on it, or through the project's default) always gets `Visuals`, whatever its VAMeshMaterial says, and its collision physical material isn't matched, as physics ignores its simple collision.

Audio mesh redirect: `UVAMeshMaterialUserData::GetAudioMesh(mesh)` returns the VAMeshMaterial's `AudioMesh`, else the mesh itself, and every read of a component's mesh goes through it (`ResolvePrimitiveSettings`, `GetSimpleCollision`, `GetMeshRenderTriangles`, `AddStaticMeshPrimitives`, `ForEachBakeTargetOnActor`, `RefreshMeshDefaults`). So the audio mesh's collision, render triangles, slots and own VAMeshMaterial (or the maps) are used, the redirecting VAMeshMaterial's other settings are ignored, the audio mesh is the bake target, and non-spline placements share one `FVAMeshKey` keyed on the audio mesh. The component's transform, instancing, `BodyInstance` (for `ResolveCollisionMaterial`), collision object type and bounds still come from the real component. Chains and self redirects aren't followed and warn once per mesh (`WarnOncePerMesh`). A redirected `USplineMeshComponent` gets no simple collision (it can't be bent): `All`/`Visuals` bend the audio mesh's render triangles, `Colliders` adds nothing and warns once if the audio mesh has simple collision.

Shapes go through `PassesCollisionFilter` + `ResolveCollisionMaterial(shape->BodyInstance, shape->GetBodySetup())` and ignore `PropagateMode`. Landscape collision components use their proxy's `DefaultPhysMaterial` (layer physical materials can't be represented). 4.27 and 5.5 read the BodyInstance override through the static `FBodyInstance::GetSimplePhysicalMaterial`, treating the engine default as unset.

Render and physical materials are only matched through the two maps, never by asset name, so users set up every mapping explicitly. A map entry whose asset isn't in `Materials` warns and counts as unmatched. Before play, `GetCustomMaterialId` returns the ID BeginPlay will assign (1000 and up, in `Materials` order, skipping duplicates), so the bake can resolve custom materials.

`RenderMaterialCache` and `PhysicalMaterialCache` (`TObjectKey` -> material ID or `INDEX_NONE`) cache slot and body resolves, only while `World` exists. `ClearMaterialCache()` runs in `RebuildPrimitives`, `SyncMaterials`, `SyncPrimitive` and EndPlay, so a Blueprint that edits a map must call `SyncPrimitive` or `RebuildPrimitives`. Editing the maps in the Details panel calls `RebuildPrimitives`. The public `ResolveRenderMaterial`/`ResolvePhysicalMaterial` aren't cached. `UVAMeshMaterialUserData::OnObjectPropertyChanged` refreshes running worlds when a VAMeshMaterial is edited, added or removed, a mesh's `StaticMaterials` change, a render material's `Parent`/`PhysMaterial`, a `UBodySetup`'s `PhysMaterial`, a component's `BodyInstance` or a landscape's `DefaultPhysMaterial` change.

Per-triangle materials: `GetRenderTriangles` reads the LOD's index buffer section by section and returns each triangle's `FStaticMeshSection::MaterialIndex`. `FVAMeshKey` includes `SlotMaterials` (Air for slots equal to the primitive's material, `INDEX_NONE` for ignored), built by `MakeRenderMeshKey`, so placements with the same overrides share one `VAMesh`. `ReadRenderTriangles` drops ignored slots' triangles, and `AcquireSharedMesh` always calls `vaMeshCreateWithMaterials` (NULL materials when every kept triangle is Air). `AddMeshPrimitive` also adds the component's `PermeationMaterialID` to the key, and `AcquireSharedMesh` sets it on the new mesh with `vaMeshSetPermeationMaterial`, since the SDK has no per-primitive permeation material. `AVAWorld::GetMeshRenderTriangles` returns a component's mesh-space triangles plus each triangle's effective material, as the SDK has no per-triangle material getter. `FVABakedMesh::TriangleSlots` stores a slot per triangle (empty or mismatched means slot 0), and cooked builds re-resolve slots from `StaticMaterials[i].MaterialSlotName`.

- Shape components and simple collision become SDK prisms, spheres and capsules. Convex hulls and render triangles become mesh primitives, sharing triangle data through `AVAWorld::SharedMeshes`
- A zero-thickness simple collision box (e.g. `/Engine/BasicShapes/Plane`) becomes an SDK plane, as a thin prism leaks bouncing rays. Planes always use flat transmission
- The SDK's mesh triangle test is one-sided. Render triangles already have the right winding, but convex hull winding varies, so each hull triangle is faced away from the hull's centre
- Unreal has no global attach event, so late-attached children, runtime ISM instances and swapped meshes are only picked up by `AVAWorld::SyncPrimitive`
- Landscapes add one SDK heightmap per `ULandscapeHeightfieldCollisionComponent`, read from its collision heightfield. Its LOD comes from `ResolveLandscapeLOD`: the `UVALandscapeSettingsComponent` on the proxy, then on its `GetLandscapeActor()` (for World Partition streaming proxies), else `AVAWorld::LandscapeLOD`. The component calls `RefreshLandscape` from its setters and `OnRegister`/`OnUnregister` (Details panel edits re-register it), only while the landscape has begun play. Heightmaps always use flat transmission
- Skeletal meshes, spline meshes and BSP brushes aren't supported

## Audio seams

An FMOD backend is planned, so raytracing, lifecycle and geometry code must not touch `UAudioComponent` or submixes directly. Audio-mixer calls stay behind:
- `FVASourcePlayback` (audio components, filter, multipliers, dry toggle, reverb send)
- `VAFilterConversion.h` (muffling result to volume and cutoff)
- `AVAWorld::OnReverbUpdated` and `AVAListener::ApplyListenerReverb` (reverb and pan, from the SDK's reverb-updated callback)

Reverb sends always go through `VASetReverbSend` (pre distance attenuation, so the reverb hears the sound at full level wherever the player is), never `UAudioComponent::SetSubmixSend` (post attenuation). Submix effects always go through `VAAddSubmixEffect`, never `UAudioMixerBlueprintLibrary::AddSubmixEffect`, since in a cooked game the submix may not be registered yet at BeginPlay.

# Intentional differences from the Godot plugins

Don't "fix" these:
- Unreal's audio mixer instead of OpenAL Soft, so no `ALManager`, distance model, master volume or EFX. Distance falloff comes from `USoundAttenuation`, and Sound Cues cover Godot's `streams`, `pitch_randomness`, `volume_randomness_db` and `playback_no_repeat`
- Grouped reverbs map to `GroupedSubmixes`. `FSubmixEffectReverbSettings` has no echo, modulation, LF decay ratio or reference frequency, so those are dropped, and reverb can only be panned left/right
- Reverb sends are pre distance attenuation and never scaled by it, so a room's reverb keeps building while the player is far away. Instead, `VASetReverbSend` measures each sound's distance attenuation on the audio thread (from its wave instance, into `FVASourcePlayback::GetDistanceAttenuation`), `VAApplyHandleResults` reports it to `AVAWorld::ReportGroupedReverbDistanceAttenuation` each tick, and `UpdateGroupedReverbDistanceGains` sets the average as the grouped reverb's output `DistanceGain` in `VASubmixEffectDirectionalPan`, kept while nothing is playing into it. The listener's reverb submix has no distance gain. Don't add a custom distance curve for reverb. On 5.x `DisableManualSendClamp` lets a grouped send go up to `VA_MAX_GROUPED_REVERB_SEND_LEVEL` (20) to make up for the muffled volume, and the grouped reverb's relative gainLF/gainHF is applied to the submix output by `VASubmixEffectDirectionalPan` (a volume and a one-pole low pass), so a ringing tail follows the listener. 4.27 clamps sends to [0, 1], so it scales the send by gainLF and the output only applies the low pass (`VA_REVERB_GAIN_ON_OUTPUT`)
- Sounds must use the "Play When Silent" virtualization mode, or a fully muffled sound stops
- `BakeGeometry` and the bake commandlet exist because cooked builds drop CPU mesh data. `FVABakedMesh` is keyed by soft mesh path + `MeshLOD` and stores a material slot per triangle, and `AddStaticMeshPrimitives` falls back to `FindBakedMesh` when there's no live render data. Don't set `bAllowCPUAccess` on meshes at runtime instead, it doesn't survive cooking and dirties users' assets
- Units are cm (`MetersPerUnit = 0.01`) with `VACoordinateSystemUnreal`
- Materials are DataAssets rather than scene nodes, and geometry is tagged through its assets (VAMeshMaterial, render material and physical material maps) rather than per-node metadata. Godot nodes have one material, so per-slot materials and the material maps have no Godot equivalent yet
- `bAutoCapture` on `AVAInputStreamSource`, `bAutoFollowCamera` and `ListenerReverbSubmix` on `AVAListener`, `bAirAbsorptionEnabled`, `BoundsFollow` and `BoundsUpdateDistance` on `AVAWorld` are Unreal-only
- PIE is in-process, so there is no debugger relay: `PostEditChangeProperty` on the PIE actor reaches the running world

# Building and testing

The automation tests live in a separate host project (`vaudio-unreal-devproject`, module `VaudioUnrealTests`), as `VAudio.<scenario>` tests matching the Godot plugins' scenario names. They assert on raytracing results, not audio output, so everything must keep working with no audio device (`-nosound`). When that project is available you may build and run the tests yourself, with the Unreal editor closed. Otherwise the user builds and reports errors.

# Coding guidelines

- Prefer uppercase ID over Id, e.g. `GetMaterialId` should be `GetMaterialID`
- Log with the macros in `Private/VALog.h` (`VA_LOG`, `VA_WARN`, `VA_ERROR`, plus `_NAMED` and `_RESULT` variants). On-screen messages don't exist in Shipping, so never use `GEngine->AddOnScreenDebugMessage` as the only channel
- Messages are read by someone working in the editor, so say what's wrong and what to change rather than naming internal functions
- Use camelCase for variable names, not capitalised names (`listener`, not `Listener`) or single acronyms (`position`, not `P`)

## Unreal Engine 4.27

The repo source is plain 5.x, and only builds on 4.27 once its marker blocks are resolved (4.27 users get the resolved source from the release zip). 4.27's UHT rejects any `#if` in a parsed header other than `WITH_EDITOR`, `WITH_EDITORONLY_DATA`, `0` or `1`, so anything that differs between engines inside a `UCLASS`/`USTRUCT` body is a marker block, never `UE_VERSION_OLDER_THAN`:

```cpp
#if 0 // VA_UE4
	// 4.27 branch
#else // VA_UE4
	// 5.x branch
#endif // VA_UE4
```

- No `TObjectPtr`, use raw pointers
- No container `IsEmpty()`, use `Num() == 0`
- `VAActorName` instead of `GetActorNameOrLabel`, and the other helpers in `VAEngineCompat.h`
- `FVAVector3f`/`FVAVector2f` instead of `FVector3f`/`FVector2f` outside reflected members
- Mixing float and double literals in one call still needs care, e.g. `FMath::Clamp` with a float value and `1.0` bounds is ambiguous
- 4.27's UHT rejects `double` in Blueprint-exposed members, so those use a marker block, and `VABlueprintReal` is the matching type in plain C++
- World Partition and Level Instances are compiled out
- Launcher 4.27 is PhysX, so convex hulls and `FVALandscapeHeightfield` have a `UE_VERSION_OLDER_THAN(5, 0, 0) && !WITH_CHAOS` path
- Slate has no SVG brushes, so `VAEditorStyle` uses PNGs rendered from `VALogo.svg`
- Assets saved by 5.x don't load, so the committed `Content/Icons` are 5.x and the release zip's are generated by 4.27

## Unreal Engine 5.5 and 5.6

The repo source builds on 5.5 and 5.6 as is, with no marker blocks.

- 5.5's engine API differences are guarded with `UE_VERSION_OLDER_THAN(5, 6, 0)`, often by widening an existing 4.27 branch (e.g. the BodyInstance override and `UMaterialExpressionPerInstanceCustomData` in `VAVisualisation.cpp`). 5.6 needs no guards of its own
- Assets saved by 5.7 or later don't load, so the 5.5 and 5.6 release zips' `Content/Icons` are generated by those engines, like 4.27's

## Actor Initialisation

If an actor is configured incorrectly, disable it with `SetActorTickEnabled(false)`, rather than letting `if (!AudioWorld)` or `if (!Emitter)` checks pollute the rest of the code, e.g. in `VASourceRelative.cpp`:

```cpp
if (SourceSounds.Num() == 0)
{
	VA_WARN_NAMED(TEXT("Has no SourceSounds and will not play sound"));
	SetActorTickEnabled(false);
	return;
}
```

Actor BeginPlay order isn't guaranteed, so never require another actor (e.g. the listener or the VAWorld) to have begun play first. Wait for it in Tick or on the subsystem's delegates instead, or let `AVAWorld` wire things up when it registers.

## VAResult Handling

When a va* function returns a VAResult, handle every documented return code, and never `check(result == VA_SUCCESS)`, e.g. in `VAListener.cpp`:

```cpp
VAResult result = vaEmitterAddTarget(Emitter, target);

switch (result)
{
	case VA_SUCCESS:
	case VA_ALREADY_EXISTS:
		break;

	case VA_NOT_ADDED_TO_WORLD:
		VA_ERROR_NAMED(TEXT("Failed to add target '%s' as it has not been added to the same world as this listener."), *name);
		break;

	default:
		VA_ERROR_NAMED_RESULT(result, TEXT("Failed to add target '%s'."), *name);
		break;
}
```
