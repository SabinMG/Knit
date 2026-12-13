# Knit: plan

Started 2026-12-12 as `retained/` in a monorepo next to the immediate-mode library (now Loom, its own repo).

## 0. Decisions and progress
- **Shared layers:** `Knit::core` (math, fonts, draw lists, input) is part of this repo. Since the
  split (M7) Loom carries its own copy; the two repos share no code.
- **Formats and names are our own** (decided 2026-12-12, after M5): no Unity names and no copied
  formats. Style sheets are a subset of standard CSS (`.css`, CSS property names and values). Markup
  is `.kui` (XML, `<ui>` root, lowercase directives `style import use set`, capitalised element
  types). The API uses neutral or DOM vocabulary: Widget, Template, Capture/Bubble,
  ValueChangeEvent, `pointer-events`.
- **Three equal ways to build a tree:** C++ code, markup, Python. Markup and Python are layers over
  the C++ API, and can be mixed (load markup, then `find<Button>("save")` and wire it in code).
- **Python:** feasible and a good fit: Python runs only on events and bindings, never per frame,
  while layout, styling and paint stay in C++. Built late (M8) with nanobind, but the C++ API
  follows these rules from the start:
  - scripts hold `WidgetHandle`s (they know when the element is gone), never raw pointers;
  - callbacks are `std::function`;
  - every markup attribute is also settable by name (`setAttribute("text", ...)`, via a Registry);
  - templates have non-template twins (`find<T>(name)` / `find(name, typeName)`);
  - destruction during event dispatch is deferred.

| Milestone | Status |
|---|---|
| M0 `Knit::core`, root CMake, CI | done |
| M1 element tree, flexbox subset, Label, headless layout tests | done |
| M2 paint (backgrounds, borders, radii, opacity, overflow clip, text), font resolver, DPI scale, sample app (SDL3 + OpenGL) | done |
| M3 CSS parser, selectors, cascade, custom properties, hot reload; demo styled by `demo.css` | done |
| M4 events (capture/bubble, default actions), hover/active, focus + Tab, pointer capture, deferred destroy; Button, Toggle, Slider, TextField; built-in theme; interactive demo | done |
| M5 `.kui` markup (XML reader, Template, style/import/use/set), WidgetRegistry + setAttribute, selector queries; demo structure in markup | done |
| M5.1 rename away from Unity names/formats (CSS names, `.kui`, Capture/Bubble, pointer-events); `Widget` is the base class (was Element) | done |
| M6 binding (`Property<T>`, `Model`, `bind="..."`, two-way without echo), per-widget paint caching with move-by-offset, ScrollView; demo bound to a model | done |
| M7 split into two self-contained repos: **Knit** (retained) and **Loom** (immediate mode); see §0.1 | done |
| M7.1 `knit_gallery` (one page per widget/feature, themes via CSS variables, headless gallery tests); text wrapping (`white-space`, `\n`); flex fix: max-width/max-height limit the measure of non-stretched items | done |
| M8 Python module (nanobind), the inspector demo in Python | next |

### 0.1 M7: split into Knit and Loom (done 2026-12-12)
The monorepo became two self-contained repositories, easier to maintain and to read publicly:
- **Knit** (this repo): the retained library plus `Knit::core` and the OpenGL/Vulkan backends, all
  at the root (`include/knit/`, `src/` with `src/core/`, `backends/`, `examples/demo`, `tests/`).
  The core DrawList/Font tests moved here from the imgui tests; executables are `knit_tests` and
  `knit_demo`.
- **Loom** (`../Loom`): the immediate-mode library, renamed from knit to loom throughout
  (namespace `loom`, `include/loom/`, targets `Loom::loom`, `Loom::opengl`, `Loom::vulkan`,
  `LOOM_*` options, `loom_*` executables). Core is compiled into `Loom::loom`. Four golden images
  changed only because a sample text field reads "Loom" instead of "Knit".
- No cross-repo dependency: a fix to the shared drawing layer is made in both copies. RenderEngine
  has an unrelated private library also called loom; the name was kept knowingly.
- Checked: each repo configures, builds (no warnings), passes its tests and installs from a clean
  copy; small consumers build against both installed packages.

### 0.2 The gallery (M7.1, 2026-12-12)
`examples/gallery`: `gallery.kui` (sidebar, page container) imports one `.kui` per page from `pages/`;
one `gallery.css` styles everything and restyles the built-in controls through CSS variables, so
the light theme (`.theme-light`) and accent colours (`.accent-*`) are classes on the root.
`Gallery.cpp` wires pages by widget name. `knit_gallery_tests` drives the real files headlessly
(navigation, every page's interactions, theme switching, scrolling). Added for it: text wrapping
in `TextWidget` (`wrapText`, shared by measure and paint) and a flex fix (non-stretched items were
measured at the container's width, ignoring their own max-width).

Paint culling (done right after): widgets entirely outside their clip (an ancestor's
`overflow: hidden`, or the display) are neither recorded nor copied; their paint flag waits until
they scroll into view, and a clipping widget out of view skips its subtree. `stats().widgetsCulled`
counts them. The Scrolling page went from ~23.6k to ~4.5k vertices.

Shader-drawn shapes (done next): rounded rects, borders and circles are one quad each; the
fragment shader computes the rounded box's signed distance (per-corner radii, optional outline)
and uses it as coverage, as WebRender does. `knit::Vertex` grew from 20 to 48 bytes (half-size,
four radii, border; half-size 0 means an ordinary textured vertex; 56 with the image widget's
`shapePos`), both renderers and the Vulkan
SPIR-V were updated, and CSS's per-corner radii now reach the GPU unchanged (before, the largest
radius was applied to every rounded corner). Vertex counts: demo 4.5k → 1.7k, Scrolling page
4.5k → 2.9k, Buttons page 5.9k → 2.9k; screenshots match the CPU-built shapes. Loom still uses
the CPU fringes and would need the same change. Option 3 from the vertex-count discussion
(render scroll content to a texture) stays unneeded unless profiling says otherwise.

Image widget (done next, 2026-12-12): `knit::ImageData` in core decodes PNG, JPEG, BMP, TGA and
GIF with a private stb_image; `Image` shows a file (`src`, relative to the .kui in markup), pixels
made in code, or an application texture. `Document::setTextureHost` is the upload hook (the
library still makes no graphics calls); `Document::image(path)` caches decoded files; textures
upload on first paint and are destroyed on the paint after their source is released. CSS
`object-fit`; `border-radius` rounds the picture through a textured shape quad (`Vertex` gained
`shapePos`, 48 → 56 bytes, so shapes keep `uv` for their texture). Gallery page "Images" with
generated sample pictures. Not done: mipmaps (large downscales shimmer), `object-position`,
tinting monochrome icons with `color`, animated GIFs, async decoding.

SplitView and TreeView (2026-12-13), first needed by RenderEngine's editor and moved here because
they are generic (the user's rule: generic, reusable widgets go into Knit; engine-specific ones stay
in the engine). `SplitView`: weighted children (flex-grow, zero basis, the weights split what
padding leaves), resize by dragging the CSS gap, nested splits, `minPaneSize` as each child's
min-width/min-height, `onResize` for saving layouts. `TreeView` (a ScrollView): `TreeItem` rows
(indent, painted chevron, optional icon text, label, room for extra widgets), selection
none/single/multiple with Ctrl/Shift and a separate range anchor, keyboard (arrows fold and move,
Home/End, Space, Enter), double-click activates, right-click asks for a context menu, rename in
place with a TextField (Enter/clicking away commits through `onRename`, Escape cancels),
drag-and-drop before/into/after rows or onto the empty space (`onDrop` may veto and apply it to
the app's data). Gallery page "Trees and splits".
Not done: virtualised rows (every item is a widget; fine for hundreds, not 100k), lazy children
beyond `onExpand`, drop auto-scroll near the edges, type-to-find, a fixed-pixel pane mode for
SplitView (panes are proportional; a sidebar grows with the window), collapse-to-zero panes.

Example apps (2026-12-13): `knit_photos` (staggered grid + full view) and `knit_files` (file
browser: lazy folder tree, grid with thumbnails or sortable list, details with image/text
preview, path bar, filter, context menu and a modal name dialog built from plain widgets).
Found while building them: `ScrollView::scrollIntoView` read global rects, which postLayout()
hooks see before new descendants get theirs, so `TreeView::scrollToItem` on new items did
nothing; it now works from layout boxes (regression test in TreeViewTests). Also: focus() on a
widget whose `display: none` was just removed is refused until the next style pass (apps focus
after layout); no flex-wrap (the examples lay out grid rows themselves).

VirtualList (2026-12-13): a ScrollView whose content is as tall as all rows, with only the
items in view (plus `overscan` rows) as absolutely placed widgets, reused as they scroll out.
Fixed item size; list or grid (item width → columns). make/bind callbacks; refresh,
refreshItem, scrollToIndex, indexOf, forEachItem. Supporting changes: `ScrollView::scrollChanged()`
(virtual, called when the offset changes, so rows appear in the frame that scrolled);
`Document::update` styles and lays out again (up to 4 passes) when postLayout() hooks dirty the
tree, so the frame shows the settled result; `Image::setSource(shared_ptr<ImageSource>)` so many
Image widgets share one decode and texture. knit_files moved to it (no item cap; 50k files:
0.4 ms scroll frames, 34 item widgets). Not done: variable item heights, horizontal lists,
keeping focus on an item that scrolls out (its widget is reused).

Yoga layout engine (2026-12-13, branch `yoga-layout`): `Knit::yoga` wraps Yoga v3.2.2. Each
widget's Yoga node lives in its `LayoutData`; a pass syncs dirty widgets (styles through Yoga's
setters, which ignore unchanged values; children matched by node), calls `YGNodeCalculateLayout`
and reads back only the nodes Yoga flags. Measured widgets are Yoga leaves with a measure
function. Details: the root's own size constraints are replaced by the viewport (as in the built-in
engine); relative offsets are applied after layout (Yoga reads them from the flex-start edge, so
`top` moved boxes the wrong way in reversed directions); a destroyed widget's node is removed
from its parent with `YGNodeRemoveChild` first (`YGNodeFree` alone left the parent's layout
cached); rounding is off by default (`pointScaleFactor` option). Widgets moving between
documents now drop their layout state (the engines may differ). Every test suite runs twice
(`knit_add_tests` registers `<suite>_yoga` with `--layout=yoga`); all pass, ASan/UBSan too.
Comparison scenarios per feature agree; known differences are pinned in YogaLayoutTests (auto
margins, text overflow, growing from a basis below min-width, no shrinking in content-sized rows).
Found on the way: the built-in engine treated "no max-height" (infinity) as a limit, measuring
"at most infinity", so percentage bases inside a growing box collapsed it (fixed, regression
test). SplitView now uses percentage bases (weight × 100%) with shrinking for the gaps instead of
growing from a zero basis, so its panes follow the weights with either engine. Cost on the gallery
(1,709 widgets, Release): first layout 7 ms vs 6, a text change 0.06 ms vs 0.03, a resize 0.19 ms
vs 0.06. Not done: Yoga features Knit's styles don't expose (flex-wrap, align-content,
aspect-ratio, baseline), installing `Knit::yoga` when Yoga was fetched.

Popups (decided 2026-12-13): no Popup/Menu/Dropdown/Tooltip widget in Knit for now; apps build
them from existing parts. An absolute-positioned `Widget` appended last to the root draws on top
and is hit first; place it from the anchor's `globalRect()`; a Capture-phase PointerDown callback
on the root closes it on outside clicks. It must live at the root (an `overflow: hidden` ancestor
would clip it; there is no z-index).

Seen while building it (not done yet):
- No monospace font for code snippets (only Inter ships); no `font-family` property.
- The gallery had an `.avatar` class already (contacts), which the new images page reused by
  accident; class names in one sheet share one namespace, as in CSS. Scoped sheets would help.
- No pointer cursor on clickable non-buttons (nav items, accent dots); `cursor` isn't a CSS property.
- A row of toggles overlaps its labels when the window is narrow at large scales (seen at 3×
  in a 1400 px window): the switches shrink instead of the row wrapping or the labels cutting.
- Selectors like `.page-view .knit-scroll-view__content` reach nested ScrollViews too (plain CSS
  behaviour); the gallery uses child selectors. A `::content`-style part selector would read better.

**Layout is a pluggable layer** (`include/knit/retained/LayoutEngine.hpp`): `Document::setLayoutEngine()`
takes any `LayoutEngine`. The built-in `FlexLayoutEngine` is the default; `Knit::yoga`
(`KNIT_BUILD_YOGA`, Yoga found or fetched) adds `makeYogaLayoutEngine()` without touching the
rest of the library, and `Document::setDefaultLayoutEngine` picks the engine for new documents.
Engines read computed styles, call `measureContent` (MeasureMode matches Yoga's), write rects with
`setLayout`, keep per-element state in `LayoutData` (owned by the element; a Yoga node fits there),
and learn about changes only through `layoutDirty` flags + `LayoutData::invalidate()`.

Built-in engine (`src/FlexLayout.cpp`): border-box sizes, single-line flexbox with direction
(+ reverse), justify, align-items/self, grow/shrink/basis, min/max, row/column gap, margins,
padding, borders, percentages, relative offsets, absolute positioning, `display: none`. Per-element
measure cache, and clean subtrees laid out again at the same size are skipped (`UpdateStats`
shows idle frames do zero work). Not yet: flex-wrap, auto margins, align-content, text wrapping.
Min sizes default to 0 (as in Yoga, unlike CSS's content-based `auto`), so content can
overflow a too-small parent; ScrollView (M6) handles that.

Paint, as built (`src/Paint.cpp`): one DrawList for the document, rebuilt only when something
changed (style, layout, text, font atlas version) and returned as is on idle frames. Elements
draw background + border from the computed style, then `paintContent()` (virtual: Label draws
text; custom and later Python elements override it), then children; `overflow: hidden` clips to
the padding box; opacity multiplies down the tree. Per-corner radii are approximated (largest
radius on the corners that have one); uneven border widths draw square. Fonts come from a
`FontResolver(size, weight, style)` so text is rasterised at the exact size; layout is in logical pixels,
paint multiplies by `Document::setScale()`. Per-subtree geometry caching is M6.

CSS, as built (`src/StyleSheet.cpp`, `src/StyleProperties.cpp`): selectors with type, `*`, `#name`,
`.class`, `:hover :active :focus :disabled :checked :root`, descendant and `>` combinators, comma
lists (no namespace prefixes). Specificity as in CSS; ties go to the later rule, sheets on
ancestors come before sheets nearer the element, inline style wins. Values: px, %, auto, none,
colours (`#rgb[a]`, `#rrggbb[aa]`, `rgb()`, `rgba()`, names), enums by their CSS keywords (font-weight also takes 1–1000); shorthands
`margin padding border-width border-radius flex gap`. Custom properties are inherited and
`var(--x, fallback)` is resolved per element (rules using var() keep the raw value). Parsing never
throws: bad declarations, selectors and at-rules are skipped with line:column diagnostics.
`setStyleProperty(name, value)` is the by-name entry point markup and Python will use.
Sheets attach to any element (`addStyleSheet`) and apply to its subtree; editing or reloading a
sheet bumps its version and the next update restyles that subtree. Class, name and state changes
restyle the element's subtree (descendant selectors). Not yet: `transition-*`, `:first-child`
and other structural pseudo-classes, `@import`, sibling combinators, per-side border colours,
rule indexing for large sheets (every rule is tested per restyled element).

Events, as built (`include/knit/retained/Events.hpp`, `src/Input.cpp`): `Document::processInput`
hit-tests (later siblings on top, `overflow: hidden` clips, `pointer-events: none` (inherited), hidden/none
skipped), keeps the hover chain (`:hover` on the element and its ancestors, enter/leave events),
presses (`:active` chain, Click when released over the pressed element), focus (follows the
press to the nearest focusable ancestor; Tab/Shift+Tab in tree order; FocusIn/Out) and pointer
capture (auto-released when no button is down). Dispatch copies the path as handles; elements
removed during dispatch are destroyed after it. Callbacks: `on<E>(fn, phase)` / `off(id)` and an
untyped `on(EventType, fn)` for bindings. Controls (`src/Controls.cpp`) act in `defaultAction`,
which runs on the target and then each ancestor while bubbling (so clicks on a toggle's label
toggle it). TextField: UTF-8 caret/selection, clipboard (host handlers or internal), horizontal
scrolling, placeholder, IME rect via `Widget::textInputCaret`. Not yet: caret blink, word
navigation, undo, multi-line text, `:disabled` inherited by descendants, ScrollView/wheel
scrolling (M6), keyboard focus ring styling beyond `:focus`.

Markup, as built (`src/Markup.cpp`, `src/Registry.cpp`): `.kui` files, read by a small XML reader
(elements, quoted attributes, text, comments, `<?xml?>`, doctype, CDATA, the five entities and
`&#N;`). The root must be `<ui>`. `Template` parses once (loading `<style src>` sheets and
`<import name src>` files relative to the file, with a depth limit), and `instantiate(parent)` /
`create()` build elements any number of times. `<style>` sheets attach to the element
instantiated into. `<use template>` makes a Widget holding the imported tree, and
`<set target>` sets attributes on named elements inside it. Text content sets `text`. Widget
types and attributes come from `WidgetRegistry` (global or passed in): common attributes (name,
class, style, enabled, focusable) plus per-type ones (Slider min/max/value, TextField
value/placeholder, Toggle label/value), applied in a defined order (min/max before value).
Errors are diagnostics with line:column, and unknown types are skipped along with their subtree.
Not yet: markup hot reload (it would rebuild the tree and need callbacks rewired), `bind`, slots
for child content in imported templates.

Binding, as built (`include/knit/retained/Binding.hpp`): `Property<T>` (notifies after a change,
not for equal values), `Subscription` (RAII; safe if the property dies first), `PropertyBase` with
`toString`/`fromString` so any property can be shown or edited as text, and `Model` (named
properties and nested models, found by dotted path). `Widget::bind(property)` uses two hooks a
widget overrides, `canBind` and `showBoundValue`, and controls write user edits back with
`writeBound`. A widget isn't asked to show its own write again, so the TextField caret stays put.
Markup sets `bind="path"`, and `Widget::bindTree(model)` resolves the paths. Label is one-way;
Toggle, Slider and TextField are two-way. Not yet: formatting for bound labels (`"%.2f"`), lists
bound to collections, validation messages, undo.

Paint caching, as built (`src/Paint.cpp`, `src/PaintCache.hpp`): each widget's own geometry is
recorded into a scratch list and kept with the origin, size, content box, alpha and paint epoch it
was recorded for. UVs stay in texels, since atlas growth keeps texel coordinates. paint() walks the
tree and copies each cache into the frame's list, moved by origin delta, re-recording only widgets
with markRepaint or a changed size, alpha or epoch (fonts, scale, atlas). Clips set inside
paintContent are kept per segment. The walk and copy are O(widgets) per changed frame; idle frames
return the finished list untouched.

ScrollView, as built (`widgets/ScrollView.hpp`): viewport (clips) > content (flex-shrink 0, natural
height) plus an absolutely positioned bar whose thumb is drawn in paintContent from the view's
state (so dragging relayouts nothing). Scrolling sets `Widget::setChildrenOffset` on the viewport:
the document recomputes document rectangles without layout, and paint copies cached geometry at the
new offset. `postLayout()` clamps the offset after layout, and `hitTest()` lets clicks through the
bar while nothing overflows. Not yet: horizontal scrolling, keyboard scrolling, scrolling focused
widgets into view automatically, kinetic or touch scrolling.

Fixed along the way: the flex engine's measure cache could return a stale size after invalidation
(`next` wasn't reset); rounded rectangles whose radius is half their size (pills, circles) had
spike artifacts from repeated path points (core; one golden image of the immediate-mode library updated).

## 1. Why a second library
Loom is immediate-mode: the UI is code that runs every frame. Knit keeps a persistent
element tree instead:

| | Loom (immediate) | Knit (retained) |
|---|---|---|
| UI definition | function called each frame | tree built once, then mutated |
| State | in app data; widget state keyed by ID | in elements; synced with app data by binding |
| Per-frame cost | whole UI rebuilt | only dirty subtrees re-laid out / repainted |
| Styling | `Style` struct, code | style sheets, classes, states (hover, pressed...) |
| Best for | tools, debug UI, mid-size editors | large UIs, designer styling, animation, shipped apps |

## 2. Shared lower layers (decided)
Math, fonts, draw lists and input don't depend on immediate mode. They were first shared as
`Knit::core` inside the monorepo, and since M7 each repo keeps its own copy (Knit: `Knit::core`;
Loom: compiled into `Loom::loom`). Knit renders by producing `DrawList`s, so its backends are the
same OpenGL/Vulkan renderers.

## 3. Layout of the code (as built)
```
CMakeLists.txt                   targets Knit::core, Knit::retained (+ backends), package Knit
include/knit/                    core: Math, Font, DrawList, Input, detail/Utf8
src/core/                        core: DrawList.cpp, Font.cpp
third_party/stb, assets/fonts    vendored stb_truetype, Inter
backends/opengl, backends/vulkan renderers (Knit::opengl, Knit::vulkan), depend only on core
cmake/                           KnitOptions.cmake (warnings, sanitizers, doctest), package config
include/knit/retained/
  Retained.hpp                 includes everything
  Widget.hpp                   base class of every widget (and the plain container): tree, style,
                               layout box, dirty flags, events, focus; WidgetT, WidgetHandle
  Widgets.hpp                  includes every built-in widget
  widgets/                     one header per widget: TextWidget, Label, Button, Toggle, Slider, TextField
  Document.hpp                 root: owns the tree; input → update (style, layout) → paint
  Events.hpp                   event types, capture/bubble phases
  Style.hpp                    style properties (KNIT_STYLE_PROPERTIES), Style, ComputedStyle
  StyleSheet.hpp               CSS parser, selectors, sheets
  LayoutEngine.hpp             pluggable layout interface (+ built-in flexbox)
  Paint.hpp                    PaintContext for paintContent()
  Registry.hpp                 WidgetRegistry: type names and attributes for markup / Python
  Markup.hpp                   .kui Template
src/                           one .cpp per header; src/widgets/ mirrors widgets/
                               (WidgetsInternal.hpp: private helpers shared by widgets)
examples/demo/                   standalone SDL3 + OpenGL app: demo.kui, demo.css, DemoUi.cpp
tests/                           doctest, headless (core and retained)
```
A new built-in widget is `widgets/Name.hpp` + `src/widgets/Name.cpp`, added to `Widgets.hpp`, the
CMake source list and the registry (`src/Registry.cpp`); its default look goes in the theme
(`src/Theme.cpp`, one CSS sheet for all widgets).

### Frame flow
```
document.processInput(input);    // hit-test, dispatch events, run callbacks, mutate tree
document.update(dt);             // bindings pull changed values; transitions advance
document.layout(size);           // only subtrees marked layoutDirty
const DrawData& d = document.paint(); // reuse cached geometry for clean subtrees
renderer.prepare(...) / render(...);  // Knit::opengl or Knit::vulkan
```

### Core pieces and design notes
1. **Element tree**
   - `Element` owns its children (`std::vector<std::unique_ptr<Element>>`), with a parent pointer.
   - Holds `name`, `classes`, `pseudoState` (hover/active/focus/disabled/checked), a computed
     style, a layout box (rect, content size) and a cached `DrawList` per element or subtree.
   - Builder API: `auto& b = panel.add<Button>("Reset").onClick([&]{ ... });`
   - Removing an element during its own event callback must be safe: defer destruction to the end of dispatch.
2. **Layout: flexbox subset (write our own first; Yoga is the fallback)**
   - direction row/column, justify, align, grow/shrink/basis, gap, padding, margin,
     min/max size, absolute position for overlays.
   - Two-pass: measure (bottom-up, text measured via `Font::measure`), then arrange (top-down).
   - Text wrapping needs a width-dependent measure: re-measure when the constraint changes.
   - Cache the result; changing a style or content marks `layoutDirty` up to the nearest root that has a fixed size.
3. **Styles**
   - Start with C++ style objects plus class selectors (`.primary`, `Button:hover`).
   - Specificity: inline > class+state > class > type. Inherited properties: font, color.
   - Later: a CSS-subset text format with hot reload.
   - Changing pseudo-state (hover) re-resolves styles for that element only, and repaints, with no re-layout unless the change affects layout.
4. **Events**
   - Hit-test the tree top-down (respect clipping, z-order for popups/overlays).
   - Dispatch: capture (root → target), target, bubble (target → root); `stopPropagation()`.
   - Mouse capture while dragging (slider, scrollbar), focus manager, Tab navigation
     (Loom doesn't have it yet), keyboard → focused element, text input/IME via `FrameOutput`.
5. **Dirty tracking and paint caching**
   - Flags: `styleDirty`, `layoutDirty`, `paintDirty`, propagated to ancestors as "child dirty".
   - Each element (or each layer/scroll view) keeps its own `DrawList`. Paint only regenerates dirty ones.
     Final `DrawData` lists them in order. Scrolling = translate/clip, without repainting content.
   - Measure it: the inspector demo should show near-zero work on idle frames.
6. **Data binding (the hardest part, keep it small)**
   - `Property<T>` with change notification, plus `bind(field, getter, setter)` for plain fields.
   - Start with polling bindings (compare the value each frame for bound elements only), then add push
     notifications where it matters. Avoid feedback loops: UI→data writes must not echo back.
   - Undo integration later (transactions around setter calls).
7. **Later**
   - Markup, animations/transitions, virtualised list/tree view.
   - Popups/menus/tooltips layer, docking, accessibility tree.

## 4. Milestones
1. **M0, setup:** decide share vs copy (§2); CMake skeleton, doctest, a headless test harness that
   feeds `Input` and inspects the tree/DrawData.
2. **M1, tree + layout:** Element, flexbox subset (row/column, grow, padding, gap, align),
   Label and Panel; layout unit tests (no rendering needed).
3. **M2, paint + render:** per-element DrawLists, styles with states, sample app on SDL3 plus
   `Knit::vulkan` (copy the `examples/vulkan_host` setup).
4. **M3, events + widgets:** hit-test, bubbling, focus, capture; Button, Checkbox, Slider, TextField.
5. **M4, binding + the inspector demo:** rebuild Loom's editor inspector panel; compare
   code size and per-frame CPU time with the immediate version.
6. **M5, caching and polish:** dirty-subtree repaint, ScrollView, style sheets, then markup.

## 5. Reference reading
- Retained toolkits in general (DOM/CSS, Qt Widgets/QML, Unity UI Toolkit, Slate): read for ideas only; Knit uses its own names and formats.
- Unreal Slate: declarative `SNew` widget tree, attributes (`TAttribute`) as lazy bindings.
- Yoga (flexbox engine) and the CSS Flexbox spec for layout behaviour.
- Godot `Control` nodes: containers as layout (an alternative to flexbox).
- Dear ImGui and Loom: the immediate-mode baseline to compare against.
