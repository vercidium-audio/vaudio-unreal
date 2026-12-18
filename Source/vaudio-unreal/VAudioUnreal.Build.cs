// Human-reviewed

using System.IO;
using UnrealBuildTool;

public class VaudioUnreal : ModuleRules
{
    public VaudioUnreal(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "PhysicsCore", "AudioMixer", "MeshDescription", "StaticMeshDescription", "AudioCaptureCore" });
        PrivateDependencyModuleNames.AddRange(new string[] { "Projects", "Landscape" });

#if UE_5_0_OR_LATER
        PrivateDependencyModuleNames.Add("Chaos");
#else
        // 4.27 is PhysX unless the engine is rebuilt with Chaos, and the landscape heightfield is read from whichever one it uses
        SetupModulePhysicsSupport(Target);
        CppStandard = CppStandardVersion.Cpp17;
#endif

        if (Target.bBuildEditor)
        {
            PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "MaterialEditor", "DerivedDataCache" });
        }

        // The SDK is vendored inside the plugin, and its shared library is staged into Binaries/ThirdParty/vaudio/<platform>, where FVaudioUnrealModule::StartupModule loads it from
        string sdkPath = Path.Combine(ModuleDirectory, "..", "ThirdParty", "vaudio");
        PublicIncludePaths.Add(Path.Combine(sdkPath, "include"));

        string platform;
        string library;

        bool linux = Target.Platform == UnrealTargetPlatform.Linux;
#if UE_5_0_OR_LATER
        bool linuxArm64 = Target.Platform == UnrealTargetPlatform.LinuxArm64;
        linux |= linuxArm64;
#else
        bool linuxArm64 = false;
#endif

        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            platform = "Win64";
            library = "vaudionative.dll";

#if UE_5_2_OR_LATER
            // arm64 games get the ARM64 SDK in its own folder, so an arm64+x64 package keeps both DLLs. arm64ec loads the x64 one
            if (Target.Architecture == UnrealArch.Arm64)
            {
                platform = "Win64-arm64";
            }
#endif
        }
        else if (linux)
        {
            platform = linuxArm64 ? "LinuxArm64" : "Linux";
            library = "libvaudionative.so";
        }
        else if (Target.Platform == UnrealTargetPlatform.Mac)
        {
            platform = "Mac";
            library = "libvaudionative.dylib";
        }
        else
        {
            throw new BuildException("vaudio-unreal doesn't support " + Target.Platform + ", only Win64, Linux, LinuxArm64 and Mac");
        }

        string libPath = Path.Combine(sdkPath, "lib", platform);
        string libraryPath = Path.Combine(libPath, library);

        if (!File.Exists(libraryPath))
        {
            throw new BuildException("Vercidium Audio SDK not found at " + libraryPath + ". Download the SDK from vercidium.com and copy it into " + sdkPath + " (see the README)");
        }

        string binariesPath = Path.Combine("$(PluginDir)", "Binaries", "ThirdParty", "vaudio", platform);
        PublicDefinitions.Add("VA_LIBRARY_NAME=TEXT(\"" + library + "\")");
        PublicDefinitions.Add("VA_LIBRARY_PLATFORM=TEXT(\"" + platform + "\")");

        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            PublicAdditionalLibraries.Add(Path.Combine(libPath, "vaudionative.lib"));
            PublicDelayLoadDLLs.Add(library);
        }
        else
        {
            PublicAdditionalLibraries.Add(libraryPath);

            // The module links the library by name, so the loader must find it before StartupModule runs. UBT turns this into an $ORIGIN-relative rpath
            PublicRuntimeLibraryPaths.Add(Path.Combine(PluginDirectory, "Binaries", "ThirdParty", "vaudio", platform));

            // On Linux, UBT makes that rpath relative through the building machine's engine folder, which a packaged game doesn't have, so put the library beside the executable instead ($ORIGIN is always in its rpath)
            if (linux && Target.LinkType == TargetLinkType.Monolithic)
            {
                binariesPath = "$(TargetOutputDir)";
            }
        }

        RuntimeDependencies.Add(Path.Combine(binariesPath, library), libraryPath);

        // Load the debug window for the dev SDK
        string[] debugWindowFiles = Target.Platform == UnrealTargetPlatform.Win64 ? new string[] { "vaudio-debug-window.exe", "glfw3.dll" }
                                                                          : linux ? new string[] { "vaudio-debug-window", "libglfw.so.3" }
                                                                                  : new string[] { "vaudio-debug-window", "libglfw.3.dylib" };

        foreach (string file in debugWindowFiles)
        {
            string source = Path.Combine(libPath, file);

            if (File.Exists(source))
            {
                RuntimeDependencies.Add(Path.Combine(binariesPath, file), source);
            }
        }
    }
}
