// The built-in theme: what the controls look like until a sheet says otherwise. It is a plain
// CSS sheet applied before every other one, so apps restyle controls by writing their own
// rules (or replace it: Document::setTheme).

#include "knit/retained/Document.hpp"
#include "knit/retained/StyleSheet.hpp"

namespace knit::retained {

namespace {

constexpr const char* kDefaultTheme = R"CSS(
Button {
    background-color: #41434a;
    color: #e6e6e6;
    padding: 5px 12px;
    border-radius: 5px;
    border-width: 1px;
    border-color: #4c4f57;
    text-align: center; vertical-align: middle;
}
Button:hover { background-color: #4b4e56; }
Button:active { background-color: #36383e; }
Button:focus { border-color: #3d6ee8; }
Button:disabled { opacity: 0.45; }

Toggle { flex-direction: row; align-items: center; column-gap: 8px; }
.knit-toggle__checkmark {
    width: 16px;
    height: 16px;
    border-radius: 4px;
    border-width: 1px;
    border-color: #5a5d66;
    background-color: #1b1c1f;
    align-items: center;
    justify-content: center;
}
.knit-toggle__check { width: 8px; height: 8px; border-radius: 2px; background-color: #ffffff; display: none; }
Toggle:hover > .knit-toggle__checkmark { border-color: #7a7e88; }
Toggle:focus > .knit-toggle__checkmark { border-color: #8fb0ff; }
Toggle:checked > .knit-toggle__checkmark { background-color: #3d6ee8; border-color: #3d6ee8; }
Toggle:checked .knit-toggle__check { display: flex; }
Toggle:disabled { opacity: 0.45; }

Slider { flex-direction: row; align-items: center; height: 20px; min-width: 60px; }
.knit-slider__track { flex-grow: 1; height: 4px; border-radius: 2px; background-color: #1b1c1f; }
.knit-slider__fill { position: absolute; left: 0; top: 0; bottom: 0; border-radius: 2px; background-color: #3d6ee8; }
.knit-slider__dragger {
    position: absolute;
    width: 14px;
    height: 14px;
    top: -5px;
    margin-left: -7px;
    border-radius: 7px;
    background-color: #d8d9dc;
}
Slider:hover .knit-slider__dragger { background-color: #ffffff; }
Slider:focus .knit-slider__dragger { border-width: 2px; border-color: #3d6ee8; }
Slider:disabled { opacity: 0.45; }

TextField {
    height: 26px;
    padding: 0 8px;
    background-color: #1b1c1f;
    color: #e6e6e6;
    border-width: 1px;
    border-color: #3a3c42;
    border-radius: 4px;
    vertical-align: middle;
}
TextField:hover { border-color: #4c4f57; }
TextField:focus { border-color: #3d6ee8; }
TextField:disabled { opacity: 0.45; }

ScrollView { min-height: 0; }
.knit-scroll-view__viewport { flex-grow: 1; flex-shrink: 1; min-height: 0; overflow: hidden; }
.knit-scroll-view__content { flex-shrink: 0; }
.knit-scroll-view__scrollbar {
    position: absolute;
    top: 2px;
    right: 2px;
    bottom: 2px;
    width: 6px;
    color: rgba(255, 255, 255, 0.22);
}
.knit-scroll-view__scrollbar:hover { color: rgba(255, 255, 255, 0.38); }
.knit-scroll-view__scrollbar:active { color: rgba(255, 255, 255, 0.5); }

SplitView { flex-grow: 1; min-width: 0; min-height: 0; }
.knit-split-view--row { column-gap: 4px; }
.knit-split-view--column { row-gap: 4px; }

TreeView { flex-grow: 1; }
.knit-tree-item__row {
    flex-direction: row; align-items: center; height: 24px; padding-right: 6px;
    border-radius: 4px; border-width: 1px; border-color: rgba(0, 0, 0, 0); /* the cursor colours it without moving the row */
}
.knit-tree-item__row:hover { background-color: rgba(255, 255, 255, 0.05); }
.knit-tree-item__indent { flex-shrink: 0; }
.knit-tree-item__arrow { width: 18px; height: 18px; flex-shrink: 0; color: #9a9ca3; }
.knit-tree-item__arrow:hover { color: #e6e6e6; }
.knit-tree-item__icon { margin-right: 6px; flex-shrink: 0; color: #b8bac0; }
.knit-tree-item__label { flex-grow: 1; flex-shrink: 1; min-width: 0; white-space: nowrap; color: #e6e6e6; }
.knit-tree-item__rename { flex-grow: 1; height: 20px; }
.knit-tree-item--selected > .knit-tree-item__row { background-color: #2f4f8f; }
TreeView:focus .knit-tree-item--current > .knit-tree-item__row { border-color: #3d6ee8; }
.knit-tree-item--drop-target > .knit-tree-item__row { background-color: rgba(61, 110, 232, 0.35); }
.knit-tree-view__drop-indicator { background-color: #3d6ee8; border-radius: 1px; }
)CSS";

} // namespace

std::shared_ptr<StyleSheet> Document::defaultTheme() {
    static const std::shared_ptr<StyleSheet> theme = StyleSheet::fromString(kDefaultTheme);
    return theme;
}

} // namespace knit::retained
