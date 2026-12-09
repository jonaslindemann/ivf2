#pragma once

/**
 * @file snapshots.h
 * @brief Stored values of controlled targets: recalled at once or blended, and morphed.
 */

#include <ivfmidi/control.h>

#include <string>
#include <vector>

namespace ivfmidi {

/**
 * @struct SnapshotValue
 * @brief The value of one target component: a property of a target or a named parameter.
 */
struct SnapshotValue {
    TargetKind kind{TargetKind::Property}; ///< Property or Param.
    std::string target;                    ///< Property: the target id, e.g. "effect:Bloom".
    std::string name;                      ///< Property or parameter name.
    int component{-1};                     ///< Vector component, or -1.
    float value{0.0f};

    /** @brief Whether both are values of the same target component. */
    [[nodiscard]] bool sameSlot(const SnapshotValue &other) const
    {
        return kind == other.kind && target == other.target && name == other.name && component == other.component;
    }
};

/**
 * @struct Snapshot
 * @brief Named values of several targets (see ControlMap::storeSnapshot()).
 */
struct Snapshot {
    std::string name;
    std::vector<SnapshotValue> values;

    /** @brief The stored value of a target component, if the snapshot has one. */
    [[nodiscard]] const SnapshotValue *find(const SnapshotValue &slot) const
    {
        for (const SnapshotValue &v : values)
            if (v.sameSlot(slot))
                return &v;
        return nullptr;
    }
};

/** @brief Prefix of the actions that recall a snapshot: "snapshot:<name>". */
inline constexpr const char *kSnapshotActionPrefix = "snapshot:";

/**
 * @brief Prefix of the parameters that morph between two snapshots: "morph:<a>/<b>"; a value
 *        of 0 gives snapshot a, 1 gives b.
 */
inline constexpr const char *kMorphParamPrefix = "morph:";

/** @brief The parameter name of a morph between @p a and @p b ("morph:a/b"). */
[[nodiscard]] std::string morphParamName(const std::string &a, const std::string &b);

/** @brief The two snapshots of a morph parameter; false if @p name is not one. */
[[nodiscard]] bool parseMorphParam(const std::string &name, std::string &a, std::string &b);

/**
 * @brief Values between two snapshots: those both have are interpolated, the others are
 *        taken from the one that has them.
 * @param t 0 gives @p a, 1 gives @p b.
 */
[[nodiscard]] std::vector<SnapshotValue> blendSnapshots(const Snapshot &a, const Snapshot &b, float t);

} // namespace ivfmidi
