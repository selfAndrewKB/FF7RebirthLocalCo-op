#pragma once

// Cait Sith's sprint for players 2 and 3, logged (research/RE-cait-sith-seat.md, the sprint). His state's tick runs the
// same code as every member's and hands the finished move to his Moogle while he rides; the sprint then goes the wrong
// way, so the turn happens after the tick, in the Moogle's own update. These lines say where: what the tick handed the
// Moogle (the direction in its control holder, before and after the tick, the speed with it, and his own), the way the
// Moogle then actually went (its place since the last tick), both bodies' yaws, and the seat's and player 1's camera
// yaws. If the Moogle's way turns when player 1 turns their camera, the Moogle reads player 1's camera; if it is the
// handed direction reversed whatever the cameras, a step mirrors it at sprint speed; if the holder holds something else
// before the tick than the tick wrote the frame before, a sync wrote it back.
//
// Logged at Debug, for a seat whose member is Cait Sith riding his Moogle: each change of the sprint latch, and once a
// second while he sprints. Game thread, around the seat's member's tick (inside its scopes).

namespace lss::input::cait_sith_watch {

/// Before `seat`'s member's tick: the Moogle's holder as the frame left it.
void BeforeTick(int seat) noexcept;

/// After `seat`'s member's tick: its move state `state`, the tick's `deltaTime`.
void AfterTick(int seat, const void* state, float deltaTime) noexcept;

}  // namespace lss::input::cait_sith_watch
