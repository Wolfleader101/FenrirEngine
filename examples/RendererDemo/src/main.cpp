#include <memory>
#include <utility>

#include "FenrirApp/App.hpp"
#include "FenrirDemoScaffold/DemoScaffold.hpp"
#include "FenrirLogger/ConsoleLogger.hpp"
#include "FenrirPainter/Painting.hpp"
#include "RendererScenes.hpp"

int main(int argc, char** argv)
{
    Fenrir::App app(std::make_unique<Fenrir::ConsoleLogger>());

    FenrirDemo::DemoConfig config;
    config.appName = "RendererDemo";
    config.scenes = {
        RendererDemo::MeshesAndMaterials(), RendererDemo::CamerasAndTargets(), RendererDemo::Sky(),
        RendererDemo::DebugDrawing(),       RendererDemo::OverlayScene(),      RendererDemo::PainterScene()};
#ifdef FENRIR_DEMO_SCRIPT_ASSEMBLY
    // The C# twins, run by the app's scripts.
    config.scriptAssembly = FENRIR_DEMO_SCRIPT_ASSEMBLY;
    config.scenes.push_back(RendererDemo::MeshesAndMaterialsCSharp());
    config.scenes.push_back(RendererDemo::DebugDrawingCSharp());
#endif
    // Every scene's edges are smoothed by 4x MSAA, resolved in each view's Output pass.
    config.msaa = 4;

    // `--project <path>` and `--set Type.field=value` over the FENRIR_DEMO_* switches (examples/DemoScaffold/README.md).
    config.run = FenrirDemo::DemoRunOptions::FromCommandLine(argc, argv, &config.runProblems);
    FenrirDemo::DemoScaffold demo = FenrirDemo::DemoScaffold::Install(app, std::move(config));
    // builtin:painter, which the Painter scene paints with and Overlay and Painter label with, registered once for the
    // app.
    const Fenrir::Painting painting = Fenrir::Painting::Install(app);
#ifdef FENRIR_DEMO_SCRIPT_ASSEMBLY
    RendererDemo::AddCSharpShaders(app);
#endif
    return demo.Run();
}
