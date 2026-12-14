# 12: Scene requests in the app: activate and destroy applied at the end of the frame

**What to build:** FenrirApp gains **scene requests**: a request to make a scene active, and a request to destroy one, each by name. They are queued and applied at the end of the frame, after every phase, in the order made, so no system sees the active scene change or a scene vanish mid-frame. C++ and C# both use them; C++'s immediate calls stay as they are. See the spec's "Scenes from C#".

- **Creating stays immediate** (the user, 2026-12-14). `App::CreateScene` makes an inactive scene at once, and may be called from inside a system: no system runs on an inactive scene. Check that a scene made mid-frame is safe, including each package's per-scene setup that runs for it and any loop over the app's scenes that a phase is in.
- **Requests.** Name them in the App's existing words, e.g. `RequestActiveScene(name)` and `RequestDestroyScene(name)`.
  - Each is checked at its turn, not when made. Activating or destroying a name that does not exist then is a logged error, and the queue goes on.
  - Destroying the active scene at its turn is refused with a logged error, as `DestroyScene` refuses it now. So a restart made as create, activate, destroy-the-old succeeds in one frame, because the activate lands first.
  - Requests made while the queue is being applied wait for the next frame.
- **Prior work.** The closed PR #443 (branch `claude/reach-04-scene-requests`) built a queue that also deferred creation. Read it for the frame-end hook and tests; drop its deferred create.

**Blocked by:** none.

**Touches:** `GLOSSARY.md`, `packages/FenrirApp/` (`include/FenrirApp/App.hpp`, `src/App.cpp`, `Tests/`)

**Status:** ready-for-agent

- [ ] FenrirApp tests: requests made during a frame take effect after its last phase, in the order made.
- [ ] A restart (create, request activate, request destroy of the old scene) in one frame leaves only the new scene, active.
- [ ] Requesting to destroy the active scene is refused with an error at its turn; unknown names are errors at their turn; later requests still apply.
- [ ] A scene created from inside a system exists at once, is not active, and has each package's per-scene setup.
- [ ] The immediate C++ calls behave as before.
- [ ] GLOSSARY.md gains *Scene request*: a request to make a scene active or destroy it, applied at the end of the frame.
