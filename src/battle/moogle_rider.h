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
// Nothing is written to game state; every other rider, and player 1's, gets the game's answers. Any thread (the
// Moogle's AI may think on a worker): the seats' members and types are read from their per-frame copies. Logged: the
// install (Info), each seat's first answer of each kind with its thread (Debug).

namespace lss::platform {
class GameImage;
}

namespace lss::battle::moogle_rider {

/// Every lever or none (logged). Needs scopes/leader_answer's slot and battle/equal_targeting.
bool Install(const platform::GameImage& image) noexcept;

void Remove() noexcept;

}  // namespace lss::battle::moogle_rider
