#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "FenrirAssets/AssetHandle.hpp"
#include "FenrirPainter/Painting.hpp"
#include "FenrirText/TextStyle.hpp"
#include "FenrirUI/Element.hpp"
#include "FenrirUI/UIRoot.hpp"

namespace Fenrir
{
    class App;
    class FontLibrary;
    // Only named here: FenrirUIScripting defines UI::ScriptingExtension().
    struct ScriptingExtension;

    /**
     * @brief The UI's switches for every root (ADR-0063: each technique is a switch), which UIConfig carries to
     * UI::Install and a project file can set (ADR-0084).
     * @version 1
     */
    struct UISettings
    {
        /**
         * @brief Draw an element with an opacity under one and children through an offscreen group (ADR-0060), so
         * they fade as one, an element with a `filter` through a group per function, and a text shadow with a blur
         * through a blur group. Off, each of its boxes is drawn at its own opacity instead, overlaps showing through,
         * filters are ignored and text shadows draw sharp.
         */
        bool offscreenGroups = true;
        /**
         * @brief Anti-alias every root's edges (FenrirPainter's PainterConfig::antiAliasing): shapes, borders,
         * shadows' boxes, paths and clips fade over one pixel. Off, for a pixel-art UI, they cover a pixel or do not.
         */
        bool antiAliasing = true;
    };

    /**
     * @brief FenrirUI's default stylesheet, as CSS: embedded in the package from `Resources/default.css` and given to
     * every root made with UIRootConfig::defaultStylesheet, under the root's own sheets. A game that wants a look of
     * its own from the same start can copy it.
     */
    [[nodiscard]] std::string_view DefaultStylesheet() noexcept;

    /**
     * @brief A face of a font family as the UI registered it with the font family registry: from a stylesheet's
     * `@font-face` or from code (UIRoots::AddFontFace).
     */
    struct UIFontFace
    {
        std::string family;
        AssetHandle<Font> font;
        std::uint16_t weight = FontWeightNormal;
        FontStyle style = FontStyle::Normal;
        /**
         * @brief How the face's glyphs are rasterised (FenrirText's FontRendering): `font-rendering: sdf` in
         * `@font-face` opts it into the SDF mode.
         */
        FontRendering rendering = FontRendering::Bitmap;
    };

    /** @brief What UI::Install is given. */
    struct UIConfig
    {
        UISettings settings;
    };

    /** @brief Names work in the build stage (UIRoots::AddBuildStage), for RemoveBuildStage. Zero names none. */
    struct BuildStageHandle
    {
        std::uint64_t id = 0;

        friend constexpr bool operator==(BuildStageHandle, BuildStageHandle) noexcept = default;
    };

    /** @brief Names work in the paint stage (UIRoots::AddPaintStage), for RemovePaintStage. Zero names none. */
    struct PaintStageHandle
    {
        std::uint64_t id = 0;

        friend constexpr bool operator==(PaintStageHandle, PaintStageHandle) noexcept = default;
    };

    /**
     * @brief The UI's app resource, which UI::Install adds: it makes and destroys the UI roots, which several may share
     * the app, ordered by layer; holds the registry of element tags, which starts with `panel` (a plain Element),
     * `label` and the controls' (Controls.hpp: `button`, `checkbox`, `slider`, `progress`, `image`, `scroll` and
     * `textentry`), and which a markup document's tags are looked up in; and holds the switches. Its frame system runs
     * every root's frame in PostUpdate, lowest layer first, roots of one layer in the order they were made.
     */
    class UIRoots
    {
      public:
        /** @brief The resource UI::Install adds, painting with `painterShader` (`builtin:painter`). */
        UIRoots(App& app, AssetHandle<Shader> painterShader, const UIConfig& config);
        UIRoots(const UIRoots&) = delete;
        UIRoots& operator=(const UIRoots&) = delete;
        UIRoots(UIRoots&&) = delete;
        UIRoots& operator=(UIRoots&&) = delete;
        ~UIRoots();

        /** @brief Makes a root. It lives until DestroyRoot or the resource ends. */
        UIRoot& CreateRoot(UIRootConfig config = {});
        /**
         * @brief Destroys `root` and its elements: at once it draws no more, is not among GetRoots and leaves
         * FenrirInput; it is freed on the next frame, so a UI listener may destroy the root that is calling it. False
         * when it is not one of these roots.
         */
        bool DestroyRoot(const UIRoot& root);
        /** @brief Every root, in the order they draw. */
        [[nodiscard]] std::vector<UIRoot*> GetRoots() const;

        /**
         * @brief Registers `factory` to make the elements of `tag` in every root, replacing any registered for it. A
         * custom element registers its subclass here; elements already made keep the class they were made with.
         */
        void RegisterElement(std::string_view tag, ElementFactory factory);
        /** @brief An element of `tag` from its registered factory, or a plain Element for an unregistered tag. */
        [[nodiscard]] std::unique_ptr<Element> MakeElement(std::string_view tag) const;
        /** @brief Whether a factory is registered for `tag`: a markup document may name only those. */
        [[nodiscard]] bool IsRegistered(std::string_view tag) const;

        /** @brief `builtin:painter`, which every root paints with. */
        [[nodiscard]] AssetHandle<Shader> GetPainterShader() const noexcept
        {
            return m_painterShader;
        }

        /**
         * @brief The fonts every root lays its text out with: the app's FontLibrary resource, which UI::Install adds
         * when the app has none. Register a family on it (FontLibrary::AddFace) for `font-family` to name. Null when
         * the app has none.
         */
        [[nodiscard]] FontLibrary* GetFonts() const noexcept;

        /**
         * @brief Registers `face` with the font family registry (FontLibrary::AddFace) and records it, replacing the
         * face of its family, weight and style registered before. A stylesheet's `@font-face` comes here when its sheet
         * is added. False, registering nothing, without a font library or with an empty font.
         */
        bool AddFontFace(const UIFontFace& face);
        /** @brief The faces registered through AddFontFace, in the order first registered. */
        [[nodiscard]] std::span<const UIFontFace> GetFontFaces() const noexcept;

        /**
         * @brief Adds `work` to the build stage (ADR-0039, ADR-0068): each frame, as the first work of the UI's frame,
         * before any root advances its transitions or resolves its styles, the stage runs its work, lowest order first
         * and equal orders in the order added. Work makes, changes and removes elements, and what it does is styled,
         * laid out and painted the same frame. C# systems join it as the extension stage `Fenrir.UI.Build`; the Razor
         * dispatcher builds its components there. It runs whether or not any root exists.
         * @return The handle RemoveBuildStage takes.
         */
        BuildStageHandle AddBuildStage(std::int32_t order, std::function<void()> work);
        /** @brief Takes work out of the build stage. False when it names none. */
        bool RemoveBuildStage(BuildStageHandle handle);

        /**
         * @brief Adds `work` to the paint stage (ADR-0039, ADR-0061): each frame, once every root has laid out and
         * before any paints, the stage runs its work, lowest order first and equal orders in the order added. Work
         * paints into elements through UIRoot::PaintInto. C# systems join it as the extension stage `Fenrir.UI.Paint`.
         * Work may read the roots and change their elements' style, but what it changes is laid out next frame.
         */
        PaintStageHandle AddPaintStage(std::int32_t order, std::function<void()> work);
        /** @brief Takes work out of the paint stage. False when it names none. */
        bool RemovePaintStage(PaintStageHandle handle);

        /**
         * @brief Runs every root's frame, in drawing order; the PostUpdate system calls it. First, input having been
         * routed, the roots on each window set its cursor (UIRootConfig::applyCursor). Then the build stage runs, then
         * each root lays out, then the paint stage runs, then each root paints and submits (UIRoot::Frame's two
         * halves).
         */
        void Frame();

        /** @brief The switches; a change takes effect on the next frame. */
        UISettings settings;

      private:
        /** @brief Sets each window's cursor from its roots, as UIRootConfig::applyCursor says. */
        void ApplyCursors();

        struct RootEntry
        {
            std::unique_ptr<UIRoot> root;
            std::uint64_t order = 0;
        };

        /** @brief Work in the build or the paint stage, named by its handle's id. */
        struct StageWork
        {
            std::uint64_t id = 0;
            std::int32_t order = 0;
            std::function<void()> work;
        };

        App& m_app;
        AssetHandle<Shader> m_painterShader;
        std::vector<RootEntry> m_roots;
        /** @brief Roots destroyed since the last frame, freed at the start of the next. */
        std::vector<std::unique_ptr<UIRoot>> m_retired;
        std::uint64_t m_nextOrder = 0;
        std::uint32_t m_nextId = 1;
        std::unordered_map<std::string, ElementFactory> m_factories;
        std::vector<UIFontFace> m_fontFaces;
        /** @brief The build stage's work, by order, equal orders in the order added. */
        std::vector<StageWork> m_buildStage;
        std::uint64_t m_nextBuildStage = 1;
        /** @brief The paint stage's work, by order, equal orders in the order added. */
        std::vector<StageWork> m_paintStage;
        std::uint64_t m_nextPaintStage = 1;
        /** @brief The cursor FenrirUI last set on each window it set one on; a window not listed has the arrow. */
        std::vector<std::pair<WindowId, Cursor>> m_windowCursors;
    };

    /**
     * @brief The owner of FenrirUI in an app: the UIRoots resource and the PostUpdate system that runs every root's
     * frame. Move-only; destroying it removes the resource, and with it every root.
     */
    class UI
    {
      public:
        /**
         * @brief Installs the painter (Painting::Install, so FenrirAssets' `Assets::Install` first), adds the UIRoots
         * resource and the sequential PostUpdate system that runs the roots' frames, and adds a FontLibrary resource
         * over the asset store when the app has none (the owner removes the one it added). A root on a window overlay
         * draws once the renderer is installed (it adds the overlay) and the window exists. Without an asset store, or
         * with a UI already installed, it logs why and returns an owner whose IsValid is false.
         */
        [[nodiscard]] static UI Install(App& app, UIConfig config = {});

        /**
         * @brief The UI's scripting extension, defined by FenrirUIScripting (`FenrirUIScripting/UIScripting.hpp`): UI
         * roots, elements and UIEvent for C#, and the extension stage `Fenrir.UI.Paint`, whose systems paint into
         * elements through `painter`, the painter extension (Painting::ScriptingExtension), whose state it shares.
         */
        [[nodiscard]] static Fenrir::ScriptingExtension ScriptingExtension(const Fenrir::ScriptingExtension& painter);

        UI(UI&& other) noexcept;
        UI& operator=(UI&& other) noexcept;
        UI(const UI&) = delete;
        UI& operator=(const UI&) = delete;
        ~UI();

        /** @brief Whether Install added the resource: false if it failed, or once moved from. */
        [[nodiscard]] bool IsValid() const noexcept
        {
            return m_app != nullptr;
        }

      private:
        UI(App* app, std::optional<Painting> painting, bool ownsFonts) noexcept;

        /** @brief Removes the resources Install added. */
        void Uninstall() noexcept;

        App* m_app = nullptr;
        std::optional<Painting> m_painting;
        /** @brief Whether Install added the FontLibrary resource. */
        bool m_ownsFonts = false;
    };
} // namespace Fenrir
