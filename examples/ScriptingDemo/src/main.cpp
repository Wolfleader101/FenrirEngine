#include <memory>
#include <utility>

#include "FenrirApp/App.hpp"
#include "FenrirDemoScaffold/DemoScaffold.hpp"
#include "FenrirLogger/ConsoleLogger.hpp"
#include "Showcase.hpp"

int main(int argc, char** argv)
{
    Fenrir::App app(std::make_unique<Fenrir::ConsoleLogger>());

    FenrirDemo::DemoConfig config;
    config.appName = "ScriptingDemo";
    config.scenes = {ScriptingDemo::Showcase()};
    config.scriptAssembly = FENRIR_DEMO_SCRIPT_ASSEMBLY;
    // Bob and Burst, which C++ and C# share.
    config.scriptingExtensions = {ScriptingDemo::Extension()};

    // `--project <path>` and `--set Type.field=value` over the FENRIR_DEMO_* switches (examples/DemoScaffold/README.md).
    config.run = FenrirDemo::DemoRunOptions::FromCommandLine(argc, argv, &config.runProblems);
    FenrirDemo::DemoScaffold demo = FenrirDemo::DemoScaffold::Install(app, std::move(config));
    // After Install, which installs Scripting: these C++ systems run after the C# ones and see what they wrote.
    ScriptingDemo::AddSystems(app);
    return demo.Run();
}
