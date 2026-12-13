// RayEngine - the decals a game placed while playing (decals D5, ray::Decals::Place): how long each
// has left, how faded it is, and the most there may be (the oldest go first). Only the bookkeeping:
// GameRuntime makes and removes the objects.

#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace ray
{
    class PlacedDecals
    {
    public:
        static constexpr int kDefaultMost = 256;
        static constexpr int kMostAllowed = 4096;

        // The most placed decals at once (1 to kMostAllowed). Returns the oldest ones now over it, to remove.
        std::vector<uint64_t> SetMost(int most);
        int Most() const { return m_most; }

        // One more: `seconds` it lasts (0 or less: until removed), the last `fadeSeconds` of them
        // fading out. Returns the oldest ones now over the most, to remove.
        std::vector<uint64_t> Add(uint64_t object, float seconds, float fadeSeconds);

        struct Fade
        {
            uint64_t object = 0;
            float share = 1.f;   // of its Opacity: 1 until the fade starts, 0 at its end
        };
        // `seconds` later: `fades` gets each decal whose share changed (it is fading), `ended` the
        // ones whose time is up (forgotten here: remove them). Ones `alive` says are gone (the game
        // destroyed them, or a scene load did) are forgotten first.
        void Tick(float seconds, const std::function<bool(uint64_t)>& alive, std::vector<Fade>& fades, std::vector<uint64_t>& ended);

        void Clear() { m_placed.clear(); }
        size_t Count() const { return m_placed.size(); }

    private:
        struct Placed
        {
            uint64_t object = 0;
            float age = 0.f;
            float seconds = 0.f;
            float fade = 0.f;
        };
        std::vector<uint64_t> TrimToMost();
        std::vector<Placed> m_placed;   // oldest first
        int m_most = kDefaultMost;
    };
}
