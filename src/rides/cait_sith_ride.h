#pragma once

// Cait Sith riding his Moogle, and his lift and throw, for players 2 and 3 in the field
// (research/RE-cait-sith-seat.md, field levers).
//
// The game asks "is Cait Sith riding?" (its pseudo vehicle key 5: mounting, riding, getting off) of the party leader
// alone, whichever character it means. For a seat's Cait Sith it said "not riding" everywhere, so he passed every gate
// player 1's riding Cait Sith fails (no field action while mounting or getting off, no actor-target action while
// riding), and a ladder engaged him on his Moogle instead of first getting him off. The answers, each for a seat's
// member that is Cait Sith, else the game's:
//   - the ride of a given actor (PrimaryPCModes_AnyVt2A8ForActor, an entry wrapper): when the game says 0 and the actor
//     is a seat's Cait Sith, his own ride state (players/cait_sith RideState, the game's own helpers);
//   - the primary player's key 5 (its tail jump, and the get-off cascade's call): inside a seat's primary scope, that
//     seat's member's ride (0 for another member, so player 1's Cait Sith never answers a seat's question);
//   - the get-off cascade's read of the field leader, whose Moogle it gets off: inside a seat's primary scope, that
//     seat's Cait Sith, so the game's own CaitSith_DismissMoogle gets him off as it gets player 1's off;
//   - the ladder notify's forced get-off (Ladder_ForceVehicleGetOff): run in the seat's primary scope, so the answers
//     above are the seat's; refused scope: "wait" this frame, as the game's own answer while he gets off.
// They go together: the actor's ride alone would start a get-off outside every scope, which ends player 1's ride.
//
// The hold and throw (the control holder's state 20, entered by Cait Sith's lift): its tick reads the merged sticks and
// keys and player 1's controller, in the character's own tick outside every scope. A seat's character's tick runs in
// the seat's sticks, buttons and primary scopes (a refused scope: run as the game would, counted).
//
// Logged: the install (Info), each seat's ride answer when it changes (Debug), each ladder get-off and each get-off of a
// seat's Cait Sith (Info), the hold's entry and end per seat (Debug), a refused scope (Info, once per kind). Game thread
// (off it every lever passes through).

namespace lss::platform {
class GameImage;
}

namespace lss::rides::cait_sith_ride {

/// The ride answers all or none, the hold's tick on its own (each logged). At the mod's install: one of the calls crosses
/// a block, so the calls are placed from this thread before any world exists.
void Install(const platform::GameImage& image) noexcept;

void Remove() noexcept;

/// Once per engine tick, game thread: a seat whose hold ticked no longer is said to let go (Debug).
void Tick() noexcept;

}  // namespace lss::rides::cait_sith_ride
