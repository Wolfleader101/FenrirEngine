#include <memory>
#include <optional>
#include <utility>

#include "FenrirApp/App.hpp"
#include "FenrirAssets/Project.hpp"
#include "FenrirDemoScaffold/DemoScaffold.hpp"
#include "FenrirLogger/ConsoleLogger.hpp"
#include "FenrirPhysics/Generated/FenrirPhysicsTypes.hpp"
#include "FenrirPhysics/Physics.hpp"
#include "PhysicsScenes.hpp"
#include "SceneLooks.hpp"

#ifdef FENRIR_DEMO_SCRIPT_ASSEMBLY
#include "FenrirPhysicsScripting/PhysicsScripting.hpp"
#endif

int main(int argc, char** argv)
{
    Fenrir::App app(std::make_unique<Fenrir::ConsoleLogger>());

    // Filled by installPackages, from the project's Fenrir::PhysicsConfig. Declared before the scaffold, so it ends
    // after it: the scaffold destroys the active scene, its physics world with it, and ends scripting, which is given
    // physics's extension, while physics is still there. The scenes reach it once they spawn, after Install.
    std::optional<Fenrir::Physics> physics;

    FenrirDemo::DemoConfig config;
    config.appName = "PhysicsDemo";
    config.appKeyRows = {{"F2", "step the physics debug lines: off, colliders, contacts, velocities, bounds, joints, "
                                "characters, vehicles, all"}};
    config.scenes.push_back(PhysicsDemo::Playground(app, physics));
#ifdef FENRIR_DEMO_SCRIPT_ASSEMBLY
    config.scenes.push_back(PhysicsDemo::PlaygroundCSharp());
#endif
    config.scenes.push_back(PhysicsDemo::Joints(app));
#ifdef FENRIR_DEMO_SCRIPT_ASSEMBLY
    config.scenes.push_back(PhysicsDemo::JointsCSharp());
#endif
    config.scenes.push_back(PhysicsDemo::Character(app, physics));
#ifdef FENRIR_DEMO_SCRIPT_ASSEMBLY
    config.scenes.push_back(PhysicsDemo::CharacterCSharp());
#endif
    config.scenes.push_back(PhysicsDemo::Vehicles(app));
    config.scenes.push_back(PhysicsDemo::Motorcycle(app));
    config.scenes.push_back(PhysicsDemo::Tank(app));
#ifdef FENRIR_DEMO_SCRIPT_ASSEMBLY
    config.scenes.push_back(PhysicsDemo::VehiclesCSharp());
    config.scriptAssembly = FENRIR_DEMO_SCRIPT_ASSEMBLY;
    // Physics from C#: the physics components, PhysicsWorld's functions and the Fenrir.Physics contract.
    config.scriptingExtensions = {Fenrir::Physics::ScriptingExtension()};
#endif
    config.installPackages = [&physics](Fenrir::App& installing, Fenrir::Project& project) -> std::shared_ptr<void> {
        physics.emplace(Fenrir::Physics::Install(installing, project.Get<Fenrir::PhysicsConfig>()));
        return nullptr;
    };
    // `--project <path>` and `--set Type.field=value` over the FENRIR_DEMO_* switches (examples/DemoScaffold/README.md).
    config.run = FenrirDemo::DemoRunOptions::FromCommandLine(argc, argv, &config.runProblems);
    FenrirDemo::DemoScaffold demo = FenrirDemo::DemoScaffold::Install(app, std::move(config));
    // After the scaffold, which adds the demo UI kit that holds F2's Debug lines choice.
    PhysicsDemo::AddDebugCategoryCycling(app);
    return demo.Run();
}
