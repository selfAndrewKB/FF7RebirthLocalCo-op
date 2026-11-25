#pragma once

// Cait Sith's sprint for players 2 and 3, logged (research/RE-cait-sith-seat.md, the sprint; RE-cait-sith-roll.md). In
// the field he walks on his own and sprints by rolling; for a seat the roll goes the wrong way while walking is right,
// so the turn happens in what the sprint adds. These lines say where: the moved body (Cait Sith on foot, his Moogle
// while he rides) and the move the tick handed it (the direction in its control holder before and after the tick, the
// speed with it), the way the body then actually went (its place since the last tick), its yaw, and the seat's and
// player 1's camera yaws. If the body's way turns when player 1 turns their camera, a step reads player 1's camera; if
// it is the handed direction reversed whatever the cameras, a step mirrors it at sprint speed; if the holder holds
// something else before the tick than the tick wrote the frame before, a sync wrote it back.
//
// Logged at Debug, for a seat whose member is Cait Sith (his move state's class): each change of the sprint latch, and
// once a second while he sprints or moves (his roll is its own action, which need not hold the latch). Game thread,
// around the seat's member's tick (inside its scopes).

namespace lss::input::cait_sith_watch {

/// Before `seat`'s member's tick (its move state `state`): the moved body's holder as the frame left it.
void BeforeTick(int seat, const void* state) noexcept;

/// After `seat`'s member's tick: its move state `state`, the tick's `deltaTime`.
void AfterTick(int seat, const void* state, float deltaTime) noexcept;

}  // namespace lss::input::cait_sith_watch
