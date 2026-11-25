#pragma once

// The seats' members carried by the game's lifts and elevators, both ways (research/RE-lift-riders.md).
//
// A lift ride (field event command 231) gives a chosen set of characters an override movement base, the lift's socket,
// which moves them with the lift every frame whatever floor they stand on. The set is the party leader and the AI
// followers registered under it. A member a seat's player drives is neither, so it rides only on the stock floor base:
// going down gravity keeps it on the lift, going up the floor rises through it.
//
// The game's own builder fills the set at the ride's start; its one call there is redirected so that, after the game's
// fill, each playing seat's member standing on player 1's floor (the same movement base, the game's own test for the
// ride's safe list) and near player 1's character (world/lift_riders_rules.h) is added by its first tag, with the
// game's own map add, as the builder adds a follower. The game then attaches, carries and releases it exactly as its
// own riders, on every end path. The ride's first step, which sends the AI followers to their spots on the lift and
// warps stragglers onto them, is left alone: a player's member walks on by its player. A member elsewhere is not added
// (it would be carried at its distance from the lift). Logged at Info: each seat's member added or not, and why. Game
// thread.

namespace lss::platform {
class GameImage;
}

namespace lss::world::lift_riders {

bool Install(const platform::GameImage& image) noexcept;
void Remove() noexcept;

}  // namespace lss::world::lift_riders
