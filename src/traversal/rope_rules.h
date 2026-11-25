#pragma once

// Which hook ropes (traversal/hooks.h) stay player 1's, as pure rules tested on the host (tests/rope_rules_test.cpp).
//
// A story rope is one whose swing moves the level: its start fires trg<level>_HookRope_<rest>_Start and a state row
// waits on that trigger (chapter steps, other ropes opened or closed, the party moved up for the swinger). A swing by
// player 2 or 3 would step the level as player 1's does, so a story rope's enter is held back for them and its point
// stays player 1's; every other rope is theirs too. The list is the output of research/.asset-scripts/ropes_trace.py
// --cpp over the game's field data; regenerate it there, never by hand.

#include "world/lever_rules.h"

#include <array>
#include <string_view>

namespace lss::traversal::rope_rules {

inline constexpr std::array<std::wstring_view, 6> kStoryRopes{{
    L"obl2250_HookRope_A2_1",
    L"obl2250_HookRope_A2_3",
    L"obl2250_HookRope_B1_1",
    L"obl2250_HookRope_B2_1",
    L"obl2250_HookRope_B2_5",
    L"obl2250_HookRope_B2_6",
}};

/// A rope players 2 and 3 may swing on, by one of its names (its placed actor's, or its point's key: both the level's
/// row name).
constexpr bool Admitted(std::wstring_view name) noexcept
{
    for (const std::wstring_view rope : kStoryRopes)
    {
        if (world::lever_rules::SameName(rope, name))
        {
            return false;
        }
    }
    return true;
}

/// The rope with placed actor `name` and point key `key`: held back when either names a story rope.
constexpr bool AdmittedRope(std::wstring_view name, std::wstring_view key) noexcept
{
    return Admitted(name) && Admitted(key);
}

}  // namespace lss::traversal::rope_rules
