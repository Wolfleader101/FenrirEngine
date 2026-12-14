# 13: The `Scenes` facade: C# creates scenes at once, and activates and destroys them by request

**What to build:** A C# script creates, activates and destroys scenes by name through a `Scenes` facade in FenrirScripting's own bindings, over the App's calls and ticket 12's scene requests, so a game keeps its title screen and level apart and restarts a level by making a fresh scene. See the spec's "Scenes from C#".

- **The doors** (`@facade Scenes`, natives reaching the App through the native guard's context):
  - `Create(name) -> bool` makes an inactive scene at once, through `App::CreateScene`. A name that exists is a logged error and gives `false`. `Assets.LoadScene` and `Assets.CopyScene` (ticket 09) create the same way, so a scene made by any of them can be activated in the same frame.
  - `SetActive(name)` and `Destroy(name)` make scene requests (ticket 12), applied at the end of the frame in the order made.
  - `Active` gives the active scene's name.
- **Per-scene state.** Every installed package sets up its per-scene state for a scene made this way exactly as for one made from C++ at start. Check each package that keeps per-scene state (FenrirPhysics, the renderer facade, FenrirUI, FenrirSkeleton, FenrirDebugDraw, and FenrirAssets' scripting extension) and fix any that only set up the scenes that existed at install.
- **Script systems** keep running against the active scene.

**Blocked by:** 12.

**Touches:** `packages/FenrirScripting/` (`src/`, `api/`, `Managed/Fenrir.Scripting/`, `Tests/`), and, where they set up per-scene state only at install, `packages/FenrirPhysics/src/`, `packages/FenrirRenderer/src/Facade/`, `packages/FenrirUI/src/`, `packages/FenrirSkeleton/src/`, `packages/FenrirDebugDraw/src/`

**Status:** ready-for-agent

- [ ] Tests through the script fixture: `Create` gives an inactive scene at once; `SetActive` and `Destroy` land at the end of the frame in order; a restart in one frame works; destroying the active scene is refused; bad names are errors.
- [ ] A test checks that a scene created from C# after install has physics's per-scene state when physics is built, and the same for each other package that keeps per-scene state.
- [ ] `Scenes.Active` names the active scene.
- [ ] The API description and generated bindings are current.
