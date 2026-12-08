#pragma once

/**
 * @file targets.h
 * @brief Things a MIDI control can drive: properties of an ivf::PropertyInspectable or named parameters.
 */

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ivf {
class PropertyInspectable;
}

namespace ivfmidi {

/** @brief The type of value a slot holds, which decides rounding and smoothing. */
enum class ValueKind {
    Float, ///< Smoothed and written as is.
    Int,   ///< Rounded (smoothing still passes through the steps in between).
    Bool   ///< On at or above the middle of the range; never smoothed.
};

/**
 * @struct Slot
 * @brief One controllable value of a target: a scalar property or one component of a vector.
 */
struct Slot {
    std::string name;     ///< Property or parameter name.
    int component{-1};    ///< Vector component 0-3, or -1 for scalars.
    std::string label;    ///< For the panel, e.g. "Color [g]".
    std::string category; ///< Property category, for grouping in the panel.
    float min{0.0f};      ///< Default range of a binding to this slot.
    float max{1.0f};
    ValueKind kind{ValueKind::Float};
};

/**
 * @class Target
 * @brief Something with named values that controls can read and write.
 */
class Target {
public:
    virtual ~Target() = default;

    /** @brief false when the object behind the target is gone (a node that was destroyed). */
    [[nodiscard]] virtual bool valid() const
    {
        return true;
    }

    /** @brief All values that can be controlled. */
    [[nodiscard]] virtual std::vector<Slot> slots() const = 0;

    /** @brief The slot @p name / @p component, if it exists. */
    [[nodiscard]] virtual std::optional<Slot> slot(const std::string &name, int component) const;

    /** @brief The current value, or nothing if the slot does not exist. */
    [[nodiscard]] virtual std::optional<float> read(const std::string &name, int component) const = 0;

    /** @brief Set a value; ints are rounded and bools compared with the middle of the slot's range. */
    virtual bool write(const std::string &name, int component, float value) = 0;
};

using TargetPtr = std::shared_ptr<Target>;

/**
 * @class PropertyTarget
 * @brief The properties of an ivf::PropertyInspectable (nodes, effects, deformers, timeline scenes).
 *
 * Numeric and boolean properties are slots; vector properties give one slot per component.
 * String and read-only properties are skipped. A property's range (if it has one) is the
 * default range of bindings; without one it is [0, 1]. Writes call notifyPropertyChanged().
 */
class PropertyTarget : public Target {
public:
    /** @brief A target that follows the object's lifetime: invalid once it is destroyed. */
    explicit PropertyTarget(std::weak_ptr<ivf::PropertyInspectable> object);

    /** @brief A target for an object that is not owned by a shared pointer; it must outlive the target. */
    explicit PropertyTarget(ivf::PropertyInspectable *object);

    [[nodiscard]] static std::shared_ptr<PropertyTarget> create(const std::shared_ptr<ivf::PropertyInspectable> &object);
    [[nodiscard]] static std::shared_ptr<PropertyTarget> create(ivf::PropertyInspectable *object);

    [[nodiscard]] bool valid() const override;
    [[nodiscard]] std::vector<Slot> slots() const override;
    [[nodiscard]] std::optional<float> read(const std::string &name, int component) const override;
    bool write(const std::string &name, int component, float value) override;

private:
    [[nodiscard]] ivf::PropertyInspectable *object() const;

    std::weak_ptr<ivf::PropertyInspectable> m_weak;
    ivf::PropertyInspectable *m_raw{nullptr};
    bool m_owned{false}; ///< true: m_weak is used.
};

/**
 * @class ParameterSet
 * @brief Named float parameters for applications without a PropertyInspectable.
 *
 * Values live in the set; the references add() returns stay valid as long as the set exists.
 */
class ParameterSet : public Target {
public:
    /**
     * @brief Add a parameter (or update the range of an existing one) and return its value.
     * @param initial Initial value; ignored if the parameter exists.
     */
    float &add(const std::string &name, float min = 0.0f, float max = 1.0f, float initial = 0.0f);

    [[nodiscard]] bool has(const std::string &name) const;
    [[nodiscard]] float value(const std::string &name, float fallback = 0.0f) const;
    void remove(const std::string &name);

    [[nodiscard]] std::vector<Slot> slots() const override;
    [[nodiscard]] std::optional<float> read(const std::string &name, int component) const override;
    bool write(const std::string &name, int component, float value) override;

private:
    struct Param {
        float value{0.0f};
        float min{0.0f};
        float max{1.0f};
    };
    std::map<std::string, Param> m_params; // node-based: references stay valid
};

} // namespace ivfmidi
