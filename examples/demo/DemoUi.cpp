// The demo's behaviour. Structure comes from demo.kui (which imports vector-row.kui and
// lane.kui), the look from demo.css. The Object card is bound to a Model (bind="object.name"
// etc. in the markup); this file reacts to the model and wires the buttons.

#include "DemoUi.hpp"

#include <cstdio>
#include <memory>
#include <string>

namespace demo {

using namespace knit::retained;

namespace {

std::string format(float v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f", static_cast<double>(v));
    return buf;
}

/// What the callbacks share (they capture it by shared_ptr). It refers to widgets by handle,
/// since they may be deleted, and owns none of them, so there is no ownership cycle.
struct State {
    Model model;
    // The selected object, as the inspector shows it.
    Property<std::string>& name = model.child("object").add<std::string>("name");
    Property<bool>& visible = model.child("object").add<bool>("visible", true);
    Property<float>& scale = model.child("object").add<float>("scale", 1.0f);
    std::vector<Subscription> subscriptions; // capture `this`: they live exactly as long

    WidgetHandle items, selected, subtitle, scaleValue;
    std::vector<WidgetHandle> scaleFields;
    int primaryClicks = 0;
    int created = 0;

    State() {
        // Model → scene. Edits in the bound controls arrive here; so do changes made in code.
        subscriptions.push_back(name.subscribe([this] {
            if (auto* item = selected.as<Label>()) item->setText(name.get());
        }));
        subscriptions.push_back(visible.subscribe([this] {
            if (Widget* item = selected.get()) item->toggleClass("hidden-item", !visible.get());
        }));
        subscriptions.push_back(scale.subscribe([this] { showScale(); }));
    }

    void showScale() {
        if (auto* l = scaleValue.as<Label>()) l->setText(format(scale.get()));
        for (const WidgetHandle& f : scaleFields)
            if (auto* l = f.as<Label>()) l->setText(format(scale.get()));
    }

    void select(Widget* item) {
        if (Widget* old = selected.get()) old->removeClass("selected");
        selected = item ? item->handle() : WidgetHandle{};
        if (!item) return;
        item->addClass("selected");
        // Loading the selection into the model updates every bound control.
        name = static_cast<Label*>(item)->text();
        visible = !item->hasClass("hidden-item");
        if (auto* list = items.as<ScrollView>()) list->scrollIntoView(*item);
    }
};

void makeSelectable(const std::shared_ptr<State>& st, Widget& item) {
    item.on<ClickEvent>([st, self = item.handle()](ClickEvent&) { st->select(self.get()); });
}

} // namespace

std::vector<Diagnostic> build(Document& doc, const std::filesystem::path& markup) {
    auto ui = Template::fromFile(markup);
    std::vector<Diagnostic> problems = ui->diagnostics();
    const auto cloneProblems = ui->instantiate(doc.root());
    problems.insert(problems.end(), cloneProblems.begin(), cloneProblems.end());

    Widget& root = doc.root();
    auto st = std::make_shared<State>();
    auto handleOf = [&](const char* selector) {
        Widget* e = root.queryFirst(selector);
        if (!e) problems.push_back({0, 0, std::string("demo.kui has no ") + selector});
        return e ? e->handle() : WidgetHandle{};
    };
    st->items = handleOf("#items");
    st->subtitle = handleOf("#subtitle");
    st->scaleValue = handleOf("#scale-value");
    for (Widget* e : root.query("#scale-row #x, #scale-row #y, #scale-row #z")) st->scaleFields.push_back(e->handle());

    for (const std::string& p : root.bindTree(st->model)) problems.push_back({0, 0, p});
    st->showScale();

    // Sidebar: every .item selects itself on click.
    for (Widget* item : root.query("#items .item")) makeSelectable(st, *item);

    if (auto* add = root.queryFirst<Button>("#add"))
        add->onClick([st] {
            auto* items = st->items.as<ScrollView>();
            if (!items) return;
            // Created in code next to the markup-made items: both ways mix freely.
            auto& item = items->contentContainer().add<Label>("Object " + std::to_string(++st->created)).addClass("item");
            makeSelectable(st, item);
            st->select(&item);
        });
    if (auto* del = root.queryFirst<Button>("#delete"))
        del->onClick([st] {
            Widget* item = st->selected.get();
            if (!item) return;
            Widget* list = item->parent();
            const std::size_t i = list->indexOf(*item);
            item->removeFromParent(); // safe inside a callback: destroyed after dispatch
            Widget* next = i < list->childCount() ? &list->child(i) : (i > 0 ? &list->child(i - 1) : nullptr);
            st->select(next);
        });
    if (auto* primary = root.queryFirst<Button>("#primary"))
        primary->onClick([st] {
            if (auto* l = st->subtitle.as<Label>()) l->setText("Primary clicked " + std::to_string(++st->primaryClicks) + "×");
        });

    st->select(root.queryFirst("#items .item.selected"));
    return problems;
}

} // namespace demo
