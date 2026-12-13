# Knit

A retained-mode C++20 UI library: UI is a tree of widgets, laid out with flexbox, styled with a subset
of CSS, and built in any of three ways that share one API:

| Way | Status |
|---|---|
| C++ code (`add<T>()` builder) | works |
| CSS style sheets (selectors, cascade, `var()`, hot reload) | works |
| `.kui` markup (imports, `<use>`/`<set>`, custom types via a registry) | works |
| Python (`import knit`, nanobind) | planned for 2027 (M7) |

## Platforms
| Platform | Compiler | Status |
|---|---|---|
| Linux | GCC, Clang | developed and tested here; CI builds and tests, including ASan + UBSan |
| Windows | MSVC | CI builds the library and OpenGL backend and passes the tests |
| macOS | Apple Clang | CI job set up, not verified yet |

Renderers: OpenGL 3.3 (or OpenGL ES 3.0) and Vulkan. The library itself makes no graphics or
windowing calls, so other renderers can be added. The examples use SDL3 for windows and input.

![Knit gallery](docs/images/gallery.png)

<sub>`knit_gallery`: one page per widget and feature (text, buttons, toggles and sliders, text input,
scrolling, layout playground, styling, data binding, markup, events), each with the code that makes
it. Built from `.kui` files and one CSS sheet (`examples/gallery`), with light and dark themes and
accent colours done with CSS variables, and live frame costs on the overview.</sub>

| Inspector demo (`knit_demo`) |
|---|
| ![Knit demo](docs/images/retained.png) |

Building UI in code:
```cpp
#include <knit/retained/Retained.hpp>
using namespace knit::retained;

Document doc;
doc.setFont(font);                                 // a knit::Font from Knit::core
auto& panel = doc.root().add<Widget>().addClass("panel");
panel.style().setPadding(px(8));
panel.style().rowGap = 4;
auto& row = panel.add<Widget>().withStyle([](Style& s) {
    s.flexDirection = FlexDirection::Row;
    s.justifyContent = Justify::SpaceBetween;
});
row.add<Label>("Position").setName("title");
row.add<Label>("1.0, 2.0, 3.0");

doc.update({width, height});                       // restyles and relayouts only what changed
renderer.render(doc.paint());                      // any Knit backend; geometry reused when idle
const knit::Rect& r = doc.root().find<Label>("title")->globalRect();
```

Style with CSS, from a file or text (or build sheets in code with `sheet->rule(".primary")`):
```css
:root { --accent: #3d6ee8; color: #e6e6e6; }
.row { flex-direction: row; align-items: center; gap: 8px; }
.button { padding: 6px 14px; border-radius: 6px; text-align: center; vertical-align: middle; }
.button.primary { background-color: var(--accent); }
.button:disabled { opacity: 0.4; }
.panel > Label#title { font-weight: bold; }
.overlay { pointer-events: none; }
```
```cpp
auto sheet = StyleSheet::fromFile("ui/inspector.css");  // problems: sheet->diagnostics()
doc.root().addStyleSheet(sheet);
doc.reloadChangedStyleSheets();                         // hot reload, e.g. twice a second
button.setStyleProperty("margin", "4px 8px");           // inline style by name (markup, Python)
```
Property names and values are standard CSS, but only a subset is supported. A few defaults
differ from browsers: `flex-direction` defaults to `column` and minimum sizes to 0. Every
property is listed once in `KNIT_STYLE_PROPERTIES` (`include/knit/retained/Style.hpp`).

Or describe the tree in markup and wire behaviour in code by name or selector:
```xml
<ui>
    <style src="inspector.css" />
    <import name="VectorRow" src="vector-row.kui" />
    <Widget class="card">
        <TextField name="name" placeholder="Name" />
        <Slider name="scale" min="0.1" max="5" value="1" />
        <use template="VectorRow"><set target="label" text="Position" /></use>
        <Button name="save" text="Save" class="primary" />
    </Widget>
</ui>
```
```cpp
auto ui = Template::fromFile("inspector.kui");    // problems: ui->diagnostics()
ui->instantiate(doc.root());                      // as often as you like
doc.root().queryFirst<Button>("#save")->onClick([&] { save(); });
for (Widget* item : doc.root().query("#sidebar .item")) { /* ... */ }
WidgetRegistry::global().add<Swatch>("Swatch").attribute<Swatch>("color", ...); // usable in markup
```
Lowercase tags are directives (`ui style import use set`). Capitalised tags are element types
from the registry.

Bind controls to data instead of wiring callbacks: a `Property<T>` notifies on change, and
controls bound to it stay in sync both ways (without echo). Bind in code, or by path from markup:
```cpp
Model model;                                        // named properties, nested by "."
auto& scale = model.child("object").add<float>("scale", 1.0f);
// <Slider bind="object.scale" min="0" max="5" />  <Label bind="object.scale" />
doc.root().bindTree(model);                         // returns problems (missing paths, ...)
slider.bind(scale);                                 // or directly in code
auto sub = scale.subscribe([&] { applyScale(scale.get()); });  // react in C++
scale = 2.0f;                                       // moves the slider, updates the label
```
Types convert through text when they differ: a Label shows any property, a Slider drives an
int, a TextField edits a number.

`ScrollView` scrolls taller content (wheel, draggable bar, nested views pass the wheel on at
their ends). Children go into `contentContainer()`, which markup does by itself.

`Image` shows a PNG, JPEG, BMP, TGA or GIF file, pixels made in code, or a texture the
application owns (a 3D viewport render target). With only a width or height set it keeps its
aspect ratio; `object-fit` (`fill contain cover none scale-down`) places it, and `border-radius`
rounds the picture. Knit decodes; the host uploads, because the library makes no graphics calls:
```cpp
doc.setTextureHost({[&](const knit::ImageData& i) { return renderer.createTexture(i.pixels.data(), i.width, i.height); },
                    [&](knit::TextureId id) { renderer.destroyTexture(id); }});
panel.add<Image>("icons/logo.png").addClass("logo");      // <Image src="icons/logo.png"/> in markup
viewport.add<Image>().setTexture(sceneTarget, {1280, 720}); // drawn as is, never uploaded
```
Files are decoded once per document and shared; a texture is uploaded the first time its image is
painted (images scrolled out of view wait) and destroyed once nothing shows it.

`SplitView` puts children side by side (or stacked) with relative sizes; dragging the gap between
two of them resizes them, and nested split views make editor-style layouts. `TreeView` shows a
hierarchy of `TreeItem`s with single or multiple selection, keyboard navigation, rename in place
and drag-and-drop. Code that owns the data can veto a drop or a rename, apply it itself and
rebuild the items:
```cpp
auto& split = root.add<SplitView>(SplitView::Axis::Row).setWeights({1, 3});
auto& tree = split.add<TreeView>().setSelectionMode(TreeView::SelectionMode::Multiple).setDragEnabled(true);
tree.addItem("Scene").addItem("Cube").setData(cubeId);
tree.onDrop([&](const TreeDrop& d) { return scene.move(d); });  // true: the tree moves the items too
```

`VirtualList` scrolls through any number of items while only the ones in view exist as widgets;
the rest are data. Give it a fixed item size and two callbacks, one that makes an item widget
and one that fills it for an index; widgets leaving the view are reused for the ones coming in.
With an item width it is a grid. `knit_files` uses it: 50,000 files scroll at under 1 ms a frame.
```cpp
auto& list = root.add<VirtualList>().setItemHeight(24);
list.setItems([] { return std::make_unique<Label>(); },
              [&](Widget& w, std::size_t i) { static_cast<Label&>(w).setText(names[i]); });
list.setItemCount(names.size());
```

Events go through a capture phase (root → target) and then a bubble phase (target → root), as in
the DOM. Controls' behaviour runs as default actions, which a callback can `preventDefault()`.
```cpp
row.add<Button>("Save", [&] { save(); });
panel.add<Toggle>("Visible", true).onChange([&](bool on) { setVisible(on); });
panel.add<Slider>(0.0f, 10.0f, 1.0f).onChange([&](float v) { setScale(v); });
name.on<ValueChangeEvent<std::string>>([](auto& e) { rename(e.oldValue, e.value); });
item.on<ClickEvent>([](ClickEvent& e) { e.stopPropagation(); }, Phase::Capture);
slider.setValue(0.5f, false);       // sync from data without sending a change event

doc.processInput(input);            // each frame, before update(): hover, clicks, keys, text
platform.applyOutput(doc.output()); // cursor, IME
```
- **State in CSS:** hover, active, focus and checked states drive `:hover :active :focus :checked`.
- **Interaction:** Tab moves focus, and drags keep the pointer.
- **Safe removal:** callbacks can remove elements, including their own.
- **Theme:** the controls' look comes from a built-in theme sheet. Any app sheet overrides it (`Document::setTheme`).

`Widget` is the base class of everything and is also the plain container, as in Qt. Controls
derive from it: `Widget → TextWidget → Label, Button` and `Widget → Toggle, Slider, TextField`.
Behaviour lives in the subclass. The look of a control's parts comes from child widgets styled
by CSS (`.knit-slider__track`, `.knit-slider__dragger`, …), so a theme can restyle them without
C++. Custom controls subclass `WidgetT<MyControl, Widget>` (or `WidgetT<MyControl, TextWidget>`), which
makes chained setters return `MyControl&`, and override `typeName()`, `paintContent()`,
`measureContent()` and `defaultAction()` as needed.

Painting is cached per widget. Each widget's own geometry is recorded once. A change re-records
only that widget, and widgets that just moved (scrolling, a sibling growing) are copied with an
offset instead of being redrawn. `doc.stats()` reports `widgetsRepainted` and `widgetsReused`.

### Layout engines
Layout is pluggable, and the engine is chosen in code. Two ship with Knit:

| Engine | Target | |
|---|---|---|
| Built-in flexbox (default) | `Knit::retained` | no dependencies |
| [Yoga](https://github.com/facebook/yoga), React Native's engine | `Knit::yoga` | Yoga is found or fetched (`KNIT_BUILD_YOGA`) |

```cpp
#include <knit/retained/YogaLayout.hpp>                  // link Knit::yoga

doc.setLayoutEngine(makeYogaLayoutEngine());               // this document
doc.setLayoutEngine(makeFlexLayoutEngine());               // back to the built-in one, any time
Document::setDefaultLayoutEngine([] { return makeYogaLayoutEngine(); }); // every new document
```
Styles, markup and widgets don't change with the engine, and every test suite runs once per
engine (`knit_tests` and `knit_tests_yoga`, and so on). `knit_gallery --layout yoga` shows the
gallery laid out by Yoga. The two agree on everything the tests compare, with a few known
differences (pinned in `tests/YogaLayoutTests.cpp`):
- `margin: auto` works with Yoga (pushes an item to the far end, or centres it); the built-in
  engine treats it as 0.
- Text too wide for its box overflows with Yoga, as in CSS; the built-in engine cuts the box.
- Items growing from a basis below their `min-width`: Yoga starts from the min size, CSS from
  the basis, so the shares differ a little.
- A row sized by its content and too wide for its space: CSS shrinks the items, Yoga doesn't.

On the gallery (1,709 widgets), Yoga's first layout takes 7 ms against 6 ms, and a text change
0.06 ms against 0.03 ms (Release build). Any other engine plugs in the same way: implement
`LayoutEngine` (see `LayoutEngine.hpp`).

## Build
```bash
cmake --preset release          # or debug, relwithdebinfo, asan (AddressSanitizer + UBSan)
cmake --build --preset release -j
ctest --preset release          # or ./build/release/bin/knit_tests (headless)
./build/release/bin/knit_gallery
```
Each preset builds in its own folder under `build/` (`build/release`, `build/debug`, ...). Use `release` to run the examples: a
debug build is unoptimised and several times slower. Without presets, `cmake -S . -B build/custom`
gives a Debug build; add `-DCMAKE_BUILD_TYPE=Release` for an optimised one. The other examples:
```bash
./build/release/bin/knit_gallery [--page layout] [--light] [--scale S] [--capture out.png]
./build/release/bin/knit_demo [--scale S] [--ui file.kui] [--scroll px] [--capture out.png]
./build/release/bin/knit_photos [FOLDER] [--open N] [--scale S] [--capture out.png]  # staggered photo grid + full view
./build/release/bin/knit_files [FOLDER] [--list] [--scale S] [--capture out.png]   # file browser: tree, grid/list, preview, menu
```
SDL3 (demo only) and doctest (tests only) are found or fetched. Options: `KNIT_BUILD_EXAMPLES`,
`KNIT_BUILD_TESTS`, `KNIT_BUILD_OPENGL_BACKEND`, `KNIT_BUILD_VULKAN_BACKEND` (needs Vulkan),
`KNIT_WARNINGS`, `KNIT_SANITIZE=address,undefined`, `KNIT_INSTALL`.

Use it from another CMake project:
```cmake
add_subdirectory(external/Knit)        # examples and tests stay off; or:
find_package(Knit 0.1 REQUIRED)        # installed package; also sets Knit_FONT_DIR
target_link_libraries(myapp PRIVATE Knit::retained Knit::opengl)
```

| Target | What it is |
|---|---|
| `Knit::core` | math, fonts (stb_truetype), draw lists, platform-neutral input; `DrawData` is the renderer contract |
| `Knit::retained` | widgets, flexbox layout, CSS styles, `.kui` markup, events, data binding |
| `Knit::opengl` | renderer: OpenGL 3.3 core / ES 3.0, loads GL through your loader, no dependencies |
| `Knit::vulkan` | renderer: Vulkan 1.3 dynamic rendering (option `KNIT_BUILD_VULKAN_BACKEND`) |

The library has no OS, window or graphics calls: the host fills `knit::Input` from its events and
draws the `DrawData` that `Document::paint()` returns (`examples/demo` shows an SDL3 host).

Rounded rectangles, borders and circles are drawn by the shader, the way browsers' GPU
renderers do it: each shape is one quad whose fragment shader computes the rounded box's signed
distance (any radius per corner, optional outline) and uses it as anti-aliased coverage. Every
`knit::Vertex` is drawn as colour × texture × coverage, where coverage is 1 for text and plain
images, so rounded images are the same shape quad on the image's texture. A custom renderer
implements that one formula; the shaders in `backends/` are about 40 lines each.

## Status
In progress. Widget tree, flexbox layout, cached painting, CSS style sheets,
events, controls (Button, Toggle, Slider, TextField, ScrollView, Image, SplitView, TreeView, VirtualList), `.kui` markup and data
binding work (M1–M6); Python bindings come last, planned for 2027. Roadmap: [docs/plan.md](docs/plan.md).

## How it was built
Knit was designed and directed by its author and implemented with heavy AI assistance (Claude,
by Anthropic). The author made the decisions: retained mode with CSS and markup instead of
copying an existing toolkit, the widget hierarchy, pluggable layout, per-widget paint caching,
the split from the immediate-mode library. The author also steered the work step by step and
reviewed the results. Every change is checked by headless unit tests, interaction tests that
drive the gallery, and screenshots of the example apps. Commits made with AI help say so in
their `Co-Authored-By` lines.

## License
MIT (see `LICENSE`). Vendored: `third_party/stb` (public domain / MIT); `assets/fonts/Inter-*`
(SIL Open Font License 1.1, see `assets/fonts/Inter-LICENSE.txt`). Fetched at build time when
not installed: Yoga (MIT) for `Knit::yoga`, SDL3 (zlib) for the examples, doctest (MIT) for the
tests.
