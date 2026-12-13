// The gallery's behaviour. Structure comes from gallery.kui and pages/*.kui, the look from
// gallery.css. Everything here finds widgets by name and adds what markup can't say: callbacks,
// a data model, lists made in code.

#include "Gallery.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <string>

namespace gallery {

using namespace knit::retained;
using knit::Color;

namespace {

constexpr std::array<std::string_view, 13> kPages{"overview", "text",      "buttons", "toggles", "text-input", "layout", "styling",
                                                  "scrolling", "images",   "trees",   "binding", "markup",     "events"};
constexpr std::array<std::string_view, 5> kAccents{"blue", "violet", "teal", "amber", "rose"};

std::string fixed(float v, int decimals) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, static_cast<double>(v));
    return buf;
}

const char* keyName(knit::Key k) {
    using knit::Key;
    switch (k) {
    case Key::Tab: return "Tab";
    case Key::Left: return "Left";
    case Key::Right: return "Right";
    case Key::Up: return "Up";
    case Key::Down: return "Down";
    case Key::PageUp: return "PageUp";
    case Key::PageDown: return "PageDown";
    case Key::Home: return "Home";
    case Key::End: return "End";
    case Key::Insert: return "Insert";
    case Key::Delete: return "Delete";
    case Key::Backspace: return "Backspace";
    case Key::Space: return "Space";
    case Key::Enter: return "Enter";
    case Key::Escape: return "Escape";
    case Key::A: return "A";
    case Key::C: return "C";
    case Key::V: return "V";
    case Key::X: return "X";
    case Key::Y: return "Y";
    case Key::Z: return "Z";
    default: return "?";
    }
}

const char* phaseName(Phase p) {
    switch (p) {
    case Phase::Capture: return "capture";
    case Phase::Target: return "target";
    default: return "bubble";
    }
}

std::size_t countWidgets(Widget& w) {
    std::size_t n = 0;
    w.forEach([&](Widget&) { ++n; });
    return n;
}

} // namespace

struct Gallery::State {
    Document& doc;
    std::filesystem::path baseDir;
    std::vector<Diagnostic> problems;

    // Data binding page.
    Model model;
    Property<std::string>& name = model.child("player").add<std::string>("name", "Ada");
    Property<int>& level = model.child("player").add<int>("level", 12);
    Property<float>& volume = model.child("player").add<float>("volume", 0.7f);
    Property<bool>& muted = model.child("player").add<bool>("muted", false);
    std::vector<Subscription> subscriptions; // capture `this`: they live exactly as long

    std::string currentPage;
    int clicks = 0;
    int contactsAdded = 0;
    WidgetHandle foundRow;
    // Layout playground: the class chosen in each group, e.g. "dir-row".
    std::string direction = "dir-row", justify = "j-flex-start", align = "a-center";
    float gap = 8.0f;
    // Overview tiles: the latest numbers, and whether the next frame is our own tile update.
    UpdateStats lastStats;
    std::size_t lastVertices = 0;
    bool haveStats = false;
    bool skipNextFrame = false;
    std::string typed;
    unsigned patternSeed = 1;

    State(Document& d, std::filesystem::path base) : doc(d), baseDir(std::move(base)) {}

    Widget& root() { return doc.root(); }

    template <class T = Widget>
    T* need(std::string_view widgetName) {
        T* w = root().find<T>(widgetName);
        if (!w) problems.push_back({0, 0, "gallery markup has no " + std::string(widgetName)});
        return w;
    }
};

// ---- Building and wiring ----------------------------------------------------------------------

namespace {

using State = Gallery::State;

void wireFrame(const std::shared_ptr<State>& st, Gallery& g) {
    for (std::string_view id : kPages)
        if (Widget* item = st->need("nav-" + std::string(id)))
            item->on<ClickEvent>([&g, page = std::string(id)](ClickEvent&) { g.showPage(page); });

    if (auto* light = st->need<Toggle>("light-theme")) light->onChange([&g](bool on) { g.setLightTheme(on); });

    for (std::string_view accent : kAccents) {
        Widget* dot = st->need("accent-" + std::string(accent));
        if (!dot) continue;
        dot->on<ClickEvent>([st, accent](ClickEvent&) {
            Widget& root = st->root();
            for (std::string_view a : kAccents) {
                root.removeClass("accent-" + std::string(a));
                if (Widget* d = root.find("accent-" + std::string(a))) d->toggleClass("current", a == accent);
            }
            if (accent != "blue") root.addClass("accent-" + std::string(accent)); // blue is the default
        });
    }
}

void wireText(const std::shared_ptr<State>& st) {
    auto* slider = st->need<Slider>("wrap-width");
    auto* value = st->need<Label>("wrap-width-value");
    Widget* box = st->need("wrap-box");
    if (!slider || !value || !box) return;
    auto apply = [value = value->handle(), box = box->handle()](float v) {
        if (Widget* b = box.get()) b->style().width = px(std::round(v));
        if (auto* l = value.as<Label>()) l->setText(std::to_string(static_cast<int>(std::round(v))));
    };
    slider->onChange(apply);
    apply(slider->value());
}

void wireButtons(const std::shared_ptr<State>& st) {
    auto* label = st->need<Label>("count-label");
    if (auto* b = st->need<Button>("count-button"); b && label)
        b->onClick([st, l = label->handle()] {
            ++st->clicks;
            if (auto* lab = l.as<Label>())
                lab->setText(st->clicks == 1 ? "Clicked once." : "Clicked " + std::to_string(st->clicks) + " times.");
        });
    if (auto* b = st->need<Button>("count-reset"); b && label)
        b->onClick([st, l = label->handle()] {
            st->clicks = 0;
            if (auto* lab = l.as<Label>()) lab->setText("Not clicked yet.");
        });

    Widget* seg = st->need("segmented");
    auto* segLabel = st->need<Label>("segmented-label");
    if (!seg || !segLabel) return;
    for (std::size_t i = 0; i < seg->childCount(); ++i)
        if (auto* b = dynamic_cast<Button*>(&seg->child(i)))
            b->onClick([group = seg->handle(), self = b->handle(), l = segLabel->handle()] {
                Widget* gw = group.get();
                auto* me = self.as<Button>();
                if (!gw || !me) return;
                for (std::size_t k = 0; k < gw->childCount(); ++k) gw->child(k).removeClass("current");
                me->addClass("current");
                if (auto* lab = l.as<Label>()) lab->setText("Showing: " + me->text());
            });
}

void wireToggles(const std::shared_ptr<State>& st) {
    auto* level = st->need<Slider>("level");
    auto* value = st->need<Label>("level-value");
    Widget* fill = st->need("meter-fill");
    if (level && value && fill) {
        auto apply = [value = value->handle(), fill = fill->handle()](float v) {
            if (auto* l = value.as<Label>()) l->setText(std::to_string(static_cast<int>(std::round(v))));
            if (Widget* f = fill.get()) f->style().width = pct(v);
        };
        level->onChange(apply);
        apply(level->value());
    }
    if (auto* show = st->need<Toggle>("show-meter"))
        if (Widget* row = st->need("meter-row"))
            show->onChange([r = row->handle()](bool on) {
                if (Widget* w = r.get()) w->toggleClass("hidden", !on);
            });
}

void wireTextInput(const std::shared_ptr<State>& st) {
    if (auto* live = st->need<TextField>("live-field"))
        if (auto* echo = st->need<Label>("live-echo"))
            live->onChange([e = echo->handle()](const std::string& text) {
                if (auto* l = e.as<Label>()) l->setText(text.empty() ? "You typed: (nothing)" : "You typed: " + text);
            });

    auto* field = st->need<TextField>("submit-field");
    Widget* list = st->need("submitted");
    if (!field || !list) return;
    auto submit = [f = field->handle(), l = list->handle()] {
        auto* tf = f.as<TextField>();
        Widget* lw = l.get();
        if (!tf || !lw || tf->value().empty()) return;
        lw->add<Label>("•  " + tf->value());
        if (lw->childCount() > 5) lw->remove(lw->child(0)); // keep the last five
        tf->setValue("");
    };
    field->onSubmit([submit](const std::string&) { submit(); });
    if (auto* b = st->need<Button>("submit-button")) b->onClick(submit);
}

void showStageCss(State& st) {
    if (auto* code = st.root().find<Label>("stage-css")) {
        auto value = [](const std::string& cls) { return cls.substr(cls.find('-') + 1); };
        code->setText(".stage {\n    flex-direction: " + value(st.direction) + ";\n    justify-content: " + value(st.justify) +
                      ";\n    align-items: " + value(st.align) + ";\n    gap: " + std::to_string(static_cast<int>(st.gap)) + "px;\n}");
    }
}

void wireLayout(const std::shared_ptr<State>& st) {
    Widget* stage = st->need("stage");
    if (!stage) return;
    struct Group {
        const char* name;
        std::string State::* chosen;
    };
    for (const Group& group : {Group{"pick-dir", &State::direction}, Group{"pick-justify", &State::justify}, Group{"pick-align", &State::align}}) {
        Widget* g = st->need(group.name);
        if (!g) continue;
        for (std::size_t i = 0; i < g->childCount(); ++i) {
            auto* b = dynamic_cast<Button*>(&g->child(i));
            if (!b) continue;
            b->onClick([st, chosen = group.chosen, gh = g->handle(), self = b->handle(), stageH = stage->handle()] {
                Widget* gw = gh.get();
                Widget* me = self.get();
                Widget* s = stageH.get();
                if (!gw || !me || !s) return;
                for (std::size_t k = 0; k < gw->childCount(); ++k) gw->child(k).removeClass("current");
                me->addClass("current");
                s->removeClass((*st).*chosen);
                (*st).*chosen = me->name();
                s->addClass(me->name()); // the button's name is the class it sets
                showStageCss(*st);
            });
        }
    }
    if (auto* gap = st->need<Slider>("gap")) {
        auto apply = [st, stageH = stage->handle()](float v) {
            st->gap = std::round(v);
            if (Widget* s = stageH.get()) {
                s->style().columnGap = st->gap;
                s->style().rowGap = st->gap;
            }
            if (auto* l = st->root().find<Label>("gap-value")) l->setText(std::to_string(static_cast<int>(st->gap)) + "px");
            showStageCss(*st);
        };
        gap->onChange(apply);
        apply(gap->value());
    }
}

void wireStyling(const std::shared_ptr<State>& st) {
    for (const auto& [name, light] : {std::pair{"theme-dark", false}, std::pair{"theme-light", true}})
        if (auto* b = st->need<Button>(name))
            b->onClick([st, on = light] {
                if (auto* t = st->root().find<Toggle>("light-theme")) t->setValue(on); // notifies: the toggle switches the theme
            });
}

void wireScrolling(const std::shared_ptr<State>& st) {
    static constexpr std::array<Color, 4> kDots{Color::hex(0x5b7cfa), Color::hex(0x14a3a0), Color::hex(0xd9861c), Color::hex(0xe04f7a)};
    static constexpr std::array<const char*, 4> kKinds{"Mesh", "Light", "Camera", "Script"};
    auto* list = st->need<ScrollView>("long-list");
    if (list) {
        Widget& content = list->contentContainer();
        for (int i = 1; i <= 200; ++i) {
            auto& row = content.add<Widget>().addClass("list-row");
            row.setName("row-" + std::to_string(i));
            row.add<Label>(std::to_string(i)).addClass("list-index");
            Widget& dot = row.add<Widget>().addClass("list-dot");
            dot.style().backgroundColor = kDots[static_cast<std::size_t>(i) % 4];
            row.add<Label>(std::string(kKinds[static_cast<std::size_t>(i) % 4]) + " " + std::to_string(i)).addClass("grow");
            row.add<Label>(fixed(static_cast<float>(i * 37 % 1000) / 10.0f, 1) + " KB").addClass("faint");
        }
    }
    auto jump = [st, l = list ? list->handle() : WidgetHandle{}] {
        auto* view = l.as<ScrollView>();
        auto* field = st->root().find<TextField>("jump-field");
        if (!view || !field) return;
        const std::string& text = field->value();
        int n = 0;
        std::from_chars(text.data(), text.data() + text.size(), n);
        n = std::clamp(n, 1, 200);
        if (Widget* old = st->foundRow.get()) old->removeClass("found");
        if (Widget* row = view->find("row-" + std::to_string(n))) {
            row->addClass("found");
            st->foundRow = row->handle();
            view->scrollIntoView(*row);
        }
    };
    if (auto* b = st->need<Button>("jump-button")) b->onClick(jump);
    if (auto* f = st->need<TextField>("jump-field")) f->onSubmit([jump](const std::string&) { jump(); });

    if (auto* nested = st->need<ScrollView>("nested")) {
        Widget& outer = nested->contentContainer();
        auto filler = [](Widget& parent, const std::string& prefix, int count) {
            for (int i = 1; i <= count; ++i) parent.add<Label>(prefix + " line " + std::to_string(i)).addClass("filler");
        };
        filler(outer, "Outer", 4);
        for (int k = 1; k <= 2; ++k) {
            auto& inner = outer.add<ScrollView>().addClass("nested-inner");
            filler(inner.contentContainer(), "Inner view " + std::to_string(k) + ",", 12);
            filler(outer, "Outer", 5);
        }
    }
}

/// A smooth interference pattern, different for each seed: RGBA pixels made in code.
knit::ImageData makePattern(int width, int height, unsigned seed) {
    auto random = [&seed] { // small LCG: the same seed gives the same picture
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / static_cast<float>(1u << 24);
    };
    struct Wave { float fx, fy, phase; };
    std::array<Wave, 3> waves{};
    for (Wave& w : waves) w = {(random() - 0.5f) * 0.09f, (random() - 0.5f) * 0.09f, random() * 6.283f};
    const float hue = random();
    knit::ImageData img;
    img.width = width;
    img.height = height;
    img.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            float v = 0.0f;
            for (const Wave& w : waves) v += std::sin(static_cast<float>(x) * w.fx + static_cast<float>(y) * w.fy + w.phase);
            const float t = v / 6.0f + 0.5f; // 0..1
            auto channel = [&](float offset) { // a soft palette around a random hue
                const float c = 0.5f + 0.5f * std::cos(6.283f * (hue + t * 0.35f + offset));
                return static_cast<std::uint8_t>(std::lround(70.0f + 130.0f * c * (0.45f + 0.55f * t)));
            };
            std::uint8_t* px = &img.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4];
            px[0] = channel(0.0f);
            px[1] = channel(0.33f);
            px[2] = channel(0.67f);
            px[3] = 255;
        }
    return img;
}

void wireImages(const std::shared_ptr<State>& st) {
    // Files that failed to load are markup problems too (a wrong path in a .kui).
    st->root().forEach([&](Widget& w) {
        if (auto* img = dynamic_cast<Image*>(&w); img && !img->error().empty())
            st->problems.push_back({0, 0, "image: " + img->error()});
    });
    auto* image = st->need<Image>("generated");
    auto* info = st->need<Label>("pattern-info");
    if (!image || !info) return;
    auto regenerate = [s = st.get(), img = image->handle(), lbl = info->handle()] {
        auto* i = img.as<Image>();
        auto* l = lbl.as<Label>();
        if (!i || !l) return;
        i->setImage(makePattern(256, 160, s->patternSeed));
        l->setText("seed " + std::to_string(s->patternSeed) + ", 256 × 160 RGBA");
        ++s->patternSeed;
    };
    regenerate();
    if (auto* b = st->need<Button>("new-pattern")) b->onClick(regenerate);
}

void wireTrees(const std::shared_ptr<State>& st) {
    auto* tree = st->need<TreeView>("outline");
    auto* selection = st->need<Label>("tree-selection");
    auto* action = st->need<Label>("tree-action");
    if (!tree || !selection || !action) return;
    const WidgetHandle t = tree->handle(), sel = selection->handle(), act = action->handle();
    auto say = [act](std::string text) {
        if (auto* l = act.as<Label>()) l->setText(std::move(text));
    };
    tree->onSelectionChange([t, sel] {
        auto* view = t.as<TreeView>();
        auto* label = sel.as<Label>();
        if (!view || !label) return;
        std::string text;
        for (TreeItem* it : view->selectedItems()) text += (text.empty() ? "" : ", ") + it->text();
        label->setText(text.empty() ? "Nothing" : text);
    });
    tree->onActivate([t](TreeItem& item) {
        if (auto* view = t.as<TreeView>()) view->beginRename(item);
    });
    tree->onRename([say](TreeItem& item, const std::string& text) {
        if (text.empty()) {
            say("Rename refused: a name can't be empty");
            return false;
        }
        say("Renamed \"" + item.text() + "\" to \"" + text + "\"");
        return true;
    });
    tree->onDrop([say](const TreeDrop& d) {
        static constexpr const char* kWhere[] = {"before", "into", "after"};
        std::string what = d.items.size() == 1 ? "\"" + d.items[0]->text() + "\"" : std::to_string(d.items.size()) + " items";
        say("Moved " + what + " " + (d.target ? std::string(kWhere[static_cast<int>(d.position)]) + " \"" + d.target->text() + "\""
                                             : std::string("to the end")));
        return true; // let the tree move them
    });
    tree->onContextMenu([say](TreeItem* item, knit::Vec2) { say(item ? "Context menu for \"" + item->text() + "\"" : "Context menu (empty space)"); });

    if (auto* add = st->need<Button>("tree-add"))
        add->onClick([t, say, n = std::make_shared<int>(0)] {
            auto* view = t.as<TreeView>();
            if (!view) return;
            const auto selected = view->selectedItems();
            TreeItem& item = selected.empty() ? view->addItem("New item " + std::to_string(++*n))
                                              : selected.back()->addItem("New item " + std::to_string(++*n));
            item.reveal();
            view->select(item, TreeView::SelectAction::Replace, true);
            view->scrollToItem(item);
            say("Added \"" + item.text() + "\"");
        });
    if (auto* rename = st->need<Button>("tree-rename"))
        rename->onClick([t] {
            auto* view = t.as<TreeView>();
            if (!view) return;
            const auto selected = view->selectedItems();
            if (!selected.empty()) view->beginRename(*selected.back());
        });
    if (auto* del = st->need<Button>("tree-delete"))
        del->onClick([t, say] {
            auto* view = t.as<TreeView>();
            if (!view) return;
            const auto selected = view->selectedItems();
            if (selected.empty()) return;
            say("Deleted " + std::to_string(selected.size()) + (selected.size() == 1 ? " item" : " items"));
            std::vector<WidgetHandle> doomed;
            for (TreeItem* it : selected) doomed.push_back(it->handle());
            for (const WidgetHandle& h : doomed) // an item inside a deleted one has already gone with it
                if (auto* it = h.as<TreeItem>(); it && it->treeView() == view) it->removeFromParent();
            view->clearSelection(true);
        });
}

void wireBinding(const std::shared_ptr<State>& st) {
    for (const std::string& p : st->root().bindTree(st->model)) st->problems.push_back({0, 0, p});

    auto showGreeting = [s = st.get()] {
        if (auto* g = s->root().find<Label>("greeting"))
            g->setText("Hello, " + (s->name.get().empty() ? std::string("stranger") : s->name.get()) + "! Level " +
                       std::to_string(s->level.get()) + (s->muted.get() ? ", muted." : ", volume " + std::to_string(static_cast<int>(std::round(s->volume.get() * 100))) + "%."));
    };
    auto showVolume = [s = st.get()] {
        if (auto* v = s->root().find<Label>("volume-value")) v->setText(std::to_string(static_cast<int>(std::round(s->volume.get() * 100))) + "%");
    };
    auto showMuted = [s = st.get()] {
        if (Widget* row = s->root().find("volume-row")) row->toggleClass("volume-off", s->muted.get());
        if (Widget* slider = s->root().find("volume-slider")) slider->setEnabled(!s->muted.get());
    };
    st->subscriptions.push_back(st->name.subscribe(showGreeting));
    st->subscriptions.push_back(st->level.subscribe(showGreeting));
    st->subscriptions.push_back(st->volume.subscribe([=] { showVolume(); showGreeting(); }));
    st->subscriptions.push_back(st->muted.subscribe([=] { showMuted(); showGreeting(); }));
    showGreeting();
    showVolume();
    showMuted();

    if (auto* b = st->need<Button>("bind-reset"))
        b->onClick([s = st.get()] {
            s->name = "Ada";
            s->level = 12;
            s->volume = 0.7f;
            s->muted = false;
        });
    if (auto* b = st->need<Button>("bind-level-up")) b->onClick([s = st.get()] { s->level = std::min(50, s->level.get() + 5); });
}

void showContactCount(State& st) {
    if (Widget* list = st.root().find("contact-list"))
        if (auto* l = st.root().find<Label>("contact-count"))
            l->setText(std::to_string(list->childCount()) + (list->childCount() == 1 ? " contact" : " contacts"));
}

void makeRemovable(const std::shared_ptr<State>& st, Widget& contact) {
    if (auto* remove = contact.find<Button>("remove"))
        remove->onClick([st, self = contact.handle()] {
            if (Widget* c = self.get()) c->removeFromParent(); // destroyed after this dispatch
            showContactCount(*st);
        });
}

void wireMarkup(const std::shared_ptr<State>& st) {
    Widget* list = st->need("contact-list");
    if (!list) return;
    for (std::size_t i = 0; i < list->childCount(); ++i) makeRemovable(st, list->child(i));
    showContactCount(*st);

    if (auto* add = st->need<Button>("add-contact"))
        add->onClick([st, l = list->handle()] {
            static constexpr std::array<std::array<const char*, 3>, 5> kPeople{{{"MH", "Margaret Hamilton", "Flight software lead"},
                                                                                 {"AT", "Alan Turing", "Logician"},
                                                                                 {"RF", "Rosalind Franklin", "Crystallographer"},
                                                                                 {"DR", "Dennis Ritchie", "Systems programmer"},
                                                                                 {"BL", "Barbara Liskov", "Language designer"}}};
            Widget* lw = l.get();
            if (!lw) return;
            // The same file the markup uses, instantiated from code.
            static const auto contact = Template::fromFile(st->baseDir / "pages" / "contact.kui");
            for (const Diagnostic& d : contact->instantiate(*lw)) std::fprintf(stderr, "contact.kui: %s\n", d.message.c_str());
            Widget& added = lw->child(lw->childCount() - 1);
            const auto& person = kPeople[static_cast<std::size_t>(st->contactsAdded++) % kPeople.size()];
            if (auto* x = added.find<Label>("initials")) x->setText(person[0]);
            if (auto* x = added.find<Label>("name")) x->setText(person[1]);
            if (auto* x = added.find<Label>("role")) x->setText(person[2]);
            makeRemovable(st, added);
            showContactCount(*st);
        });
}

void log(State& st, const std::string& text, const char* cls) {
    auto* view = st.root().find<ScrollView>("event-log");
    if (!view) return;
    Widget& lines = view->contentContainer();
    lines.add<Label>(text).addClass("log-line").addClass(cls);
    while (lines.childCount() > 80) lines.remove(lines.child(0));
    view->setScrollOffset(1e9f); // clamped to the end after layout
}

void wireEvents(const std::shared_ptr<State>& st) {
    for (const char* name : {"ev-outer", "ev-middle", "ev-inner"}) {
        Widget* box = st->need(name);
        if (!box) continue;
        const std::string label = std::string(name).substr(3);
        // At the target both handlers run (in registration order); `kind` tells them apart.
        auto handler = [st, label](ClickEvent& e, const char* kind) {
            const std::string target = e.target ? e.target->name().substr(3) : "?";
            std::string line = std::string(phaseName(e.phase)) + "   " + label;
            line += e.phase == Phase::Target ? std::string("   (") + kind + " handler)" : "   (target: " + target + ")";
            if (label == "middle" && e.phase != Phase::Capture)
                if (auto* stop = st->root().find<Toggle>("stop-middle"); stop && stop->value()) {
                    e.stopPropagation();
                    line += "   stopPropagation()";
                }
            log(*st, line, phaseName(e.phase));
        };
        box->on<ClickEvent>([handler](ClickEvent& e) { handler(e, "capture"); }, Phase::Capture);
        box->on<ClickEvent>([handler](ClickEvent& e) { handler(e, "bubble"); });
    }
    // A separator before each new click: a capture handler on the page runs first.
    if (Widget* page = st->need("page-events"))
        page->on<ClickEvent>([st](ClickEvent& e) {
            if (e.target && e.target->name().rfind("ev-", 0) == 0) log(*st, "click", "plain");
        }, Phase::Capture);
    if (auto* clear = st->need<Button>("clear-log"))
        clear->onClick([st] {
            if (auto* view = st->root().find<ScrollView>("event-log")) view->contentContainer().clear();
        });

    if (Widget* keys = st->need("key-box")) {
        auto show = [st, k = keys->handle()](const std::string& last) {
            if (auto* l = k.as<Label>()) l->setText("Typed: " + (st->typed.empty() ? std::string("(nothing)") : st->typed) + "      last key: " + last);
        };
        keys->on<KeyDownEvent>([st, show](KeyDownEvent& e) {
            if (e.key == knit::Key::Tab) return; // let Tab move focus
            if (e.key == knit::Key::Backspace && !st->typed.empty()) {
                // Remove one UTF-8 code point.
                std::size_t n = st->typed.size() - 1;
                while (n > 0 && (static_cast<unsigned char>(st->typed[n]) & 0xC0) == 0x80) --n;
                st->typed.erase(n);
            }
            show(std::string(e.modifiers.shortcut ? "Ctrl+" : "") + keyName(e.key));
        });
        keys->on<TextInputEvent>([st, show](TextInputEvent& e) {
            st->typed += e.text;
            if (st->typed.size() > 40) st->typed.erase(0, st->typed.size() - 40);
            show("\"" + e.text + "\"");
        });
    }
}

} // namespace

// ---- Gallery ------------------------------------------------------------------------------------

Gallery::Gallery(Document& doc, std::filesystem::path dir) : m_state(std::make_shared<State>(doc, std::move(dir))) {
    State& st = *m_state;
    const auto ui = Template::fromFile(st.baseDir / "gallery.kui");
    st.problems = ui->diagnostics();
    for (const Diagnostic& d : ui->instantiate(doc.root())) st.problems.push_back(d);
    for (const auto& sheet : doc.root().styleSheets())
        for (const Diagnostic& d : sheet->diagnostics()) st.problems.push_back({d.line, d.column, sheet->path().filename().string() + ": " + d.message});

    wireFrame(m_state, *this);
    wireText(m_state);
    wireButtons(m_state);
    wireToggles(m_state);
    wireTextInput(m_state);
    wireLayout(m_state);
    showStageCss(st);
    wireStyling(m_state);
    wireScrolling(m_state);
    wireImages(m_state);
    wireTrees(m_state);
    wireBinding(m_state);
    wireMarkup(m_state);
    wireEvents(m_state);
    showPage("overview");
}

Gallery::~Gallery() = default;

const std::vector<Diagnostic>& Gallery::diagnostics() const noexcept { return m_state->problems; }

bool Gallery::showPage(std::size_t index) { return index < kPages.size() && showPage(kPages[index]); }

bool Gallery::showPage(std::string_view id) {
    State& st = *m_state;
    if (std::find(kPages.begin(), kPages.end(), id) == kPages.end()) return false;
    for (std::string_view p : kPages) {
        if (Widget* page = st.root().find("page-" + std::string(p))) page->toggleClass("hidden", p != id);
        if (Widget* nav = st.root().find("nav-" + std::string(p))) nav->toggleClass("current", p == id);
    }
    st.currentPage = id;
    if (auto* view = st.root().find<ScrollView>("page-view")) view->setScrollOffset(0);
    if (id == "overview" && st.haveStats) {
        st.skipNextFrame = false;
        frameDone(st.lastStats, st.lastVertices);
    }
    return true;
}

void Gallery::setLightTheme(bool light) {
    m_state->root().toggleClass("theme-light", light);
    if (auto* t = m_state->root().find<Toggle>("light-theme"); t && t->value() != light) t->setValue(light, false);
}

void Gallery::frameDone(const UpdateStats& stats, std::size_t vertices) {
    State& st = *m_state;
    if (st.skipNextFrame) { // this frame laid out our own tile update: don't report it
        st.skipNextFrame = false;
        return;
    }
    st.lastStats = stats;
    st.lastVertices = vertices;
    st.haveStats = true;
    if (st.currentPage != "overview") return;
    Widget& root = st.root();
    if (auto* l = root.find<Label>("stat-widgets")) l->setText(std::to_string(countWidgets(root)));
    if (auto* l = root.find<Label>("stat-vertices")) l->setText(std::to_string(vertices));
    if (auto* l = root.find<Label>("stat-change"))
        l->setText(std::to_string(stats.widgetsRepainted));
    if (auto* l = root.find<Label>("stat-change-detail"))
        l->setText("repainted by the last change (" + std::to_string(stats.stylesResolved) + " restyled, " +
                   std::to_string(stats.layoutsComputed) + " laid out, " + std::to_string(stats.widgetsReused) + " reused)");
    st.skipNextFrame = true;
}

} // namespace gallery
