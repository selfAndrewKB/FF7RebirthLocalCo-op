#pragma once

// Debug lines on two of Cait Sith's battle moves whose player-identity reads are not yet fully known
// (research/RE-cait-sith-seat.md, battle). Nothing is changed: each lever calls the game's own function with the
// arguments it got and returns its answer.
//   - Lucky Slots' reels: each open (the owner's type, whose type that is, player 1's, whose primary scope is open) and
//     each push or pop of the reels' focus layer on the game's one input object (which of the five call sites, push or
//     pop, whose primary scope is open). The reels are player-stopped only for the leader's type, and their layer must
//     be pushed and popped in the same player's focus context: these lines name the pop's caller.
//   - A Moogle's dodge step: whose Moogle, ridden or not, player 1's lock byte as it stands and the owner seat's own
//     lock: the step reads the battle system's lock byte for its way, and these lines tie it to the pirouette.
// The reels' lines on the game thread only; the dodge step on whichever thread runs it (its owner resolved on the game
// thread only). After Remove every lever passes through without a line (one of the reels' calls stays placed).

namespace lss::platform {
class GameImage;
}

namespace lss::battle::moogle_watch {

/// Every lever (logged each; one that cannot be placed stays off). At the mod's install: one of the reels' calls
/// crosses a block and is placed from this thread before any world exists.
void Install(const platform::GameImage& image) noexcept;

void Remove() noexcept;

}  // namespace lss::battle::moogle_watch
