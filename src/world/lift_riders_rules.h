#pragma once

// Which seat's member a lift ride carries with player 1 (world/lift_riders.h applies it), as a pure rule. A member is
// carried when it stands on player 1's floor (the same movement base, the game's own test for the ride's safe list)
// and near player 1's character: the ride carries each rider at its place relative to the lift's socket, so a member
// on the same floor component but away from the lift (a large shared floor) must not be taken. A member in the air
// (no base on that frame), or player 1's character in the air, is named as such.
// Host-tested (tests/lift_riders_rules_test.cpp).

#include <cstdint>

namespace lss::world::lift_riders_rules {

inline constexpr float kNearCm  = 1000.0f;  // in the ground plane: wider than any lift's floor
inline constexpr float kLevelCm = 300.0f;   // and in height

enum class Verdict
{
    Carried,
    LeaderInAir,  // player 1's character has no movement base
    InAir,        // the member has none
    OtherFloor,   // a base, not player 1's
    TooFar,       // player 1's floor, but away from player 1's character
    NoTag,        // no first tag to name it by
};

/// The verdict for a member standing on `base`, `flatCm` and `heightCm` from player 1's character on `floor`, its first
/// tag `tag`.
constexpr Verdict Judge(const void* floor, const void* base, float flatCm, float heightCm, std::uint64_t tag) noexcept
{
    return floor == nullptr                                                           ? Verdict::LeaderInAir
           : base == nullptr                                                          ? Verdict::InAir
           : base != floor                                                            ? Verdict::OtherFloor
           : !(flatCm < kNearCm && heightCm < kLevelCm && heightCm > -kLevelCm)       ? Verdict::TooFar
           : tag == 0                                                                 ? Verdict::NoTag
                                                                                      : Verdict::Carried;
}

/// Why a member is not carried, for the log line; null when it is.
constexpr const wchar_t* Why(Verdict verdict) noexcept
{
    switch (verdict)
    {
        case Verdict::Carried:
            return nullptr;
        case Verdict::LeaderInAir:
            return L"player 1's character stands on nothing at the ride's start (in the air?)";
        case Verdict::InAir:
            return L"it stands on nothing at the ride's start (in the air?)";
        case Verdict::OtherFloor:
            return L"it does not stand on player 1's floor";
        case Verdict::TooFar:
            return L"it stands on player 1's floor but away from player 1's character";
        case Verdict::NoTag:
            return L"it has no tag";
    }
    return L"?";
}

}  // namespace lss::world::lift_riders_rules
