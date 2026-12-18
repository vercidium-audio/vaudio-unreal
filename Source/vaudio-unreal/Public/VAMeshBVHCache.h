// AI-created

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

#include "vaudio.h"

// Saved BVH data of the meshes used while the editor is open, backed by the Derived Data Cache. Only worker threads use the Derived Data Cache, as it may be on a network.
class VAUDIOUNREAL_API FVAMeshBVHCache
{
public:
	using FData = TSharedPtr<const TArray<uint8>, ESPMode::ThreadSafe>;

	static void Startup();

	// Waits for running workers, and stops new ones from starting. Must be called before the SDK is unloaded
	static void Shutdown();

	// The data for this key if it's in memory, else null. Never blocks on the Derived Data Cache
	static FData Find(const FString& key);

	// Get the data for this key on a worker thread. If it isn't in the Derived Data Cache, it's built from vertices and stored there, or left missing if there are none
	static void Request(const FString& key, TArray<VAVector>&& vertices = TArray<VAVector>());

	// Block until every request has finished
	static void WaitForPending();

	// For tests

	// How many times data was built rather than found, since the editor started
	static int32 GetBuildCount();

	// Forget the data in memory, but not in the Derived Data Cache
	static void ClearMemory();

	// Added to every key, so a test doesn't find data from an earlier run
	static void SetKeySalt(const FString& salt);
};

#endif
