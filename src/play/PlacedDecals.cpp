// RayEngine - the decals a game placed while playing (PlacedDecals.h).

#include "play/PlacedDecals.h"

#include <algorithm>
#include <cmath>

namespace ray
{
    std::vector<uint64_t> PlacedDecals::TrimToMost()
    {
        std::vector<uint64_t> gone;
        while (m_placed.size() > size_t(m_most))
        {
            gone.push_back(m_placed.front().object);
            m_placed.erase(m_placed.begin());
        }
        return gone;
    }

    std::vector<uint64_t> PlacedDecals::SetMost(int most)
    {
        m_most = std::clamp(most, 1, kMostAllowed);
        return TrimToMost();
    }

    std::vector<uint64_t> PlacedDecals::Add(uint64_t object, float seconds, float fadeSeconds)
    {
        Placed placed;
        placed.object = object;
        placed.seconds = std::isfinite(seconds) && seconds > 0.f ? seconds : 0.f;
        placed.fade = std::isfinite(fadeSeconds) ? std::clamp(fadeSeconds, 0.f, placed.seconds) : 0.f;
        m_placed.push_back(placed);
        return TrimToMost();
    }

    void PlacedDecals::Tick(float seconds, const std::function<bool(uint64_t)>& alive, std::vector<Fade>& fades, std::vector<uint64_t>& ended)
    {
        std::vector<Placed> kept;
        kept.reserve(m_placed.size());
        for (Placed& placed : m_placed)
        {
            if (alive && !alive(placed.object))
                continue;
            if (placed.seconds > 0.f)
            {
                placed.age += std::max(seconds, 0.f);
                if (placed.age >= placed.seconds)
                {
                    ended.push_back(placed.object);
                    continue;
                }
                const float left = placed.seconds - placed.age;
                if (left < placed.fade)
                    fades.push_back({ placed.object, left / placed.fade });
            }
            kept.push_back(placed);
        }
        m_placed = std::move(kept);
    }
}
