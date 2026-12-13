#include <filesystem>
#include <fstream>
#include <vector>

#include "Helpers.hpp"
#include "knit/Image.hpp"

using namespace knit::retained;
using namespace knit::retained::test;
using knit::ImageData;
using knit::TextureId;

namespace {

const std::filesystem::path kData = KNIT_TEST_DATA_DIR;

/// Counts what the document asks the "renderer" to do.
struct FakeHost {
    std::vector<TextureId> created, destroyed;
    TextureId next = 100;
    TextureHost host() {
        return {[this](const ImageData& img) {
                    CHECK(!img.empty());
                    created.push_back(next);
                    return next++;
                },
                [this](TextureId id) { destroyed.push_back(id); }};
    }
};

/// The textures the painted draw data uses (other than the font atlas).
std::vector<TextureId> texturesDrawn(const knit::DrawData& data) {
    std::vector<TextureId> out;
    for (const knit::DrawList* l : data.lists)
        for (const knit::DrawCmd& c : l->commands())
            if (c.texture != knit::kAtlasTexture) out.push_back(c.texture);
    return out;
}

/// Children keep their own width (the root would stretch them, as CSS does).
struct ImageFixture : Fixture {
    ImageFixture() { root.style().alignItems = Align::FlexStart; }
};

} // namespace

TEST_CASE("ImageData decodes PNG and JPEG to RGBA8, and reports what went wrong") {
    std::string error;
    const ImageData png = ImageData::fromFile(kData / "four-by-two.png", &error);
    REQUIRE(!png.empty());
    CHECK(error.empty());
    CHECK(png.width == 4);
    CHECK(png.height == 2);
    REQUIRE(png.pixels.size() == 4 * 2 * 4);
    CHECK(png.pixels[0] == 255); // red
    CHECK(png.pixels[4 + 1] == 255); // green
    CHECK(png.pixels[3 * 4 + 3] == 0); // transparent, straight alpha

    const ImageData jpg = ImageData::fromFile(kData / "eight-by-four.jpg");
    CHECK(jpg.width == 8);
    CHECK(jpg.height == 4);
    CHECK(jpg.pixels.size() == 8 * 4 * 4);

    const ImageData missing = ImageData::fromFile(kData / "nope.png", &error);
    CHECK(missing.empty());
    CHECK(error.find("nope.png") != std::string::npos);

    const std::uint8_t junk[] = {1, 2, 3, 4, 5};
    const ImageData bad = ImageData::fromMemory(junk, &error);
    CHECK(bad.empty());
    CHECK(error.find("cannot decode") != std::string::npos);
}

TEST_CASE("an image measures to its natural size and keeps its aspect ratio") {
    ImageFixture f;
    auto& row = f.root.add<Widget>();
    row.style().flexDirection = FlexDirection::Row;
    row.style().alignItems = Align::FlexStart;
    ImageData pixels;
    pixels.width = 40;
    pixels.height = 20;
    pixels.pixels.assign(40 * 20 * 4, 255);
    auto& natural = row.add<Image>().setImage(pixels);
    auto& byWidth = row.add<Image>().setImage(pixels);
    byWidth.style().width = px(100);
    auto& byHeight = row.add<Image>().setImage(pixels);
    byHeight.style().height = px(10);
    auto& both = row.add<Image>().setImage(pixels);
    both.style().width = px(30);
    both.style().height = px(30);
    f.doc.update({400, 300});
    checkRect(natural.layout(), 0, 0, 40, 20);
    checkRect(byWidth.layout(), 40, 0, 100, 50);
    checkRect(byHeight.layout(), 140, 0, 20, 10);
    checkRect(both.layout(), 160, 0, 30, 30);

    // Too wide for its container: shrinks, still in proportion.
    auto& narrow = f.root.add<Widget>();
    narrow.style().width = px(20);
    narrow.style().alignItems = Align::FlexStart;
    auto& shrunk = narrow.add<Image>().setImage(pixels);
    f.doc.update({400, 300});
    checkRect(shrunk.layout(), 0, 0, 20, 10);
}

TEST_CASE("object-fit places the picture and picks the part that shows") {
    const knit::Rect box = Rect::xywh(0, 0, 100, 100);
    const Vec2 wide{200, 100};

    auto fill = Image::place(box, wide, ObjectFit::Fill);
    checkRect(fill.rect, 0, 0, 100, 100);

    auto contain = Image::place(box, wide, ObjectFit::Contain);
    checkRect(contain.rect, 0, 25, 100, 50);
    CHECK(contain.uv0 == Vec2{0, 0});
    CHECK(contain.uv1 == Vec2{1, 1});

    auto cover = Image::place(box, wide, ObjectFit::Cover); // 200 x 100 drawn, middle half shows
    checkRect(cover.rect, 0, 0, 100, 100);
    CHECK(cover.uv0.x == doctest::Approx(0.25f));
    CHECK(cover.uv1.x == doctest::Approx(0.75f));
    CHECK(cover.uv0.y == doctest::Approx(0.0f));

    auto none = Image::place(box, wide, ObjectFit::None); // natural 200 x 100, centred, cropped
    checkRect(none.rect, 0, 0, 100, 100);
    CHECK(none.uv0.x == doctest::Approx(0.25f));
    CHECK(none.uv1.x == doctest::Approx(0.75f));
    CHECK(none.uv1.y == doctest::Approx(1.0f));

    auto down = Image::place(box, Vec2{50, 20}, ObjectFit::ScaleDown); // smaller: natural size
    checkRect(down.rect, 25, 40, 50, 20);
    auto downBig = Image::place(box, wide, ObjectFit::ScaleDown); // larger: like contain
    checkRect(downBig.rect, 0, 25, 100, 50);
}

TEST_CASE("files load through the document's cache and upload once, through the texture host") {
    FakeHost host, second; // outlive the document, which destroys its textures through them
    ImageFixture f;
    auto& a = f.root.add<Image>(kData / "four-by-two.png");
    auto& b = f.root.add<Image>(kData / "./four-by-two.png"); // same file, another spelling
    f.doc.update({400, 300});
    REQUIRE(a.source());
    CHECK(a.source() == b.source());
    checkRect(a.layout(), 0, 0, 4, 2);

    // No host yet: the space is kept but nothing is drawn.
    CHECK(texturesDrawn(f.doc.paint()).empty());

    f.doc.setTextureHost(host.host());
    const auto drawn = texturesDrawn(f.doc.paint());
    CHECK(host.created.size() == 1);
    CHECK(drawn == std::vector<TextureId>{100}); // both widgets, batched into one draw

    // An idle paint uploads nothing.
    f.doc.paint();
    CHECK(host.created.size() == 1);

    // A new host: the old texture goes with the old host, the image uploads again.
    f.doc.setTextureHost(second.host());
    CHECK(host.destroyed == std::vector<TextureId>{100});
    f.doc.paint();
    CHECK(second.created.size() == 1);
}

TEST_CASE("a texture is destroyed once no widget or cache entry holds its image") {
    FakeHost host; // outlives the document, which destroys its textures through it
    ImageFixture f;
    f.doc.setTextureHost(host.host());
    auto& img = f.root.add<Image>(kData / "four-by-two.png");
    f.doc.update({400, 300});
    f.doc.paint();
    REQUIRE(host.created.size() == 1);

    img.removeFromParent();
    f.doc.update({400, 300});
    f.doc.paint();
    CHECK(host.destroyed.empty()); // the document's cache still holds it
    CHECK(f.doc.releaseUnusedImages() == 1);
    f.doc.update({400, 300});
    f.doc.paint();
    CHECK(host.destroyed == std::vector<TextureId>{100});
}

TEST_CASE("application textures are drawn as given and never uploaded or destroyed") {
    FakeHost host;
    {
        ImageFixture f;
        f.doc.setTextureHost(host.host());
        auto& view = f.root.add<Image>().setTexture(42, {64, 32});
        f.doc.update({400, 300});
        checkRect(view.layout(), 0, 0, 64, 32);
        CHECK(texturesDrawn(f.doc.paint()) == std::vector<TextureId>{42});
    }
    CHECK(host.created.empty());
    CHECK(host.destroyed.empty());
}

TEST_CASE("a missing file gives an empty image with the reason") {
    ImageFixture f;
    auto& img = f.root.add<Image>(kData / "missing.png");
    f.doc.update({400, 300});
    checkRect(img.layout(), 0, 0, 0, 0);
    CHECK(img.error().find("missing.png") != std::string::npos);
}

TEST_CASE("in markup, an image's src is relative to the .kui file") {
    const auto dir = std::filesystem::temp_directory_path() / "knit-image-test";
    std::filesystem::create_directories(dir / "pics");
    std::filesystem::copy_file(kData / "eight-by-four.jpg", dir / "pics" / "photo.jpg",
                               std::filesystem::copy_options::overwrite_existing);
    {
        std::ofstream out(dir / "page.kui");
        out << R"(<ui><Image name="photo" src="pics/photo.jpg" style="object-fit: cover; border-radius: 4px"/></ui>)";
    }
    ImageFixture f;
    auto tpl = Template::fromFile(dir / "page.kui");
    REQUIRE(tpl);
    CHECK(tpl->diagnostics().empty());
    CHECK(tpl->instantiate(f.root).empty());
    f.doc.update({400, 300});
    auto* photo = f.root.find<Image>("photo");
    REQUIRE(photo);
    CHECK(photo->error().empty());
    checkRect(photo->layout(), 0, 0, 8, 4);
    CHECK(photo->computedStyle().objectFit == ObjectFit::Cover);
    std::filesystem::remove_all(dir);
}

TEST_CASE("rounded images become one shape quad on the image's texture") {
    FakeHost host; // outlives the document, which destroys its textures through it
    ImageFixture f;
    f.doc.setTextureHost(host.host());
    auto& img = f.root.add<Image>(kData / "eight-by-four.jpg");
    img.style().borderTopLeftRadius = 2.0f;
    f.doc.update({400, 300});
    const knit::DrawData& data = f.doc.paint();
    bool found = false;
    for (const knit::DrawList* l : data.lists)
        for (const knit::DrawCmd& c : l->commands())
            if (c.texture == 100) {
                CHECK(c.indexCount == 6);
                const knit::Vertex& v = l->vertices()[l->indices()[c.indexOffset]];
                CHECK(v.shapeHalfSize == Vec2{4, 2});
                found = true;
            }
    CHECK(found);
}
