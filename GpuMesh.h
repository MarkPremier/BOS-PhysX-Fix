#pragma once
#include <algorithm>
#include <map>
#include <vector>
#include "NxPhysics.h"

// 2.8.4 GPU fluids ignore triangles that are very large (a 10,000-unit quad let
// particles through, a 100-unit one did not), so meshes for the GPU are split
// until no edge is longer than this. Shared midpoints keep the mesh watertight.
inline constexpr float GpuMaxEdge = 64;

inline void Tessellate(std::vector<NxVec3>& points, std::vector<NxU32>& indices, float maxEdge) {
    std::map<std::pair<NxU32, NxU32>, NxU32> midpoints;
    auto midpoint = [&](NxU32 a, NxU32 b) {
        const auto key = std::make_pair(std::min(a, b), std::max(a, b));
        auto found = midpoints.find(key);
        if (found != midpoints.end()) return found->second;
        points.push_back((points[a] + points[b]) * 0.5f);
        const NxU32 index = static_cast<NxU32>(points.size() - 1);
        midpoints.emplace(key, index);
        return index;
    };
    const float limit = maxEdge * maxEdge;
    std::vector<NxU32> done;
    std::vector<NxU32> work(indices);
    done.reserve(indices.size());
    while (!work.empty()) {
        const NxU32 c = work.back(); work.pop_back();
        const NxU32 b = work.back(); work.pop_back();
        const NxU32 a = work.back(); work.pop_back();
        const float ab = (points[a] - points[b]).magnitudeSquared();
        const float bc = (points[b] - points[c]).magnitudeSquared();
        const float ca = (points[c] - points[a]).magnitudeSquared();
        const float longest = std::max(ab, std::max(bc, ca));
        if (longest <= limit || done.size() > (1u << 24)) {
            done.insert(done.end(), {a, b, c});
            continue;
        }
        // Split the longest edge; both halves keep the original winding.
        if (longest == ab) {
            const NxU32 m = midpoint(a, b);
            work.insert(work.end(), {a, m, c, m, b, c});
        } else if (longest == bc) {
            const NxU32 m = midpoint(b, c);
            work.insert(work.end(), {a, b, m, a, m, c});
        } else {
            const NxU32 m = midpoint(c, a);
            work.insert(work.end(), {a, b, m, m, b, c});
        }
    }
    indices.swap(done);
}
