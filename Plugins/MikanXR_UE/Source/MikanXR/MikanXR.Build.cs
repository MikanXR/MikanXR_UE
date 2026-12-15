// Copyright (c) 2023 Brendan Walker. All rights reserved.

using UnrealBuildTool;
using System.IO;
using System.Linq;

public class MikanXR : ModuleRules
{
	private string ModulePath
	{
		get
		{
			return ModuleDirectory;
		}
	}

	private string UProjectPath
	{
		get
		{
			return Path.GetFullPath(Path.Combine(ModulePath, "..", "..", "..", ".."));
		}
	}

	private string ThirdPartyPath
	{
		get
		{
			return Path.GetFullPath(Path.Combine(ModulePath, "..", "..", "ThirdParty"));
		}
	}
	private string BinariesPath
	{
		get
		{
			return Path.GetFullPath(Path.Combine(ThirdPartyPath, "MikanXR", "bin"));
		}
	}
	private string LibraryPath
	{
		get
		{
			return Path.GetFullPath(Path.Combine(ThirdPartyPath, "MikanXR", "lib"));
		}
	}

	public MikanXR(ReadOnlyTargetRules Target) : base(Target)
	{
		// Nothing here needs RTTI any more: events are matched by eventTypeName. Windows keeps
		// the flag it has always been built with. Linux and macOS cannot have it, since the
		// engine's classes are compiled without type information there and a module deriving
		// from them with RTTI on fails to link.
		bUseRTTI = Target.Platform == UnrealTargetPlatform.Win64;
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateIncludePaths.Add("MikanXR/Private");
		PrivateIncludePaths.Add(Path.Combine(ThirdPartyPath, "MikanXR", "include"));
		// cgltf decodes the model geometry GLBs the editor serves; header-only, implemented once in MikanGlbGeometry.cpp
		PrivateIncludePaths.Add(Path.Combine(ThirdPartyPath, "cgltf"));

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core"
			}
		);


		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"RHI",
				"RenderCore",
				// Model stencils build one runtime UStaticMesh shared by every capture pass; the
				// shape actor still uses ProceduralMeshComponent.
				"MeshDescription",
				"StaticMeshDescription",
				"ProceduralMeshComponent",
				// Model geometry is fetched as a GLB from the editor's HTTP server
				"HTTP",
				// A recorded avatar's model file is read as glTF JSON, its nodes are matched to
				// bones by the engine's rule for bone names, and the file is named by its SHA-256
				"Json",
				"InterchangeCore",
				"PlatformCrypto",
				"PlatformCryptoTypes"
			}
		);

		// The module that holds the hasher was renamed in 5.6
		bool bHasPlatformCryptoContext = Target.Version.MajorVersion > 5 || Target.Version.MinorVersion >= 6;
		PrivateDependencyModuleNames.Add(bHasPlatformCryptoContext ? "PlatformCryptoContext" : "PlatformCryptoOpenSSL");

		LoadMikanApi(Target);
	}

	public bool LoadMikanApi(ReadOnlyTargetRules Target)
	{
		bool isLibrarySupported = false;
		string PlatformString = "win64";

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			// Add the import libraries of the DLLs the SDK headers export from
			PublicAdditionalLibraries.Add(Path.Combine(LibraryPath, PlatformString, "MikanClientAPI.lib"));
			PublicAdditionalLibraries.Add(Path.Combine(LibraryPath, PlatformString, "MikanClientCore.lib"));
			PublicAdditionalLibraries.Add(Path.Combine(LibraryPath, PlatformString, "MikanSerialization.lib"));

			// Copy MikanCore to project binaries dir
			string MikanCoreDLLPath = Path.Combine(BinariesPath, PlatformString, "MikanClientCore.dll");
			string MikanProjectCoreDLLPath = CopyToProjectBinaries(MikanCoreDLLPath, Target);
			System.Console.WriteLine("Using MikanCore DLL: " + MikanProjectCoreDLLPath);

			// Copy MikanAPI to project binaries dir
			string MikanApiDLLPath = Path.Combine(BinariesPath, PlatformString, "MikanClientAPI.dll");
			string MikanProjectApiDLLPath = CopyToProjectBinaries(MikanApiDLLPath, Target);
			System.Console.WriteLine("Using MikanAPI DLL: " + MikanProjectApiDLLPath);

			// Copy MikanCoreApp to project binaries dir
			string MikanCoreAppDLLPath = Path.Combine(BinariesPath, PlatformString, "MikanCoreApp.dll");
			string MikanProjectCoreAppDLLPath = CopyToProjectBinaries(MikanCoreAppDLLPath, Target);
			System.Console.WriteLine("Using MikanCoreApp DLL: " + MikanProjectCoreAppDLLPath);

			// Copy MikanSerialization to project binaries dir
			string MikanSerializationDLLPath = Path.Combine(BinariesPath, PlatformString, "MikanSerialization.dll");
			string MikanProjectSerializationDLLPath = CopyToProjectBinaries(MikanSerializationDLLPath, Target);
			System.Console.WriteLine("Using MikanSerialization DLL: " + MikanProjectSerializationDLLPath);

			// Copy MikanSharedTexture to project binaries dir
			string MikanSharedTextureDLLPath = Path.Combine(BinariesPath, PlatformString, "MikanSharedTexture.dll");
			string MikanProjectSharedTextureDLLPath = CopyToProjectBinaries(MikanSharedTextureDLLPath, Target);
			System.Console.WriteLine("Using MikanSharedTexture DLL: " + MikanProjectSharedTextureDLLPath);

			// Copy MikanUtility to project binaries dir
			string MikanUtilityDLLPath = Path.Combine(BinariesPath, PlatformString, "MikanUtility.dll");
			string MikanProjectUtilityDLLPath = CopyToProjectBinaries(MikanUtilityDLLPath, Target);
			System.Console.WriteLine("Using MikanUtility DLL: " + MikanProjectUtilityDLLPath);

			// Copy Refureku to project binaries dir
			string RefurekuDLLPath = Path.Combine(BinariesPath, PlatformString, "Refureku.dll");
			string RefurekuProjectDLLPath = CopyToProjectBinaries(RefurekuDLLPath, Target);
			System.Console.WriteLine("Using Refureku DLL: " + RefurekuProjectDLLPath);

			// Copy Spout to project binaries dir
			string SpoutDLLPath = Path.Combine(BinariesPath, PlatformString, "SpoutLibrary.dll");
			string SpoutProjectDLLPath = CopyToProjectBinaries(SpoutDLLPath, Target);
			System.Console.WriteLine("Using Spout DLL: " + SpoutProjectDLLPath);

            // Copy GLEW to project binaries dir
            string GLEWDLLPath = Path.Combine(BinariesPath, PlatformString, "glew32.dll");
            string GLEWProjectDLLPath = CopyToProjectBinaries(GLEWDLLPath, Target);
            System.Console.WriteLine("Using GLEW DLL: " + GLEWProjectDLLPath);

            // Ensure that the DLL is staged along with the executable
            RuntimeDependencies.Add("$(TargetOutputDir)/MikanClientCore.dll", MikanCoreDLLPath);
			RuntimeDependencies.Add("$(TargetOutputDir)/MikanClientAPI.dll", MikanApiDLLPath);
			RuntimeDependencies.Add("$(TargetOutputDir)/MikanCoreApp.dll", MikanCoreAppDLLPath);
			RuntimeDependencies.Add("$(TargetOutputDir)/MikanSerialization.dll", MikanSerializationDLLPath);
			RuntimeDependencies.Add("$(TargetOutputDir)/MikanSharedTexture.dll", MikanSharedTextureDLLPath);
			RuntimeDependencies.Add("$(TargetOutputDir)/MikanUtility.dll", MikanUtilityDLLPath);
			RuntimeDependencies.Add("$(TargetOutputDir)/Refureku.dll", RefurekuDLLPath);
			RuntimeDependencies.Add("$(TargetOutputDir)/SpoutLibrary.dll", SpoutDLLPath);
            RuntimeDependencies.Add("$(TargetOutputDir)/glew32.dll", GLEWDLLPath);

            isLibrarySupported = true;
		}
		else if (Target.Platform == UnrealTargetPlatform.Linux)
		{
			// The client SDK's libc++ flavor, since the engine's own C++ runtime is libc++
			LoadSharedLibrarySdk(Path.Combine(BinariesPath, "linux64"), ".so");

			// The Vulkan client contract (MikanCoreVulkanTypes.h) and the RHI's native handles
			PrivateDependencyModuleNames.Add("VulkanRHI");
			AddEngineThirdPartyPrivateStaticDependencies(Target, "Vulkan");

			isLibrarySupported = true;
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			// A Metal client hands Mikan the RHI's device and textures as they are, so the
			// module needs nothing of the Metal RHI's own
			LoadSharedLibrarySdk(Path.Combine(BinariesPath, "macarm64"), ".dylib");

			isLibrarySupported = true;
		}

		return isLibrarySupported;
	}

	// On Linux and macOS a shared library is both what the module links and what it loads
	private void LoadSharedLibrarySdk(string SdkBinariesPath, string Extension)
	{
		// The libraries the SDK headers export from
		string[] LinkedLibraries = { "libMikanClientAPI", "libMikanClientCore", "libMikanSerialization" };
		// The rest of what those load, which this SDK ships
		string[] RuntimeLibraries = { "libMikanCoreApp", "libMikanSharedTexture", "libMikanUtility", "libRefureku", "libglad" };

		foreach (string Library in LinkedLibraries)
		{
			PublicAdditionalLibraries.Add(Path.Combine(SdkBinariesPath, Library + Extension));
		}

		// Staged beside the module's own library, which looks there first, and where each
		// Mikan library finds the others through its own run path
		foreach (string Library in LinkedLibraries.Concat(RuntimeLibraries))
		{
			RuntimeDependencies.Add("$(BinaryOutputDir)/" + Library + Extension, Path.Combine(SdkBinariesPath, Library + Extension));
		}
	}

	// Implemented this method for copying DLL to packaged project's Binaries folder
	// https://answers.unrealengine.com/questions/842286/specify-dll-location-using-plugin-in-cooked-projec.html
	private string CopyToProjectBinaries(string Filepath, ReadOnlyTargetRules Target)
	{
		string BinariesDir = Path.Combine(UProjectPath, "Binaries", Target.Platform.ToString());
		string Filename = Path.GetFileName(Filepath);

		//convert relative path 
		string FullBinariesDir = Path.GetFullPath(BinariesDir);

		if (!Directory.Exists(FullBinariesDir))
		{
			Directory.CreateDirectory(FullBinariesDir);
		}

		string FullExistingPath = Path.Combine(FullBinariesDir, Filename);
		bool ValidFile = false;

		//File exists, delete it in case it's outdated
		if (File.Exists(FullExistingPath))
		{
			File.Delete(FullExistingPath);
		}

		// Copy new dll
		if (!ValidFile)
		{
			File.Copy(Filepath, Path.Combine(FullBinariesDir, Filename), true);
		}
		return FullExistingPath;
	}
}
