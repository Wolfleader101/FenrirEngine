#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "AssetsTest.hpp"
#include "DataAssetsTest.hpp"

using AssetsTest::AssetsApp;

namespace
{
    // The bytes of pixel (x, y), counted from the top left.
    std::span<const std::byte> PixelBytes(const Fenrir::ImageData& image, std::size_t x, std::size_t y)
    {
        const std::size_t size = Fenrir::BytesPerPixel(image.format);
        return std::span<const std::byte>(image.pixels).subspan((y * image.width + x) * size, size);
    }

    std::array<float, 4> FloatPixel(const Fenrir::ImageData& image, std::size_t x, std::size_t y)
    {
        std::array<float, 4> pixel{};
        const std::span<const std::byte> bytes = PixelBytes(image, x, y);
        std::memcpy(pixel.data(), bytes.data(), sizeof pixel);
        return pixel;
    }

    std::array<unsigned, 4> BytePixel(const Fenrir::ImageData& image, std::size_t x, std::size_t y)
    {
        std::array<unsigned, 4> pixel{};
        std::ranges::transform(PixelBytes(image, x, y), pixel.begin(),
                               [](std::byte channel) { return std::to_integer<unsigned>(channel); });
        return pixel;
    }

    Fenrir::ImageData Blank(std::uint32_t width, std::uint32_t height, Fenrir::ImageShape shape)
    {
        Fenrir::ImageData image;
        image.width = width;
        image.height = height;
        image.shape = shape;
        const std::size_t faces = shape == Fenrir::ImageShape::Cubemap ? 6 : 1;
        image.pixels.resize(std::size_t{width} * height * 4 * faces);
        return image;
    }
} // namespace

TEST_CASE("A PNG loads as RGBA8 sRGB at its size, rows top to bottom", "[assets][images]")
{
    AssetsApp test;
    const Fenrir::LoadResult<Fenrir::Image> loaded =
        test.store.Load<Fenrir::Image>("fourbytwo.png", Fenrir::AssetOwner::App());
    REQUIRE(loaded.Ok());
    const Fenrir::ImageData& image = *test.store.TryGet(loaded.handle);

    INFO("the fixture is 4 by 2 pixels");
    REQUIRE(image.width == 4);
    REQUIRE(image.height == 2);
    INFO("a PNG is RGBA8 in sRGB, flat");
    REQUIRE(image.format == Fenrir::ImageFormat::RGBA8);
    REQUIRE(image.colourSpace == Fenrir::ColourSpace::Srgb);
    REQUIRE(image.shape == Fenrir::ImageShape::Flat);
    REQUIRE(image.pixels.size() == 4 * 2 * 4);
    INFO("the top-left pixel is opaque red, the top-right white, the bottom-left black");
    REQUIRE(BytePixel(image, 0, 0) == std::array<unsigned, 4>{255, 0, 0, 255});
    REQUIRE(BytePixel(image, 3, 0) == std::array<unsigned, 4>{255, 255, 255, 255});
    REQUIRE(BytePixel(image, 0, 1) == std::array<unsigned, 4>{0, 0, 0, 255});
    INFO("alpha is kept: the second bottom pixel is half-transparent grey");
    REQUIRE(BytePixel(image, 1, 1) == std::array<unsigned, 4>{128, 128, 128, 128});
}

TEST_CASE("A JPEG loads as RGBA8 sRGB at its size", "[assets][images]")
{
    AssetsApp test;
    const Fenrir::LoadResult<Fenrir::Image> loaded =
        test.store.Load<Fenrir::Image>("threebyfive.jpg", Fenrir::AssetOwner::App());
    REQUIRE(loaded.Ok());
    const Fenrir::ImageData& image = *test.store.TryGet(loaded.handle);

    INFO("the fixture is 3 by 5 pixels");
    REQUIRE(image.width == 3);
    REQUIRE(image.height == 5);
    INFO("a JPEG, which has no alpha, is RGBA8 in sRGB and opaque");
    REQUIRE(image.format == Fenrir::ImageFormat::RGBA8);
    REQUIRE(image.colourSpace == Fenrir::ColourSpace::Srgb);
    REQUIRE(image.pixels.size() == 3 * 5 * 4);
    REQUIRE(BytePixel(image, 2, 4)[3] == 255);
}

TEST_CASE("An HDR image loads as RGBA32F linear at its size", "[assets][images]")
{
    AssetsApp test;
    const Fenrir::LoadResult<Fenrir::Image> loaded =
        test.store.Load<Fenrir::Image>("twobytwo.hdr", Fenrir::AssetOwner::App());
    REQUIRE(loaded.Ok());
    const Fenrir::ImageData& image = *test.store.TryGet(loaded.handle);

    INFO("the fixture is 2 by 2 pixels");
    REQUIRE(image.width == 2);
    REQUIRE(image.height == 2);
    INFO("an HDR image is RGBA32F and linear");
    REQUIRE(image.format == Fenrir::ImageFormat::RGBA32F);
    REQUIRE(image.colourSpace == Fenrir::ColourSpace::Linear);
    REQUIRE(image.pixels.size() == 2 * 2 * 16);
    INFO("values above one survive, and alpha is one: the top-left pixel is (2, 1, 0.5)");
    REQUIRE(FloatPixel(image, 0, 0) == std::array<float, 4>{2.0f, 1.0f, 0.5f, 1.0f});
    REQUIRE(FloatPixel(image, 1, 0) == std::array<float, 4>{4.0f, 4.0f, 4.0f, 1.0f});
}

TEST_CASE("An image with no pixels is accepted as a render target", "[assets][images]")
{
    AssetsApp test;
    Fenrir::ImageData target;
    target.width = 64;
    target.height = 32;

    const Fenrir::AssetHandle<Fenrir::Image> handle = test.store.Add<Fenrir::Image>(target, Fenrir::AssetOwner::App());

    INFO("a size with no pixels is a usable image");
    REQUIRE(test.store.IsValid(handle));
    const Fenrir::ImageData& stored = *test.store.TryGet(handle);
    INFO("it keeps its size and RGBA8 sRGB, and has no pixels");
    REQUIRE(stored.width == 64);
    REQUIRE(stored.height == 32);
    REQUIRE(stored.format == Fenrir::ImageFormat::RGBA8);
    REQUIRE(stored.colourSpace == Fenrir::ColourSpace::Srgb);
    REQUIRE(stored.pixels.empty());

    target.width = 128;
    INFO("resizing a render target is a Replace");
    REQUIRE(test.store.Replace(handle, target));
    REQUIRE(test.store.TryGet(handle)->width == 128);
}

TEST_CASE("A cubemap of six faces of one size is accepted", "[assets][images]")
{
    AssetsApp test;
    const Fenrir::AssetHandle<Fenrir::Image> handle =
        test.store.Add<Fenrir::Image>(Blank(2, 2, Fenrir::ImageShape::Cubemap), Fenrir::AssetOwner::App());

    INFO("six 2 by 2 faces make a cubemap");
    REQUIRE(test.store.IsValid(handle));
    REQUIRE(test.store.TryGet(handle)->shape == Fenrir::ImageShape::Cubemap);
}

TEST_CASE("An image whose pixels do not match its size is refused", "[assets][images]")
{
    AssetsApp test;

    Fenrir::ImageData shortPixels = Blank(4, 4, Fenrir::ImageShape::Flat);
    shortPixels.pixels.pop_back();
    INFO("pixels short of width times height are refused");
    REQUIRE(test.store.Add<Fenrir::Image>(shortPixels, Fenrir::AssetOwner::App()).IsEmpty());

    Fenrir::ImageData oneFace = Blank(2, 2, Fenrir::ImageShape::Flat);
    oneFace.shape = Fenrir::ImageShape::Cubemap;
    INFO("a cubemap with one face's pixels is refused");
    REQUIRE(test.store.Add<Fenrir::Image>(oneFace, Fenrir::AssetOwner::App()).IsEmpty());

    INFO("a cubemap whose faces are not square is refused");
    REQUIRE(
        test.store.Add<Fenrir::Image>(Blank(2, 4, Fenrir::ImageShape::Cubemap), Fenrir::AssetOwner::App()).IsEmpty());

    INFO("an image with no size is refused");
    REQUIRE(test.store.Add<Fenrir::Image>(Fenrir::ImageData{}, Fenrir::AssetOwner::App()).IsEmpty());

    INFO("each refusal is logged");
    REQUIRE(test.errors->size() == 4);
}

namespace
{
    using AssetsTest::TempRoot;

    // An image sidecar's envelope (ADR-0084) holding `data`, the fields of ImageImportOptions.
    std::string ImageSidecar(std::string_view data)
    {
        return std::format(
            "{{\n  format: 1,\n  type: \"Fenrir::ImageImportOptions\",\n  version: 1,\n  data: {},\n}}\n", data);
    }

    // An asset root of the test's own holding copies of image fixtures, beside which a test writes sidecars.
    struct ImageSidecarApp
    {
        TempRoot root;
        AssetsApp test{Fenrir::AssetsConfig{root.Path()}};

        // Copies the fixture `file` of `fixtures/` to the root, by the same name.
        void Copy(std::string_view file) const
        {
            root.Copy(AssetsTest::Fixtures() / file, file);
        }

        Fenrir::LoadResult<Fenrir::Image> Load(const std::string& file)
        {
            Fenrir::LoadResult<Fenrir::Image> loaded = test.store.Load<Fenrir::Image>(file, Fenrir::AssetOwner::App());
            INFO("the image loads: " << (loaded.diagnostic ? loaded.diagnostic->importerMessage : std::string()));
            REQUIRE(loaded.Ok());
            return loaded;
        }

        const Fenrir::ImageData& Image(const Fenrir::LoadResult<Fenrir::Image>& loaded) const
        {
            const Fenrir::ImageData* image = test.store.TryGet(loaded.handle);
            REQUIRE(image != nullptr);
            return *image;
        }
    };
} // namespace

TEST_CASE("An image with no sidecar imports with today's colour spaces and mipmaps", "[assets][images][import-options]")
{
    ImageSidecarApp app;
    app.Copy("fourbytwo.png");
    app.Copy("twobytwo.hdr");
    const Fenrir::LoadResult<Fenrir::Image> png = app.Load("fourbytwo.png");
    const Fenrir::LoadResult<Fenrir::Image> hdr = app.Load("twobytwo.hdr");

    INFO("both loads succeed whole, with no diagnostic");
    REQUIRE(png.Status() == Fenrir::LoadStatus::Succeeded);
    REQUIRE(hdr.Status() == Fenrir::LoadStatus::Succeeded);
    INFO("the PNG is sRGB and the HDR linear, both with mipmaps");
    REQUIRE(app.Image(png).colourSpace == Fenrir::ColourSpace::Srgb);
    REQUIRE(app.Image(hdr).colourSpace == Fenrir::ColourSpace::Linear);
    REQUIRE(app.Image(png).mipmaps);
    REQUIRE(app.Image(hdr).mipmaps);
}

TEST_CASE("A sidecar forces a PNG linear and an HDR sRGB", "[assets][images][import-options]")
{
    ImageSidecarApp app;
    app.Copy("fourbytwo.png");
    app.Copy("twobytwo.hdr");
    app.root.Write("fourbytwo.png.import.json5", ImageSidecar("{ colourSpace: \"Linear\" }"));
    app.root.Write("twobytwo.hdr.import.json5", ImageSidecar("{ colourSpace: \"Srgb\" }"));
    const Fenrir::LoadResult<Fenrir::Image> png = app.Load("fourbytwo.png");
    const Fenrir::LoadResult<Fenrir::Image> hdr = app.Load("twobytwo.hdr");

    REQUIRE(png.Status() == Fenrir::LoadStatus::Succeeded);
    REQUIRE(hdr.Status() == Fenrir::LoadStatus::Succeeded);
    INFO("the colour space is the sidecar's; the format and pixels are the file's");
    const Fenrir::ImageData& pngImage = app.Image(png);
    REQUIRE(pngImage.colourSpace == Fenrir::ColourSpace::Linear);
    REQUIRE(pngImage.format == Fenrir::ImageFormat::RGBA8);
    REQUIRE(BytePixel(pngImage, 0, 0) == std::array<unsigned, 4>{255, 0, 0, 255});
    const Fenrir::ImageData& hdrImage = app.Image(hdr);
    REQUIRE(hdrImage.colourSpace == Fenrir::ColourSpace::Srgb);
    REQUIRE(hdrImage.format == Fenrir::ImageFormat::RGBA32F);
    INFO("mipmaps keep their default");
    REQUIRE(pngImage.mipmaps);
    REQUIRE(hdrImage.mipmaps);
}

TEST_CASE("A sidecar's mipmaps false reaches the image", "[assets][images][import-options]")
{
    ImageSidecarApp app;
    app.Copy("fourbytwo.png");
    app.root.Write("fourbytwo.png.import.json5", ImageSidecar("{ mipmaps: false }"));
    const Fenrir::LoadResult<Fenrir::Image> loaded = app.Load("fourbytwo.png");

    REQUIRE(loaded.Status() == Fenrir::LoadStatus::Succeeded);
    const Fenrir::ImageData& image = app.Image(loaded);
    REQUIRE_FALSE(image.mipmaps);
    INFO("the colour space keeps today's rule");
    REQUIRE(image.colourSpace == Fenrir::ColourSpace::Srgb);
}

TEST_CASE("A cubemap file's sidecar applies to every face", "[assets][images][import-options]")
{
    ImageSidecarApp app;
    for (const std::string_view file : {"sky.cubemap", "px.png", "nx.png", "py.png", "ny.png", "pz.png", "nz.png"})
    {
        app.root.Copy(AssetsTest::Fixtures() / "cubemap" / file, file);
    }
    app.root.Write("sky.cubemap.import.json5", ImageSidecar("{ colourSpace: \"Linear\", mipmaps: false }"));
    const Fenrir::LoadResult<Fenrir::Image> loaded = app.Load("sky.cubemap");

    REQUIRE(loaded.Status() == Fenrir::LoadStatus::Succeeded);
    const Fenrir::ImageData& image = app.Image(loaded);
    REQUIRE(image.shape == Fenrir::ImageShape::Cubemap);
    REQUIRE(image.colourSpace == Fenrir::ColourSpace::Linear);
    REQUIRE_FALSE(image.mipmaps);
}

TEST_CASE("A broken image sidecar applies what read, and makes the load Partial with located diagnostics",
          "[assets][images][import-options]")
{
    ImageSidecarApp app;
    app.Copy("fourbytwo.png");

    SECTION("a value of the wrong kind keeps its default; the fields that read apply")
    {
        app.root.Write("fourbytwo.png.import.json5",
                       ImageSidecar("{\n    colourSpace: \"Greyscale\",\n    mipmaps: false,\n  }"));
        const Fenrir::LoadResult<Fenrir::Image> loaded = app.Load("fourbytwo.png");
        REQUIRE(loaded.Status() == Fenrir::LoadStatus::Partial);
        const Fenrir::Serialisation::Diagnostic* colour = AssetsTest::FindDiagnostic(loaded.diagnostics, "colourSpace");
        REQUIRE(colour != nullptr);
        INFO("the diagnostic names the sidecar, at the value's line");
        REQUIRE(colour->path == "fourbytwo.png.import.json5");
        REQUIRE(colour->line == 6);
        const Fenrir::ImageData& image = app.Image(loaded);
        REQUIRE(image.colourSpace == Fenrir::ColourSpace::Srgb);
        REQUIRE_FALSE(image.mipmaps);
        INFO("a later load of the image reports the same");
        REQUIRE(app.test.store.Load<Fenrir::Image>("fourbytwo.png", Fenrir::AssetOwner::App()).diagnostics ==
                loaded.diagnostics);
    }
    SECTION("text that does not parse leaves every default")
    {
        app.root.Write("fourbytwo.png.import.json5",
                       "{\n  format: 1,\n  type: \"Fenrir::ImageImportOptions\",\n  data: {");
        const Fenrir::LoadResult<Fenrir::Image> loaded = app.Load("fourbytwo.png");
        REQUIRE(loaded.Status() == Fenrir::LoadStatus::Partial);
        REQUIRE_FALSE(loaded.diagnostics.empty());
        REQUIRE(loaded.diagnostics[0].path == "fourbytwo.png.import.json5");
        REQUIRE(app.Image(loaded).colourSpace == Fenrir::ColourSpace::Srgb);
        REQUIRE(app.Image(loaded).mipmaps);
    }
    SECTION("a model's options leave every default")
    {
        app.root.Write("fourbytwo.png.import.json5",
                       "{ format: 1, type: \"Fenrir::ModelImportOptions\", version: 1, data: { mipmaps: false } }");
        const Fenrir::LoadResult<Fenrir::Image> loaded = app.Load("fourbytwo.png");
        REQUIRE(loaded.Status() == Fenrir::LoadStatus::Partial);
        REQUIRE(AssetsTest::FindDiagnostic(loaded.diagnostics, "Fenrir::ImageImportOptions") != nullptr);
        REQUIRE(app.Image(loaded).mipmaps);
    }
}
