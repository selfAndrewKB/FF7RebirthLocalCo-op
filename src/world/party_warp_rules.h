#pragma once

// A player's ask to bring their character back beside player 1's (world/nav_strand.h, from L3 clicked twice):
// the double click, the "already beside" refusal and the spots tried, as pure rules. The move itself, and every other
// refusal (a menu or a scene, a ride, a battle, a field action), is world/party_warp.h's.
// Host-tested (tests/party_warp_rules_test.cpp).

#include <array>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace lss::world::party_warp_rules {

/// Two presses within this many milliseconds are one double click (the game has no pad double-click rule of its own).
inline constexpr std::uint64_t kDoubleClickMs = 400;

struct DoubleClick
{
    std::uint64_t lastPress = 0;  // the first press of a pair (0: none waiting)

    /// A press at `now` (milliseconds): true on the second press within kDoubleClickMs of the first; the pair is then
    /// spent. A press later than that starts a new pair.
    constexpr bool Press(std::uint64_t now) noexcept
    {
        if (lastPress != 0 && now - lastPress <= kDoubleClickMs)
        {
            lastPress = 0;
            return true;
        }
        lastPress = now;
        return false;
    }
};

// Beside, in the ground plane. A member on foot is brought 1.5 m from player 1's character, so twice that is beside.
// A ridden chocobo is brought back by the game's follow warp, which lands it on its follow spot 4 to 8 m from the
// leader as the ground allows, so its "beside" is wider: a second double click after a warp moves nothing.
inline constexpr float kNearCm        = 300.0f;
inline constexpr float kChocoboNearCm = 1000.0f;
inline constexpr float kLevelCm       = 150.0f;  // and in height: a floor above or below is not beside

/// The character already stands beside player 1's (within `nearCm` in the plane): a double click there moves nothing.
constexpr bool Beside(float flatCm, float heightCm, float nearCm = kNearCm) noexcept
{
    return flatCm < nearCm && heightCm < kLevelCm && heightCm > -kLevelCm;
}

inline constexpr std::size_t kTries = 4;

/// The flat directions (radians) from player 1's character to try for a navmesh point, in order: behind it, to its
/// left, to its right, in front. `yawRadians` is its facing (0 along +X, a quarter turn along +Y).
constexpr std::array<float, kTries> Spots(float yawRadians) noexcept
{
    constexpr float kHalfTurn = std::numbers::pi_v<float>;
    return {yawRadians + kHalfTurn, yawRadians - kHalfTurn / 2.0f, yawRadians + kHalfTurn / 2.0f, yawRadians};
}

/// The try's name for the log line.
constexpr const wchar_t* SpotName(std::size_t used) noexcept
{
    constexpr const wchar_t* kNames[kTries] = {L"behind it", L"to its left", L"to its right", L"in front of it"};
    return used < kTries ? kNames[used] : L"nowhere";
}

}  // namespace lss::world::party_warp_rules
