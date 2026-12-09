#include <ivfmidi/snapshots.h>

#include <cstring>

namespace ivfmidi {

std::string morphParamName(const std::string &a, const std::string &b)
{
    return std::string(kMorphParamPrefix) + a + "/" + b;
}

bool parseMorphParam(const std::string &name, std::string &a, std::string &b)
{
    const size_t prefix = std::strlen(kMorphParamPrefix);
    if (name.compare(0, prefix, kMorphParamPrefix) != 0)
        return false;
    const size_t slash = name.find('/', prefix);
    if (slash == std::string::npos || slash == prefix || slash + 1 >= name.size())
        return false;
    a = name.substr(prefix, slash - prefix);
    b = name.substr(slash + 1);
    return true;
}

std::vector<SnapshotValue> blendSnapshots(const Snapshot &a, const Snapshot &b, float t)
{
    std::vector<SnapshotValue> result;
    result.reserve(a.values.size() + b.values.size());
    for (const SnapshotValue &va : a.values)
    {
        SnapshotValue v = va;
        if (const SnapshotValue *vb = b.find(va))
            v.value = va.value + (vb->value - va.value) * t;
        result.push_back(std::move(v));
    }
    for (const SnapshotValue &vb : b.values)
        if (!a.find(vb))
            result.push_back(vb);
    return result;
}

} // namespace ivfmidi
