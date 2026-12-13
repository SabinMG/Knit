#include "knit/retained/Binding.hpp"

#include <algorithm>
#include <stdexcept>

namespace knit::retained {

void Subscription::unsubscribe() {
    if (m_id == 0) return;
    if (auto s = m_signal.lock())
        std::erase_if(s->slots, [id = m_id](const auto& slot) { return slot.first == id; });
    m_id = 0;
    m_signal.reset();
}

Subscription PropertyBase::subscribe(std::function<void()> fn) {
    const std::uint32_t id = m_signal->nextId++;
    m_signal->slots.emplace_back(id, std::make_shared<std::function<void()>>(std::move(fn)));
    return Subscription(m_signal, id);
}

void PropertyBase::notify() {
    // Copy first: callbacks may subscribe, unsubscribe or destroy this property.
    const auto signal = m_signal;
    const auto slots = signal->slots;
    for (const auto& [id, fn] : slots) {
        const bool stillSubscribed =
            std::any_of(signal->slots.begin(), signal->slots.end(), [id = id](const auto& s) { return s.first == id; });
        if (stillSubscribed) (*fn)();
        if (!signal->owner) return; // destroyed by a callback
    }
}

Model& Model::child(const std::string& name) {
    auto& slot = m_children[name];
    if (!slot) slot = std::make_unique<Model>();
    return *slot;
}

PropertyBase* Model::find(std::string_view path) const {
    const Model* m = this;
    for (;;) {
        const auto dot = path.find('.');
        if (dot == std::string_view::npos) {
            const auto it = m->m_properties.find(path);
            return it == m->m_properties.end() ? nullptr : it->second.get();
        }
        const auto it = m->m_children.find(path.substr(0, dot));
        if (it == m->m_children.end()) return nullptr;
        m = it->second.get();
        path.remove_prefix(dot + 1);
    }
}

void Model::throwTypeMismatch(const std::string& name) {
    throw std::logic_error("Model: property '" + name + "' already exists with another type");
}

} // namespace knit::retained
