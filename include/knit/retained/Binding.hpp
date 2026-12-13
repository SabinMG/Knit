#pragma once

#include <charconv>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace knit::retained {

class PropertyBase;

namespace detail {
/// Shared by a property and its subscriptions, so either can go away first.
struct Signal {
    PropertyBase* owner = nullptr; ///< nulled when the property is destroyed
    std::uint32_t nextId = 1;
    std::vector<std::pair<std::uint32_t, std::shared_ptr<std::function<void()>>>> slots;
};
} // namespace detail

/// Keeps a change callback registered; unsubscribes when destroyed (or on unsubscribe()).
/// Safe in either order: the property may be destroyed first.
class Subscription {
public:
    Subscription() = default;
    Subscription(std::weak_ptr<detail::Signal> signal, std::uint32_t id) : m_signal(std::move(signal)), m_id(id) {}
    Subscription(Subscription&& o) noexcept : m_signal(std::move(o.m_signal)), m_id(std::exchange(o.m_id, 0)) {}
    Subscription& operator=(Subscription&& o) noexcept {
        if (this != &o) {
            unsubscribe();
            m_signal = std::move(o.m_signal);
            m_id = std::exchange(o.m_id, 0);
        }
        return *this;
    }
    Subscription(const Subscription&) = delete;
    Subscription& operator=(const Subscription&) = delete;
    ~Subscription() { unsubscribe(); }

    void unsubscribe();
    [[nodiscard]] bool active() const { return m_id != 0 && !m_signal.expired(); }

private:
    std::weak_ptr<detail::Signal> m_signal;
    std::uint32_t m_id = 0;
};

/// A value that tells subscribers when it changes: what widgets bind to. Untyped base so
/// widgets, markup and (later) Python can work with any Property<T>; every property can also
/// be read and written as text, which is how a Label shows a number or a TextField edits one.
class PropertyBase {
public:
    PropertyBase() : m_signal(std::make_shared<detail::Signal>()) { m_signal->owner = this; }
    PropertyBase(const PropertyBase&) = delete;
    PropertyBase& operator=(const PropertyBase&) = delete;
    virtual ~PropertyBase() { m_signal->owner = nullptr; }

    /// Called after every change (not when set to an equal value).
    [[nodiscard]] Subscription subscribe(std::function<void()> fn);
    [[nodiscard]] virtual std::string toString() const = 0;
    /// Parses and sets the value; false (and no change) if the text doesn't parse.
    virtual bool fromString(std::string_view text) = 0;

    [[nodiscard]] const std::weak_ptr<detail::Signal> signal() const { return m_signal; }

protected:
    void notify();

private:
    std::shared_ptr<detail::Signal> m_signal;
};

// ---- Text conversion (bool, numbers, strings) ----------------------------------------------------

/// Text for a value: "true"/"false", the shortest round-tripping number, or the string itself.
template <class T>
[[nodiscard]] std::string toText(const T& v) {
    if constexpr (std::is_same_v<T, bool>) {
        return v ? "true" : "false";
    } else if constexpr (std::is_arithmetic_v<T>) {
        char buf[64];
        const auto r = std::to_chars(buf, buf + sizeof buf, v);
        return std::string(buf, r.ptr);
    } else {
        return std::string(v);
    }
}

/// Parses text into a value. Bools accept true/false/1/0; integers also accept decimals and
/// round them ("2.6" → 3), so a Slider can drive a Property<int>.
template <class T>
[[nodiscard]] bool fromText(std::string_view s, T& out) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    if constexpr (std::is_same_v<T, bool>) {
        if (s == "true" || s == "1") { out = true; return true; }
        if (s == "false" || s == "0") { out = false; return true; }
        return false;
    } else if constexpr (std::is_arithmetic_v<T>) {
        if (!s.empty() && s.front() == '+') s.remove_prefix(1);
        if (s.empty()) return false;
        T v{};
        const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
        if (r.ec == std::errc() && r.ptr == s.data() + s.size()) {
            out = v;
            return true;
        }
        if constexpr (std::is_integral_v<T>) {
            double d = 0;
            const auto rd = std::from_chars(s.data(), s.data() + s.size(), d);
            if (rd.ec != std::errc() || rd.ptr != s.data() + s.size()) return false;
            d = d < 0 ? d - 0.5 : d + 0.5;
            if (d < static_cast<double>(std::numeric_limits<T>::min()) || d > static_cast<double>(std::numeric_limits<T>::max()))
                return false;
            out = static_cast<T>(d);
            return true;
        }
        return false;
    } else {
        out = T(s);
        return true;
    }
}

/// A typed observable value.
///     Property<float> scale{1.0f};
///     slider.bind(scale);                  // two-way: dragging sets scale, scale.set() moves the slider
///     auto sub = scale.subscribe([&] { std::printf("%g\n", scale.get()); });
template <class T>
class Property final : public PropertyBase {
public:
    Property() = default;
    explicit Property(T value) : m_value(std::move(value)) {}

    [[nodiscard]] const T& get() const noexcept { return m_value; }
    /// Sets the value and notifies subscribers if it changed.
    void set(T value) {
        if (value == m_value) return;
        m_value = std::move(value);
        notify();
    }
    Property& operator=(T value) {
        set(std::move(value));
        return *this;
    }

    [[nodiscard]] std::string toString() const override { return toText(m_value); }
    bool fromString(std::string_view text) override {
        T v{};
        if (!fromText(text, v)) return false;
        set(std::move(v));
        return true;
    }

private:
    T m_value{};
};

/// Reads a property as T: typed when it is a Property<T>, otherwise through its text.
template <class T>
[[nodiscard]] bool readProperty(const PropertyBase& p, T& out) {
    if (const auto* typed = dynamic_cast<const Property<T>*>(&p)) {
        out = typed->get();
        return true;
    }
    return fromText(p.toString(), out);
}

/// Writes v to a property: typed when it is a Property<T>, otherwise through text.
template <class T>
bool writeProperty(PropertyBase& p, const T& v) {
    if (auto* typed = dynamic_cast<Property<T>*>(&p)) {
        typed->set(v);
        return true;
    }
    return p.fromString(toText(v));
}

/// Named properties (and nested models) that markup binds to by path:
///     Model model;
///     model.add<std::string>("name", "Player");
///     model.child("transform").add<float>("scale", 1.0f);
///     ui->instantiate(root);            // <Slider bind="transform.scale" />
///     root.bindTree(model);
class Model {
public:
    /// Adds (or returns the existing) property `name`. Throws std::logic_error if a property
    /// with that name exists with another type.
    template <class T>
    Property<T>& add(std::string name, T initial = {}) {
        if (auto it = m_properties.find(name); it != m_properties.end()) {
            if (auto* typed = dynamic_cast<Property<T>*>(it->second.get())) return *typed;
            throwTypeMismatch(name);
        }
        auto p = std::make_unique<Property<T>>(std::move(initial));
        Property<T>& ref = *p;
        m_properties.emplace(std::move(name), std::move(p));
        return ref;
    }
    /// The nested model `name` (created if missing).
    Model& child(const std::string& name);
    /// The property at a dotted path ("transform.scale"), or nullptr.
    [[nodiscard]] PropertyBase* find(std::string_view path) const;
    template <class T>
    [[nodiscard]] Property<T>* find(std::string_view path) const {
        return dynamic_cast<Property<T>*>(find(path));
    }

private:
    [[noreturn]] static void throwTypeMismatch(const std::string& name);

    std::map<std::string, std::unique_ptr<PropertyBase>, std::less<>> m_properties;
    std::map<std::string, std::unique_ptr<Model>, std::less<>> m_children;
};

} // namespace knit::retained
