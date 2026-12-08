#include <ivfmidi/targets.h>

#include <ivf/property_inspectable.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <type_traits>
#include <variant>

namespace ivfmidi {

using ivf::Property;
using ivf::PropertyEditor;
using ivf::PropertyInspectable;

namespace {

// Components a property offers to MIDI: 1 for scalars and bools, 3 or 4 for vectors, 0 otherwise.
int componentCount(const Property &prop)
{
    if (std::holds_alternative<float *>(prop.value) || std::holds_alternative<double *>(prop.value) ||
        std::holds_alternative<int *>(prop.value) || std::holds_alternative<glm::uint *>(prop.value) ||
        std::holds_alternative<bool *>(prop.value))
        return 1;
    if (std::holds_alternative<glm::vec3 *>(prop.value) || std::holds_alternative<glm::uvec3 *>(prop.value))
        return 3;
    if (std::holds_alternative<glm::vec4 *>(prop.value) || std::holds_alternative<glm::uvec4 *>(prop.value))
        return 4;
    return 0;
}

ValueKind kindOf(const Property &prop)
{
    if (std::holds_alternative<bool *>(prop.value))
        return ValueKind::Bool;
    if (std::holds_alternative<int *>(prop.value) || std::holds_alternative<glm::uint *>(prop.value) ||
        std::holds_alternative<glm::uvec3 *>(prop.value) || std::holds_alternative<glm::uvec4 *>(prop.value))
        return ValueKind::Int;
    return ValueKind::Float;
}

const Property *findProperty(PropertyInspectable &object, const std::string &name)
{
    for (const Property &prop : object.properties())
        if (prop.name == name)
            return &prop;
    return nullptr;
}

bool validComponent(const Property &prop, int component)
{
    const int count = componentCount(prop);
    if (count == 1)
        return component < 0;
    return component >= 0 && component < count;
}

unsigned int toUint(float value)
{
    return static_cast<unsigned int>(std::lround(std::max(0.0f, value)));
}

} // namespace

std::optional<Slot> Target::slot(const std::string &name, int component) const
{
    for (Slot &s : slots())
        if (s.name == name && s.component == component)
            return s;
    return std::nullopt;
}

// ---------------------------------------------------------------------------------------------
// PropertyTarget
// ---------------------------------------------------------------------------------------------

PropertyTarget::PropertyTarget(std::weak_ptr<PropertyInspectable> object) : m_weak(std::move(object)), m_owned(true)
{}

PropertyTarget::PropertyTarget(PropertyInspectable *object) : m_raw(object)
{}

std::shared_ptr<PropertyTarget> PropertyTarget::create(const std::shared_ptr<PropertyInspectable> &object)
{
    return std::make_shared<PropertyTarget>(std::weak_ptr<PropertyInspectable>(object));
}

std::shared_ptr<PropertyTarget> PropertyTarget::create(PropertyInspectable *object)
{
    return std::make_shared<PropertyTarget>(object);
}

PropertyInspectable *PropertyTarget::object() const
{
    if (!m_owned)
        return m_raw;
    // Only used on the main thread while the caller holds no other reference; the object
    // cannot go away during a single call, since destruction happens on the same thread.
    if (auto locked = m_weak.lock())
        return locked.get();
    return nullptr;
}

bool PropertyTarget::valid() const
{
    return object() != nullptr;
}

std::vector<Slot> PropertyTarget::slots() const
{
    std::vector<Slot> result;
    PropertyInspectable *obj = object();
    if (!obj)
        return result;
    for (const Property &prop : obj->properties())
    {
        const int count = componentCount(prop);
        if (count == 0 || prop.readOnly)
            continue;
        const ValueKind kind = kindOf(prop);
        const float min = kind == ValueKind::Bool ? 0.0f : (prop.hasRange ? static_cast<float>(prop.minValue) : 0.0f);
        const float max = kind == ValueKind::Bool ? 1.0f : (prop.hasRange ? static_cast<float>(prop.maxValue) : 1.0f);
        for (int c = 0; c < count; ++c)
        {
            Slot s;
            s.name = prop.name;
            s.component = count == 1 ? -1 : c;
            s.label = count == 1 ? prop.name : prop.name + " [" + PropertyEditor::componentName(prop, c) + "]";
            s.category = prop.category;
            s.min = min;
            s.max = max;
            s.kind = kind;
            result.push_back(std::move(s));
        }
    }
    return result;
}

std::optional<float> PropertyTarget::read(const std::string &name, int component) const
{
    PropertyInspectable *obj = object();
    if (!obj)
        return std::nullopt;
    const Property *prop = findProperty(*obj, name);
    if (!prop || !validComponent(*prop, component))
        return std::nullopt;

    const int c = std::max(component, 0);
    if (auto p = std::get_if<float *>(&prop->value))
        return **p;
    if (auto p = std::get_if<double *>(&prop->value))
        return static_cast<float>(**p);
    if (auto p = std::get_if<int *>(&prop->value))
        return static_cast<float>(**p);
    if (auto p = std::get_if<glm::uint *>(&prop->value))
        return static_cast<float>(**p);
    if (auto p = std::get_if<bool *>(&prop->value))
        return **p ? 1.0f : 0.0f;
    if (auto p = std::get_if<glm::vec3 *>(&prop->value))
        return (**p)[c];
    if (auto p = std::get_if<glm::vec4 *>(&prop->value))
        return (**p)[c];
    if (auto p = std::get_if<glm::uvec3 *>(&prop->value))
        return static_cast<float>((**p)[c]);
    if (auto p = std::get_if<glm::uvec4 *>(&prop->value))
        return static_cast<float>((**p)[c]);
    return std::nullopt;
}

bool PropertyTarget::write(const std::string &name, int component, float value)
{
    PropertyInspectable *obj = object();
    if (!obj)
        return false;
    const Property *prop = findProperty(*obj, name);
    if (!prop || prop->readOnly || !validComponent(*prop, component))
        return false;

    const int c = std::max(component, 0);
    const bool written = std::visit(
        [&](auto *p) {
            using T = std::remove_pointer_t<decltype(p)>;
            if constexpr (std::is_same_v<T, std::string>)
            {
                return false;
            }
            else
            {
                if constexpr (std::is_same_v<T, float>)
                    *p = value;
                else if constexpr (std::is_same_v<T, double>)
                    *p = static_cast<double>(value);
                else if constexpr (std::is_same_v<T, int>)
                    *p = static_cast<int>(std::lround(value));
                else if constexpr (std::is_same_v<T, glm::uint>)
                    *p = toUint(value);
                else if constexpr (std::is_same_v<T, bool>)
                    *p = value >= 0.5f;
                else if constexpr (std::is_same_v<T, glm::vec3> || std::is_same_v<T, glm::vec4>)
                    (*p)[c] = value;
                else
                    (*p)[c] = toUint(value); // uvec3, uvec4
                return true;
            }
        },
        prop->value);
    if (!written)
        return false;

    obj->notifyPropertyChanged(name);
    return true;
}

// ---------------------------------------------------------------------------------------------
// ParameterSet
// ---------------------------------------------------------------------------------------------

float &ParameterSet::add(const std::string &name, float min, float max, float initial)
{
    auto [it, inserted] = m_params.try_emplace(name);
    Param &param = it->second;
    param.min = min;
    param.max = max;
    if (inserted)
        param.value = initial;
    return param.value;
}

bool ParameterSet::has(const std::string &name) const
{
    return m_params.count(name) != 0;
}

float ParameterSet::value(const std::string &name, float fallback) const
{
    auto it = m_params.find(name);
    return it != m_params.end() ? it->second.value : fallback;
}

void ParameterSet::remove(const std::string &name)
{
    m_params.erase(name);
}

std::vector<Slot> ParameterSet::slots() const
{
    std::vector<Slot> result;
    result.reserve(m_params.size());
    for (const auto &[name, param] : m_params)
    {
        Slot s;
        s.name = name;
        s.label = name;
        s.category = "Parameters";
        s.min = param.min;
        s.max = param.max;
        result.push_back(std::move(s));
    }
    return result;
}

std::optional<float> ParameterSet::read(const std::string &name, int component) const
{
    auto it = m_params.find(name);
    if (it == m_params.end() || component >= 0)
        return std::nullopt;
    return it->second.value;
}

bool ParameterSet::write(const std::string &name, int component, float value)
{
    auto it = m_params.find(name);
    if (it == m_params.end() || component >= 0)
        return false;
    it->second.value = value;
    return true;
}

} // namespace ivfmidi
