# MikanXR_UE

The Unreal Engine plugin for [MikanXR](https://github.com/MikanXR/MikanXR), and a small test project that hosts it. The plugin connects Unreal to a running Mikan editor, mirrors the Mikan scene as actors, and publishes render targets back to Mikan's compositor. See [`Plugins/MikanXR_UE/README.md`](Plugins/MikanXR_UE/README.md) for what the plugin does and how to drive it.

## Using the plugin in your own project

1. Download `MikanXR_UE_<version>.zip` from the [releases page](https://github.com/MikanXR/MikanXR_UE/releases).
2. Extract it into your project's `Plugins` folder, so you get `Plugins/MikanXR_UE/MikanXR.uplugin`.
3. Open the project. The zip holds source, not prebuilt binaries, so the project must be a C++ project for Unreal to compile the plugin. A Blueprint-only project can be converted by adding any C++ class from the editor.
4. Place a `MikanClient` actor in your level, run Mikan, and connect from the actor's details panel.

The plugin builds against Unreal Engine 5.5 and 5.8 on Win64.

## Running the test project

You need Windows, Visual Studio 2022 with the Unreal C++ workload, and Unreal Engine 5.8 (an Epic launcher install or a source build).

1. Clone this repository.
2. Run `BindUnrealEngine.bat` and pick the engine's `Engine` folder, for example `C:\Program Files\Epic Games\UE_5.8\Engine`. You can also pass the folder as an argument. This writes `SetUnrealEngineVars_x64.bat`, which the other scripts read and git ignores.
3. Run `BuildEditor.bat`, then `LaunchEditor.bat`. `GenerateProjectFiles.bat` makes a Visual Studio solution if you want one.
4. Start Mikan. The `MikanTest` map opens with a `MikanClient` actor already placed. Connect from its details panel, or with `python Plugins/MikanXR_UE/Tools/ue_automate.py "mikan connect" "until:mikan status:connected true"`.

`BuildPlugin.bat` compiles the plugin on its own, outside the test project, the way a consumer's project builds it. Run it before a release.

### The demo character

The `MikanTest` map holds `Polybot`, a small robot that moves by itself, so the project can record an avatar into a Mikan take with nothing else set up. See the plugin README's Avatar recording section for what a take holds.

- The model is `Content/Characters/Polybot/Polybot.vrm`, a CC0 character from the 100Avatars collection. `LICENSE.md` beside it records where it came from.
- The assets beside it were imported with VRM4U and need the VRM4U plugin in `Plugins/VRM4U` to load.
- The actor is an `AMikanTestAvatarActor`, a class of the project's own module in `Source/MikanXRTestApp`. It carries the plugin's `MikanRecordableAvatarComponent` and a `MikanRenderableComponent`. While the level plays it sways the bones in its `BoneSways` list and runs the morph targets in its `MorphTargetNames` list.
- The avatar component's `ModelFilePath` is the model's path relative to the project folder, so a recording finds the file on any checkout.
- The robot stands at `(44.1, 2.7, 0)` at a scale of 0.06, about 6 cm tall, which suits a camera on a tabletop stage. A Mikan camera's actor appears while the level plays, placed by the Mikan scene. Move and scale the robot to where your camera looks.

To record it:

1. Start Mikan with a project that has a take recorder output, connect, and play the level in the editor.
2. Run `python Plugins/MikanXR_UE/Tools/ue_automate.py "avatar status"`. The robot is ready when `model_state` reads `ready`.
3. Record a take in Mikan through a camera this project renders. Once the recording stops, the shot folder holds the robot in `avatars.json` and the model under `shared/avatars`.

The VRM4U copy this was imported with is a 5.5 build of the plugin. On 5.8 it compiles and imports the skeleton and the mesh, but it imports no morph targets, so the robot's takes hold joint poses and no morph weights.

### On Linux

You need Unreal Engine 5.8 for Linux, which carries its own compiler, and a MikanXR checkout that has run its `InitialSetup.sh`.

1. Run `./BindUnrealEngine.sh <engine>/Engine`. This writes `SetUnrealEngineVars_Linux.sh`.
2. Build the client SDK against the engine's C++ runtime, from the MikanXR checkout: `tools/BuildClientSdk_LinuxLibcxx.sh <engine>/Engine/Extras/ThirdPartyNotUE/SDKs/HostLinux/Linux_x64/<version>/x86_64-unknown-linux-gnu`. The engine uses libc++, so MikanXR's default Linux SDK does not link.
3. Run `./BindMikan.sh <MikanXR>/dist/ClientSDK/Linux64_libcxx`, which copies that SDK into the plugin. Its libraries are not committed.
4. Run `./BuildEditor.sh`, then `./LaunchEditor.sh`. The first launch compiles the engine's shaders and can take tens of minutes with no window.
5. Start Mikan and connect as on Windows.

`./LaunchEditor.sh -game -windowed -RCWebControlEnable` runs the map without the editor. `-RCWebControlEnable` starts the Remote Control server that `ue_automate.py` connects through, which a game-mode launch otherwise leaves off.

The plugin publishes through Vulkan on Linux. Its `MikanXRVulkanExtensions` module loads before the renderer and asks for the device extensions that share each frame with Mikan as a DMA-BUF, with no copy. The module is built without RTTI there, since the engine's own classes carry no type information on Linux.

### On macOS

You need an Apple silicon Mac, Xcode with its Metal Toolchain component (`xcodebuild -downloadComponent MetalToolchain`), Unreal Engine for macOS, and a MikanXR checkout that has built its `INSTALL_CLIENT_SDK` target. The macOS path was proven on Unreal Engine 5.9. The test project's engine association stays 5.8, so do not commit the project file or any asset a newer editor resaves.

1. Run `./BindUnrealEngine.sh <engine>/Engine`, for example `"/Users/Shared/Epic Games/UE_5.9/Engine"`. This writes `SetUnrealEngineVars_Mac.sh`.
2. Run `./BindMikan.sh <MikanXR>/dist/ClientSDK/MacArm64`, which copies that SDK into the plugin. Its libraries are not committed.
3. Run `./BuildEditor.sh`, then `./LaunchEditor.sh`. The first launch compiles the engine's shaders and takes a few minutes.
4. Start Mikan and connect as on Windows.

The plugin publishes through Metal on macOS, and Mikan carries each frame to its editor as a Syphon server. Unreal's Metal RHI hands out no command queue, so Mikan copies each capture on a queue of its own after the capture's GPU fence has passed. Syphon carries 8-bit buffers, so color above 1 is clamped on the way.

## Refreshing the MikanXR client SDK

The plugin vendors the MikanXR client SDK under `Plugins/MikanXR_UE/ThirdParty/MikanXR`. To update it after a MikanXR client API change:

1. Build the client SDK in a MikanXR checkout (its `INSTALL_CLIENT_SDK` target writes `dist/ClientSDK/Win64`), or unpack a `ClientSDK` zip from a MikanXR release.
2. Run `BindMikan.bat` and pick that folder. It records the folder in `SetMikanVars_x64.bat` and runs `FetchMikan.bat`, which replaces the vendored headers, import libraries, and DLLs. Later refreshes only need `FetchMikan.bat`.

## Plugin assets and engine versions

The plugin's `Content` is saved from Unreal Engine 5.5, the oldest version the plugin supports, because an asset saved by a newer engine cannot be opened by an older one. The test project runs on 5.8, so do not save plugin assets from it. Edit them from a 5.5 editor, for example with this project bound to a 5.5 engine. Test project content under `Content/` is 5.8 only.

## Releases

Pushing a `v<major>.<minor>.<patch>` tag runs `.github/workflows/release.yml`. It stamps the version into `MikanXR.uplugin`, zips `Plugins/MikanXR_UE` without build outputs, and drafts a GitHub release with `MikanXR_UE_<version>.zip` attached. The draft is published by hand after a read. Running the workflow by hand builds the same zip as a workflow artifact without publishing anything.
