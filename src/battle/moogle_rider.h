#pragma once

// A seat's Cait Sith's Moogle fights as the player's Moogle (research/RE-cait-sith-seat.md, battle).
//
// In battle the Moogle is its own AI fighter. It runs the player-ridden behaviour (its own behaviour tree, the rider's
// target, the attacks it adds while the rider holds Attack, the ridden mode, its dodge checks) only while its rider is
// the player, which the game asks in two ways, both outside every seat's scope, so for players 2 and 3 their Moogle
// fought as an AI ally's:
//   - the rider compared with the party leader's pointer (Party_IsLeader_OptNotAutoPlay): its one read of the leader
//     is redirected to answer the asked character itself when it is a seat's member riding his Moogle; its second test
//     (the leader in auto-play) then reads "not the leader", so the rider counts as played by hand, as player 1's;
//   - the leader test on the rider in the AI component's rider-target tick and in the AI controller's set-rider slot:
//     each slot runs the game's own function with the leader test saying yes for the rider's player type on this
//     thread (scopes/leader_answer's thread source), when the rider is a seat's member.
// On foot the Moogle fights as an AI ally, and AI allies attack the party leader's target (RE-cait-sith-moogle-target.md):
// player 1's Moogle answers to player 1's Cait Sith, the leader; a seat's answered to player 1's character. The game's
// "leader's target" reads the leader once; while a seat's Moogle asks it, that read answers the seat's Cait Sith. The
// Moogle asks from two places, each wrapped to note the asker on this thread: the target selector's rule try (at its
// one call) and the decorator "is my target the leader's target" (its condition slot, re-run each tick to drop an
// attack when the target changes). Every other AI ally keeps following player 1, as in single player.
// Nothing is written to game state; every other rider, and player 1's, gets the game's answers. Any thread (the
// Moogle's AI may think on a worker): the seats' members, Moogles and types are read from their per-frame copies.
// Logged: the install (Info), each seat's first answer of each kind with its thread (Debug), and every 10 s while a
// seat's Moogle is out the on-foot askers' calls: how many found their AI's pawn and how many were a seat's Moogle
// (Debug), so a Moogle whose AI never asks shows.

namespace lss::platform {
class GameImage;
}

namespace lss::battle::moogle_rider {

/// The riding levers all or none, then the on-foot target levers all or none (each logged). Needs scopes/leader_answer's
/// slot, battle/equal_targeting and players/weak_object. One call crosses a block, so the levers are placed from this
/// thread before any world exists.
bool Install(const platform::GameImage& image) noexcept;

/// Game thread, once per engine tick: the on-foot askers' status line (Debug).
void StatusTick() noexcept;

void Remove() noexcept;

}  // namespace lss::battle::moogle_rider
