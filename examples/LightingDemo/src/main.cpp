#include <memory>
#include <utility>

#include "FenrirApp/App.hpp"
#include "FenrirDemoScaffold/DemoScaffold.hpp"
#include "FenrirLogger/ConsoleLogger.hpp"
#include "LightingPanel.hpp"
#include "LightingScenes.hpp"

int main(int argc, char** argv)
{
    Fenrir::App app(std::make_unique<Fenrir::ConsoleLogger>());

    FenrirDemo::DemoConfig config;
    config.appName = "LightingDemo";
    config.scenes = {LightingDemo::MaterialGrid(), LightingDemo::ShowcaseModels(), LightingDemo::ManyLights(),
                     LightingDemo::Showroom(),     LightingDemo::AsteroidRing(),   LightingDemo::ForestClearing(),
                     LightingDemo::NeonCity(),     LightingDemo::Sponza()};
#ifdef FENRIR_DEMO_SCRIPT_ASSEMBLY
    // The lighting spec from C#: Many lights' twin, made and run by scripts/ManyLights.cs.
    config.scenes.push_back(LightingDemo::ManyLightsCSharp());
    config.scriptAssembly = FENRIR_DEMO_SCRIPT_ASSEMBLY;
#endif
    config.msaa = 4;

    // `--project <path>` and `--set Type.field=value` over the FENRIR_DEMO_* switches (examples/DemoScaffold/README.md).
    config.run = FenrirDemo::DemoRunOptions::FromCommandLine(argc, argv, &config.runProblems);
    FenrirDemo::DemoScaffold demo = FenrirDemo::DemoScaffold::Install(app, std::move(config));
    LightingDemo::AddLensDirt(app);
    return demo.Run();
}
