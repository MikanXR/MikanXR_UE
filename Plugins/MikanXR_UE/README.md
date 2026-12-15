# MikanXR_UE

Unreal Engine plugin for MikanXR. It connects the engine to a running Mikan editor over the MikanXR client API, mirrors the Mikan scene (anchors, stencils, shapes, cameras, lights, stages, scenes) as actors under an `AMikanClient`, publishes render targets back to the compositor, and relays DMX light data.

Model stencil and model shape geometry is fetched as a GLB from the Mikan editor's HTTP server at each component's `geometry_url`, with the stencil's texture embedded, and decoded with the vendored [cgltf](https://github.com/jkuhlmann/cgltf) (`ThirdParty/cgltf`, MIT).

## Scenes

A Mikan project can hold several scenes, including more than one on the same stage, and only one of them is current at a time. The plugin spawns actors for all of them and follows the editor's choice: the scene system's `current_scene_id` sets `AMikanClient`'s active scene, and every other scene's actor subtree is hidden. A hidden actor casts no shadow, which is the point, since an inactive scene's depth proxy mesh would otherwise shadow the live shot.

A scene with the editor's Force Render flag set stays visible while another scene is active. That is how two stages get aligned against each other with both scenes on screen.

A scene names the camera it is shot through in `camera_id` and its lighting probe in `light_environment_id`, both mirrored on `UMikanSceneData`. The probe is parented to its scene, one per scene, so its `AMikanLightEnvironmentActor` is part of the scene's subtree: an inactive scene's sky light is hidden with the scene and lights nothing, and the current scene's probe is the one that lights the level. Two visible scenes, one of them through Force Render, each contribute their own sky light.

`AMikanClient::SetActiveMikanScene` is still Blueprint callable and still fires the `OnSceneActivated` / `OnSceneDeactivated` events, so a Blueprint can override the choice. The next `current_scene_id` change from the editor takes it back.

## Avatar recording

A character can be written into the takes the Mikan editor records, so a take carries the performance as well as the plate. An offline renderer, such as the MikanXR_Blender add-on, rebuilds the character from its model file and the recorded poses.

Add a `MikanRecordableAvatarComponent` to the actor that owns the character's skeletal mesh. Nothing else is needed for a character VRM4U imported. While a take records through a camera this client renders, the plugin writes every enabled avatar's pose beside each capture it publishes for that camera, and once the recording stops it uploads the poses and each avatar's model file to the editor.

The component's properties:

- `SkeletalMeshComponent`: the mesh to record. Unset takes the owner's first skeletal mesh component that has a mesh.
- `ModelFilePath`: the absolute path of the model file the mesh was imported from. Empty takes the path VRM4U kept in the mesh asset.
- `AvatarName`: the avatar's name in the take. Empty takes the owner's name.
- `bRecordingEnabled`: off keeps the avatar out of recordings without removing the component.

What is recorded:

- **The joints are the model file's nodes, under the file's names.** VRM4U renames bones on import, for example `Upper leg.L` becomes `Upper-leg_L`, so the plugin reads the file's glTF JSON and finds each node's bone by the same rule. A node the mesh has no bone for stays at its rest pose, and the log names how many there are.

- **Poses are in the file's own space**, in meters with +Y up, not in Unreal's. The plugin takes each bone's component space pose back through VRM4U's import map, and measures the import scale from the mesh, so no import option has to be repeated.

- **The morph targets are the mesh's**, under the file's names for them, with weights from 0 to 1.

- **The model file travels with the take**, named by its SHA-256. The file is read and hashed once per path on a worker thread when play begins, and the avatar joins a recording once the hash is known.

- **Each pose is the pose in the picture.** The capture actor ticks after animation, samples the avatars as it queues a capture, and writes them when that capture publishes, under the same client frame index.

`python Plugins/MikanXR_UE/Tools/ue_automate.py "avatar status"` reports each avatar's model, joint and morph counts, and the recorder's state. `rest_error_mm` and `rest_error_degrees` say how far the mesh's reference pose, read back through the import map, sits from the file's rest pose. Both stay near zero for a VRM4U import.

Limits:

- A mesh with no model file still records, as its own bones under Unreal's names, but a renderer has no model to put the poses on. This is what a character not imported by VRM4U gets unless `ModelFilePath` names a glTF file whose node names match the bones.
- The path VRM4U keeps is the absolute path of the file at import. If the file has moved, set `ModelFilePath`. A packaged build may not carry the asset data at all.
- VRM4U replaces a bone name that holds a character outside ASCII with a generated name, which the plugin cannot match. Those joints stay at rest.
- A VRM 1.0 character follows the same path with the file's rest pose turned to face the way a VRM 0.x file does. It has not been run.
- Recording runs in a playing world only: play in editor, a `-game` launch, or a packaged build. Ending play during a recording closes the shot's poses and uploads nothing.

## Automation

The plugin can be driven and inspected from outside the process through Unreal's Remote Control HTTP API, which the editor starts on `http://127.0.0.1:30010` when the Remote Control plugin is enabled. `Tools/ue_automate.py` is the checked-in client. It mirrors the shape of the MikanXR editor's `tools/automate.py`: each argument is one command, each reply is echoed after a `> command` line, and a failure exits nonzero.

```
python Plugins/MikanXR_UE/Tools/ue_automate.py ready info "mikan status"
python Plugins/MikanXR_UE/Tools/ue_automate.py "mikan connect" "until:mikan status:connected true" "mikan systems" "mikan actors"
python Plugins/MikanXR_UE/Tools/ue_automate.py "pie start" "until:pie status:true" actors screenshot "pie stop"
```

### Setup

- Enable the Remote Control and Python Editor Script plugins in the project.
- Add `Config/DefaultRemoteControl.ini` with `bEnableRemotePythonExecution=True` under `[/Script/RemoteControlCommon.RemoteControlSettings]`. Without it the property, call, and `mikan` commands still work but the Python commands are refused. The settings panel greys this flag out behind Restrict Server Access, but the ini value is what the runtime check reads.
- The HTTP listener binds loopback only. Nothing here is reachable from another machine.

### Commands

The `mikan` and `avatar` commands call `UMikanDebugLibrary`, a static function library in the plugin at the fixed object path `/Script/MikanXR.Default__MikanDebugLibrary`, so a drive needs no discovery step to start. Replies are one record or one `<field> <value>` per line. A failure is a single line beginning `error:`.

- `mikan status` replies the connection state, the pending async request count, and the client info the plugin registered with Mikan
- `mikan connect` / `mikan disconnect` set the subsystem's wants-to-be-connected flag, the same switch as the details panel buttons
- `mikan stage`, `mikan push <stage>`, `mikan pop` read or change the Mikan editor's app stage
- `mikan rc <commandType> [args...]` sends a Mikan remote control command and replies its result lines
- `mikan systems` lists the cached component systems as `<system> <componentClass> <count>`
- `mikan components <system>` lists `<id> <name>` per cached component
- `mikan component <system> <id>` dumps every cached field of one component, keyed by the Mikan property name. An id of `-1` names the system itself and dumps its system-level values, the same convention the Mikan editor's automation channel uses
- `mikan dmx [universe]` lists the cached DMX universes with their non-zero channel counts, or one universe's non-zero channels as `<channel> <value>`
- `mikan client` replies the object path of the `AMikanClient` actor
- `mikan actors` lists spawned actors as `<system> <transformId> <parentTransformId> <actorPath>`
- `mikan actor <transformId>` dumps one spawned actor's class, path, attachment, and relative and world transforms
- `mikan refetch` / `mikan clear` are the details panel's Fetch From Mikan and Clear Editor Actors buttons (editor only)
- `avatar status` replies the avatar recorder's state as `recorder_<field> <value>` lines, then `avatar <index> <field> <value>` lines for every recordable avatar in the level
- `avatar joints <index>` lists one avatar's joints: the joint index, the bone index in the mesh (`-1` for a joint with no bone), the bone's reference pose in component space, and the joint's name

Actor queries run against the PIE world while a session is running, otherwise the editor world, so the object paths they reply are the ones the raw Remote Control commands need at that moment.

The raw Remote Control routes, printed as JSON:

- `property get <objectPath> <name>` / `property set <objectPath> <name> <json>`
- `call <objectPath> <function> [json]`
- `describe <objectPath>`

Editor Python, run in the shared console scope so globals persist between commands:

- `py <expression>` evaluates and replies the result
- `pyexec <code>` runs statements and replies what they printed
- `pyfile <path> [args]` runs a script file
- `console <command>` runs an editor console command
- `actors [classFilter]` lists `<path> <class> <label>` for the PIE world if running, else the editor world
- `pie start|stop|status` requests play in editor and waits for the state to flip
- `screenshot [path] [WxH]` captures the level viewport through the editor's own `HighResShot` and replies the path (1920x1080 by default). The editor always writes into its platform's folder under `Saved/Screenshots` (`WindowsEditor`, `LinuxEditor`, `MacEditor`), so the client moves the new file when a path is given and otherwise replies where the editor put it.

Client side:

- `log tail <n> [filter]` reads the last n lines of `Saved/Logs/<Project>.log`, optionally containing the filter text (`MikanXRLog` is the plugin's log category). The project directory is derived from the script's location and overridden with `--project`.
- `ready`, `sleep:<seconds>`, and `until:<command>:<expected>` behave as in the MikanXR client: `until` polls a command until a reply line starts with the expected text.

`--port`, `--wait` (connect retry, default 20 s), `--timeout` (per reply and per poll, default 60 s), and `--delay` (between commands, default 0.1 s) match the MikanXR client.

### Limits

- The Python commands need the editor. The Python plugin is not part of packaged builds, so in a `-game` or packaged process only `info`, `property`, `call`, `describe`, and the `mikan` and `avatar` commands answer, and only when the process is launched with `-RCWebControlEnable`.
- Remote Control resolves object paths verbatim. A PIE actor lives under a `UEDPIE_0_` package, which is why `mikan actors` and `actors` reply full paths rather than names.
- `mikan stage`, `push`, `pop`, and `rc` block on the Mikan editor's reply and answer an error when not connected.
- Requests carry a fifteen second deadline. If one goes unanswered the fetch fails instead of hanging, the log names the likely cause, and the details panel shows `Fetch failed`. `mikan fetchstatus` reports the same state the panel shows. Reconnecting with `mikan disconnect` then `mikan connect` rebuilds the store. This is a safety net: the stall it was written for came from the Mikan editor's websocket server and is fixed, so a timeout now means something genuinely went wrong.

## Default assets

`AMikanClient`, `AMikanLightEnvironmentActor`, and `AMikanRGBSpotLightActor` default to materials and a mesh in the plugin's own `Content`, so the C++ classes render without a Blueprint subclass. A Blueprint subclass can still override any of them. The plugin's assets are saved from the oldest engine version the plugin supports (5.5), since an asset saved by a newer engine cannot be opened by an older one.

## Source and the client SDK

The plugin is developed in [MikanXR_UE](https://github.com/MikanXR/MikanXR_UE), whose test project hosts it at `Plugins/MikanXR_UE`. Release zips of this folder are published there. The MikanXR client headers, import libraries, and DLLs under `ThirdParty/MikanXR` are refreshed with that repository's `BindMikan.bat` and `FetchMikan.bat`.
