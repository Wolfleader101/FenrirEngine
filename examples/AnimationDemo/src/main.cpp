#include <memory>
#include <optional>
#include <utility>

#include "AnimationScenes.hpp"
#include "FenrirAnimation/Animation.hpp"
#include "FenrirAnimation/Generated/FenrirAnimationTypes.hpp"
#include "FenrirApp/App.hpp"
#include "FenrirAssets/Project.hpp"
#include "FenrirDemoScaffold/DemoScaffold.hpp"
#include "FenrirLogger/ConsoleLogger.hpp"
#include "FenrirSkeleton/Skeletons.hpp"

#ifdef ANIMATION_DEMO_PHYSICS
#include "FenrirPhysics/Generated/FenrirPhysicsTypes.hpp"
#include "FenrirPhysics/Physics.hpp"
#endif

#ifdef FENRIR_DEMO_SCRIPT_ASSEMBLY
#include "FenrirAnimationScripting/AnimationScripting.hpp"
#include "FenrirSkeletonScripting/SkeletonScripting.hpp"
#endif

namespace
{
    // FenrirSkeleton and FenrirAnimation, which need the scaffold's FenrirAssets and come before Scripting, so a
    // script's pose stage systems find the pose pipeline when it loads. They end in reverse: Animation before the
    // Skeletons owner it was installed with. The renderer finds the skinning source Skeletons registers.
    struct AnimationPackages
    {
        AnimationPackages(Fenrir::App& app, Fenrir::Project& project)
            : skeletons(Fenrir::Skeletons::Install(app)),
              animation(Fenrir::Animation::Install(app, skeletons, project.Get<Fenrir::AnimationConfig>()))
        {
        }

        Fenrir::Skeletons skeletons;
        Fenrir::Animation animation;
    };
} // namespace

int main(int argc, char** argv)
{
    Fenrir::App app(std::make_unique<Fenrir::ConsoleLogger>());

#ifdef ANIMATION_DEMO_PHYSICS
    // For scene 5's shield and boxes, filled by installPackages from the project's Fenrir::PhysicsConfig. Declared
    // before the scaffold, so it ends after it: the scaffold destroys the active scene, its physics world with it,
    // while physics is still there.
    std::optional<Fenrir::Physics> physics;
#endif

    FenrirDemo::DemoConfig config;
    config.appName = "AnimationDemo";
    config.scenes = {AnimationDemo::Playback(), AnimationDemo::SkeletonScene(),      AnimationDemo::SkinDiagnostics(),
                     AnimationDemo::Blending(), AnimationDemo::BoneAttachments(app), AnimationDemo::GoingLimp(),
                     AnimationDemo::Crowd()};
    config.msaa = 4;
    // The demo panel's Frame section: the frame time, fps, draws and instances, which Crowd's readouts sit beside.
    config.frameStats = true;
    // The scaffold keeps them, after its own packages and before Scripting.
    config.installPackages = [&](Fenrir::App& installing, Fenrir::Project& project) -> std::shared_ptr<void> {
#ifdef ANIMATION_DEMO_PHYSICS
        physics.emplace(Fenrir::Physics::Install(installing, project.Get<Fenrir::PhysicsConfig>()));
#endif
        return std::make_shared<AnimationPackages>(installing, project);
    };
#ifdef FENRIR_DEMO_SCRIPT_ASSEMBLY
    // Scenes 8 and 9, the C# twins of Playback and Bone attachments, through the skeleton and animation extensions.
    config.scenes.push_back(AnimationDemo::PlaybackCSharp());
    config.scenes.push_back(AnimationDemo::BoneAttachmentsCSharp());
    config.scriptAssembly = FENRIR_DEMO_SCRIPT_ASSEMBLY;
    config.scriptingExtensions = {Fenrir::Skeletons::ScriptingExtension(), Fenrir::Animation::ScriptingExtension()};
#endif

    // `--project <path>` and `--set Type.field=value` over the FENRIR_DEMO_* switches (examples/DemoScaffold/README.md).
    config.run = FenrirDemo::DemoRunOptions::FromCommandLine(argc, argv, &config.runProblems);
    FenrirDemo::DemoScaffold demo = FenrirDemo::DemoScaffold::Install(app, std::move(config));
    return demo.Run();
}
