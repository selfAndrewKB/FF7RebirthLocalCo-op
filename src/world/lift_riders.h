#pragma once

// The players' characters boarded onto the game's lifts and elevators and carried with them, both ways
// (research/RE-lift-riders.md, RE-lift-boarding.md).
//
// A lift ride (field event command 231) boards and carries a set of characters: the party leader and the AI followers
// registered under it. Its first step gives each follower a slot on the lift, asks it to walk there, and its second
// warps anyone still more than 80 cm away onto its slot. At the attach every rider gets the lift's socket as an override
// movement base, which moves it with the lift every frame. A member a seat's player drives is in neither set, so it
// rode only on the stock floor base (going up the floor rises through it), and the leader is carried at its distance
// from the lift wherever it stands: the ride never learns who pressed the switch.
//
// So each ride is boarded as the game boards its followers, for every player: the first step's builder call is
// redirected so that, after the game's fill, each playing seat's member is added by its first tag with the game's own
// map add, and player 1's character too when it does not stand on the lift (one who pressed a switch in the car keeps
// the single-player ride). The game computes their slots. Their walk requests are not made (a player drives them), and
// once the step has made the slots each one more than 80 cm from its slot is warped onto it with the game's own warp,
// as the game warps a straggler (for a mounted Cait Sith the game's warp moves his Moogle). The game's own straggler
// warp at the second step re-boards one whose player walked off meanwhile. At the attach each boarded seat's member is
// added to the riders, so it is carried as player 1 is, with no floor test. A member the ride does not board (in a
// field action, attached to something but its own Moogle, held by a level's AI) is not carried. Logged at Info: who
// is boarded and why not, each warp and its outcome, each add (a first step the game runs again, while the lift does
// not resolve, at Debug). Game thread.

namespace lss::platform {
class GameImage;
}

namespace lss::world::lift_riders {

bool Install(const platform::GameImage& image) noexcept;
void Remove() noexcept;

}  // namespace lss::world::lift_riders
