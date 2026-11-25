#pragma once

// Who a lift ride boards (world/lift_riders.h applies it), as pure rules. Every playing seat's member is boarded as the
// game boards its AI followers, unless something else has it (a field action, a ride, a level's hand to its AI). Player
// 1's character is boarded only when it does not stand on the lift: a player 1 who pressed a switch in the car keeps
// the single-player ride, untouched. A boarded character more than the game's own 80 cm from its slot is warped onto
// it. Host-tested (tests/lift_riders_rules_test.cpp).

#include <cmath>
#include <cstdint>

namespace lss::world::lift_riders_rules {

/// The game's straggler distance: phase 1 warps a follower farther than this from its slot.
inline constexpr float kStragglerCm = 80.0f;

/// The squared distance between two points, square centimetres.
constexpr float DistanceSquared(const float a[3], const float b[3]) noexcept
{
    const float x = a[0] - b[0];
    const float y = a[1] - b[1];
    const float z = a[2] - b[2];
    return x * x + y * y + z * z;
}

/// The distance between two points, centimetres.
inline float DistanceCm(const float a[3], const float b[3]) noexcept
{
    return std::sqrt(DistanceSquared(a, b));
}

/// `feet` is farther than the game's straggler distance from `slot` (both feet points, centimetres).
constexpr bool OffSlot(const float feet[3], const float slot[3]) noexcept
{
    return DistanceSquared(feet, slot) > kStragglerCm * kStragglerCm;
}

/// What a seat's member is doing at the ride's start, as far as boarding cares.
struct Member
{
    std::uint64_t tag            = 0;      // its first tag, the name the slot map keys it by
    bool          heldByStory    = false;  // its controller is not its player's (a level's hand to its AI)
    bool          inFieldAction  = false;  // a ladder, a climb, a crawl, the grappling hook
    bool          attached       = false;  // its root is attached to something
    bool          onOwnPartner   = false;  // that something is its own partner character (Cait Sith on his Moogle)
};

/// Why a seat's member is not boarded, for the log line; null when it is.
constexpr const wchar_t* Refusal(const Member& member) noexcept
{
    return member.tag == 0                             ? L"it has no tag to name it by"
           : member.heldByStory                        ? L"the story holds it (its AI has it)"
           : member.inFieldAction                      ? L"it is in a field action"
           : member.attached && !member.onOwnPartner   ? L"it is attached to something (riding?)"
                                                       : nullptr;
}

/// Player 1's character at the ride's start.
enum class Leader
{
    Aboard,  // it stands on the lift: left as in single player
    Board,   // it stands elsewhere: boarded with the seats
    NoLift,  // the lift's mesh is not known: left as in single player
};

constexpr Leader JudgeLeader(const void* liftMesh, const void* leaderBase) noexcept
{
    return liftMesh == nullptr ? Leader::NoLift : leaderBase == liftMesh ? Leader::Aboard : Leader::Board;
}

}  // namespace lss::world::lift_riders_rules
