// AI-created

#include "VAMeshBVHCache.h"

#if WITH_EDITOR

#include "VAWorld.h"
#include "VAEngineCompat.h"
#include "VALog.h"

#include "Async/Async.h"
#include "DerivedDataCacheInterface.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CoreDelegates.h"
#include "Misc/ScopeLock.h"
#include "Misc/SecureHash.h"

#include <atomic>

#if !UE_VERSION_OLDER_THAN(5, 0, 0)
#include "StaticMeshCompiler.h"
#endif

struct FVAMeshBVHCacheEntry
{
	FVAMeshBVHCache::FData Data;

	// What a pending worker builds from, if the Derived Data Cache doesn't have the data
	TArray<VAVector> Vertices;
	bool bPending = false;
};

// Guards GEntries, GKeySalt and GShuttingDown
static FCriticalSection GCacheLock;
static TMap<FString, FVAMeshBVHCacheEntry> GEntries;
static FString GKeySalt;
static bool GShuttingDown = false;

static std::atomic<int32> GPendingCount{ 0 };
static std::atomic<int32> GBuildCount{ 0 };

static FDelegateHandle GMapOpenedHandle;
static FDelegateHandle GPreExitHandle;
static VATickerHandle GPrefetchTickerHandle;
static bool GPrefetchOnTick = false;

static FVAMeshBVHCache::FData BuildData(const TArray<VAVector>& vertices)
{
	VAMeshBVHData built;
	VAResult result = vaMeshCreateBVHData(vertices.GetData(), vertices.Num(), &built);

	if (result != VA_SUCCESS)
	{
		// VAReport is for the game thread
		UE_LOG(LogVAudio, Warning, TEXT("Failed to create a mesh's BVH data, so it's built each time the mesh loads. Error code: %d"), (int32)result);
		return nullptr;
	}

	FVAMeshBVHCache::FData data = MakeShared<TArray<uint8>, ESPMode::ThreadSafe>(static_cast<const uint8*>(built.data), built.size);
	vaMeshFreeBVHData(&built);
	GBuildCount++;
	return data;
}

static void RunRequest(const FString& key)
{
	// Hashed to fit the cache's key length limit. Includes the SDK version, as another version's data may not load
	FString version = FString::Printf(TEXT("%d_%d_%d"), VA_VERSION_MAJOR, VA_VERSION_MINOR, VA_VERSION_PATCH);
	FString cacheKey = FDerivedDataCacheInterface::BuildCacheKey(TEXT("VAudioMeshBVH"), *version, *FMD5::HashBytes(reinterpret_cast<const uint8*>(*key), key.Len() * sizeof(TCHAR)));

	FVAMeshBVHCache::FData data;
	TArray<VAVector> vertices;
	TArray<uint8> stored;
	bool shuttingDown;

	{
		FScopeLock lock(&GCacheLock);
		shuttingDown = GShuttingDown;
	}

	if (!shuttingDown && GetDerivedDataCacheRef().GetSynchronous(*cacheKey, stored, key) && stored.Num() > 0)
		data = MakeShared<TArray<uint8>, ESPMode::ThreadSafe>(MoveTemp(stored));

	{
		FScopeLock lock(&GCacheLock);
		FVAMeshBVHCacheEntry& entry = GEntries.FindChecked(key);
		vertices = MoveTemp(entry.Vertices);

		if (data.IsValid() || vertices.Num() == 0 || GShuttingDown)
		{
			entry.Data = data;
			entry.Vertices.Empty();
			entry.bPending = false;
			return;
		}
	}

	data = BuildData(vertices);

	if (data.IsValid())
		GetDerivedDataCacheRef().Put(*cacheKey, *data, key);

	FScopeLock lock(&GCacheLock);
	FVAMeshBVHCacheEntry& entry = GEntries.FindChecked(key);
	entry.Data = data;
	entry.Vertices.Empty();
	entry.bPending = false;
}

// Meshes still compile after a map opens in 5.x, and reading their render data would wait for them
static bool PrefetchWhenCompiled(float deltaTime)
{
#if !UE_VERSION_OLDER_THAN(5, 0, 0)
	if (FStaticMeshCompilingManager::Get().GetNumRemainingMeshes() > 0)
		return true;
#endif

	GPrefetchOnTick = false;

	if (UWorld* world = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr)
		for (TActorIterator<AVAWorld> it(world); it; ++it)
			it->PrefetchMeshBVHs();

	return false;
}

void FVAMeshBVHCache::Startup()
{
	{
		FScopeLock lock(&GCacheLock);
		GShuttingDown = false;
	}

	GMapOpenedHandle = FEditorDelegates::OnMapOpened.AddLambda([](const FString&, bool)
	{
		if (GPrefetchOnTick)
			return;

		GPrefetchOnTick = true;
		GPrefetchTickerHandle = VATicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&PrefetchWhenCompiled));
	});

	// The thread pool and the Derived Data Cache are gone by the time modules shut down
	GPreExitHandle = FCoreDelegates::OnEnginePreExit.AddStatic(&FVAMeshBVHCache::Shutdown);
}

void FVAMeshBVHCache::Shutdown()
{
	{
		FScopeLock lock(&GCacheLock);
		GShuttingDown = true;
	}

	FEditorDelegates::OnMapOpened.Remove(GMapOpenedHandle);
	FCoreDelegates::OnEnginePreExit.Remove(GPreExitHandle);

	if (GPrefetchOnTick)
		VATicker::GetCoreTicker().RemoveTicker(GPrefetchTickerHandle);

	GPrefetchOnTick = false;
	WaitForPending();
}

FVAMeshBVHCache::FData FVAMeshBVHCache::Find(const FString& key)
{
	FScopeLock lock(&GCacheLock);
	const FVAMeshBVHCacheEntry* entry = GEntries.Find(GKeySalt + key);
	return entry ? entry->Data : nullptr;
}

void FVAMeshBVHCache::Request(const FString& key, TArray<VAVector>&& vertices)
{
	FString saltedKey;

	{
		FScopeLock lock(&GCacheLock);

		if (GShuttingDown)
			return;

		saltedKey = GKeySalt + key;
		FVAMeshBVHCacheEntry& entry = GEntries.FindOrAdd(saltedKey);

		if (entry.Data.IsValid())
			return;

		// Also given to a worker that's already fetching it, in case it isn't there
		if (entry.Vertices.Num() == 0)
			entry.Vertices = MoveTemp(vertices);

		if (entry.bPending)
			return;

		entry.bPending = true;
		GPendingCount++;
	}

	Async(EAsyncExecution::LargeThreadPool, [saltedKey]
	{
		RunRequest(saltedKey);
		GPendingCount--;
	});
}

void FVAMeshBVHCache::WaitForPending()
{
	while (GPendingCount > 0)
		FPlatformProcess::Sleep(0.001f);
}

int32 FVAMeshBVHCache::GetBuildCount()
{
	return GBuildCount;
}

void FVAMeshBVHCache::ClearMemory()
{
	WaitForPending();

	// Put can still be writing
	GetDerivedDataCacheRef().WaitForQuiescence();

	FScopeLock lock(&GCacheLock);
	GEntries.Empty();
}

void FVAMeshBVHCache::SetKeySalt(const FString& salt)
{
	FScopeLock lock(&GCacheLock);
	GKeySalt = salt;
}

#endif
