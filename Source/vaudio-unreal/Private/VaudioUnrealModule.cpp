// AI-created

#include "VaudioUnrealModule.h"
#include "VAEngineCompat.h"
#include "VALog.h"
#include "VAMeshBVHCache.h"
#include "VAMeshMaterialUserData.h"

#include "Engine/Engine.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"

#include "vaudio.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include <delayimp.h>
#else
#include <dlfcn.h>
#endif

static bool GSdkLoaded = false;
static void* GSdkHandle = nullptr;

void FVaudioUnrealModule::StartupModule()
{
	VA_LOG(TEXT("Startup"));

	LoadSdk();

	// GEngine is not guaranteed to be valid yet at module startup, so defer until the engine has finished initialising
	PostEngineInitHandle = VAOnPostEngineInit().AddRaw(this, &FVaudioUnrealModule::OnPostEngineInit);

#if WITH_EDITOR
	FVAMeshBVHCache::Startup();
	ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddStatic(&UVAMeshMaterialUserData::OnObjectPropertyChanged);
	ObjectTransactedHandle = FCoreUObjectDelegates::OnObjectTransacted.AddStatic(&UVAMeshMaterialUserData::OnObjectTransacted);
	EditedMeshTickerHandle = VATicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&UVAMeshMaterialUserData::TickEditedMeshes));
#endif
}

void FVaudioUnrealModule::LoadSdk()
{
	TSharedPtr<IPlugin> plugin = IPluginManager::Get().FindPlugin(TEXT("vaudio-unreal"));

	if (!plugin.IsValid())
	{
		VA_ERROR(TEXT("Failed to find the vaudio-unreal plugin, so the Vercidium Audio SDK can't be loaded."));
		return;
	}

	FString libraryPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(plugin->GetBaseDir(), TEXT("Binaries"), TEXT("ThirdParty"), TEXT("vaudio"), VA_LIBRARY_PLATFORM, VA_LIBRARY_NAME));

#if PLATFORM_WINDOWS
	// Only a build stages the library into Binaries, so a Blueprint-only project using the prebuilt plugin loads it from where the user copied it
	if (!FPaths::FileExists(libraryPath))
	{
		libraryPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(plugin->GetBaseDir(), TEXT("Source"), TEXT("ThirdParty"), TEXT("vaudio"), TEXT("lib"), VA_LIBRARY_PLATFORM, VA_LIBRARY_NAME));
	}

	if (!FPaths::FileExists(libraryPath))
	{
		VA_ERROR(TEXT("The Vercidium Audio SDK library is missing from '%s'. Copy the SDK into the plugin's Source/ThirdParty/vaudio folder (see the README)."), *libraryPath);
		return;
	}

	// A retry after a version or precision mismatch already has the library mapped, and the file is locked so it can't have changed
	if (!GSdkHandle)
		GSdkHandle = FPlatformProcess::GetDllHandle(*libraryPath);

	if (!GSdkHandle)
	{
		VA_ERROR(TEXT("Failed to load the Vercidium Audio SDK from '%s'."), *libraryPath);
		return;
	}
#else
	// The module links the library directly, so the dynamic linker has already loaded it via rpath. Loading the staged copy by path as well would map a second, unused instance
	Dl_info info;

	if (dladdr(reinterpret_cast<void*>(&vaGetVersion), &info) && info.dli_fname)
	{
		libraryPath = FPaths::ConvertRelativePathToFull(UTF8_TO_TCHAR(info.dli_fname));
	}
#endif

	int major = 0;
	int minor = 0;
	int patch = 0;
	vaGetVersion(&major, &minor, &patch);

	// The header the plugin was compiled against must match the library, otherwise struct layouts and functions may differ
	if (major != VA_VERSION_MAJOR || minor != VA_VERSION_MINOR)
	{
		VA_ERROR(TEXT("The Vercidium Audio SDK library is v%d.%d.%d, but the plugin was built against vaudio.h v%d.%d.%d. Copy the matching library into the plugin's Source/ThirdParty/vaudio folder."), major, minor, patch, VA_VERSION_MAJOR, VA_VERSION_MINOR, VA_VERSION_PATCH);
		return;
	}

	// Both precisions' libraries have the same name, and every position, size and transform has a different layout in each
	int floatSize = vaGetFloatSize();

	if (floatSize != VA_FLOAT_SIZE)
	{
		const TCHAR* libraryPrecision = floatSize == 8 ? TEXT("double") : TEXT("single");
		VA_ERROR(TEXT("The Vercidium Audio SDK library at '%s' is the %s precision build, but the plugin needs the %s precision one (%s) on this engine version. Copy its header and libraries into the plugin's Source/ThirdParty/vaudio folder."), *libraryPath, libraryPrecision, TEXT(VA_SDK_PRECISION_NAME), TEXT(VA_SDK_FOLDER_NAME));
		return;
	}

#if PLATFORM_WINDOWS
	// Bind every delay-loaded SDK function now, so no call goes through the linker's delay-load stub. On a Clang-built engine, functions first called through the stub received garbage float arguments
	HRESULT bindResult = __HrLoadAllImportsForDll(TCHAR_TO_ANSI(VA_LIBRARY_NAME));

	if (FAILED(bindResult))
	{
		VA_ERROR(TEXT("Failed to bind the Vercidium Audio SDK's functions from '%s' (HRESULT 0x%08x)."), *libraryPath, (uint32)bindResult);
		return;
	}
#endif

	GSdkLoaded = true;
	VA_LOG(TEXT("Loaded Vercidium Audio SDK v%d.%d.%d from '%s'"), major, minor, patch, *libraryPath);
}

bool FVaudioUnrealModule::IsSdkLoaded()
{
	return GSdkLoaded;
}

bool FVaudioUnrealModule::EnsureSdkLoaded()
{
	if (!GSdkLoaded)
		LoadSdk();

	return GSdkLoaded;
}

void FVaudioUnrealModule::OnPostEngineInit()
{
	VA_LOG(TEXT("PostEngineInit - clearing on screen debug messages"));

	check(GEngine);
	GEngine->ClearOnScreenDebugMessages();
}

void FVaudioUnrealModule::ShutdownModule()
{
	VA_LOG(TEXT("Shutdown"));

	VAOnPostEngineInit().Remove(PostEngineInitHandle);

#if WITH_EDITOR
	FVAMeshBVHCache::Shutdown();
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
	FCoreUObjectDelegates::OnObjectTransacted.Remove(ObjectTransactedHandle);
	VATicker::GetCoreTicker().RemoveTicker(EditedMeshTickerHandle);
#endif

	if (GEngine)
	{
		VA_LOG(TEXT("Shutdown - clearing on screen debug messages"));
		GEngine->ClearOnScreenDebugMessages();
	}

	GSdkLoaded = false;

	if (GSdkHandle)
	{
		FPlatformProcess::FreeDllHandle(GSdkHandle);
		GSdkHandle = nullptr;
	}
}

IMPLEMENT_MODULE(FVaudioUnrealModule, VaudioUnreal)
