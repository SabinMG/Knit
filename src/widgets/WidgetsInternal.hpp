#pragma once
// Helpers shared by the built-in widgets (not installed).

#include "knit/retained/Events.hpp"
#include "knit/retained/Widget.hpp"

namespace knit::retained::detail {

/// Enter or Space pressed while `self` is the event's target: activates buttons and toggles.
inline bool isActivationKey(const Event& e, const Widget& self) {
    if (e.type != EventType::KeyDown || e.target != &self) return false;
    const auto& k = static_cast<const KeyDownEvent&>(e);
    return !k.repeat && (k.key == Key::Enter || k.key == Key::Space);
}

} // namespace knit::retained::detail
