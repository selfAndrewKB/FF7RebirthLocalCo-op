#pragma once

// Brings a seat's player back to the party through the game's own follow warp (research/RE-p2-party-warp.md;
// RE-p2-chocobo-warp.md for the ridden chocobo).
//
// An AI follower's follow state (EEndAIState FOLLOW) holds the game's party warp: a forced request (vtable +0x270)
// followed by the teleport update (+0x298), which runs the follow EQS for a spot near the leader, fades the follower
// out, warps it there and fades it back in. While a seat's player drives the member, its AI controller stays (character
// +0x588) with its follow state (the PLAYER variant), but its tick is gated off, so nothing calls the update. While
// that player rides their own chocobo, the same holds for the chocobo's AI and its follow state (a chocobo variant, the
// same force / query / finish-now functions): the game brings a far member chocobo back this way, its rider seated and
// carried by attachment. This module makes the forced request and calls the query and the update each tick until the
// game clears the request, exactly the calls the gated AI tick would make; the spot, fade, facing, warp and cooldown
// are all the game's. If the request has not finished within kFinishAfterSeconds, the game's own "finish now" (+0x278)
// completes it at the follow target, as the game does after a fast travel's wait. Game thread, outside every seat's
// scope (a follow state run as the party leader clears its leader; a chocobo's would follow itself).
//
// Per seat (players/seats.h): any seat's member or ridden chocobo is a subject. One warp is driven
// at a time and owned by the seat that started it: another seat's Start is refused (logged) while it runs; nav_strand
// holds that seat's request until the warp is over. Whether the game takes two forced follow warps at once is an
// open question.
//
// A player's own ask for their member on foot does not use the follow warp (Bring): that warp needs the retained AI in
// its follow state, which a level's walk or another AI state replaces, and it lands the member on the follow target,
// which can be far from player 1. Bring moves the member with the game's own levers instead (world/catch_up_move.h,
// research/RE-member-story-boxes.md): a navmesh point 1.5 m from player 1's character (behind it, else to either side,
// else in front, never on another player's character) and the game's battle-warp move there, facing as player 1's
// character does. The member stays its player's; no AI state is touched. The move is one call, so it waits for no other
// seat's warp. Like the follow warp's, its jump is swept by the member's trigger tracker; a held member's box enters are
// held (world/story_boxes.h).

#include "players/seats.h"

#include <array>
#include <optional>
#include <string>

namespace lss::platform {
class GameImage;
}

namespace lss::world::party_warp {

/// Whose follow state is driven: a seat's member on foot, or the chocobo the seat's player rides (the member seated on
/// it).
enum class Subject
{
    Member,
    Chocobo,
};

/// A pawn per seat (index 0 unused; null: none).
using SeatPawns = std::array<const void*, players::kMaxPlayers>;

/// Checks the PLAYER follow vtable's slots (required), the chocobo variants' (optional) and the two guards'
/// functions; logged either way.
bool Install(const platform::GameImage& image) noexcept;

/// Starts `seat`'s forced warp for `pawn` (the member, or the chocobo she rides) if every guard holds and no warp is
/// being driven (logs which one did not). The guards begin with the follow update's own that a forced request skips
/// (RE-warp-gates.md): the field up, no scene, talk or event holding it, neither player 1's character nor the seat's
/// member in a field action (a ladder, a climb, a crawl, the grappling hook). `attached`: the member's root component is attached to something (a ride;
/// refused for Member only). `splitShown`: the split is on screen (no menu, map or cutscene owns it). Game thread.
bool Start(int seat, void* pawn, Subject subject, bool attached, bool splitShown) noexcept;

/// Brings `seat`'s member, on foot and driven by its player, beside player 1's character (see above), if every guard
/// holds; logs the answer either way. The guards: the field's own (the split on screen, the field up, no scene, talk or
/// event holding it, not in battle), neither character in a field action, the member its player's (no level's hand to
/// its AI), not attached to anything, no warp already queued or driven on it. Not the party manager's idle test: that is
/// the guard of the game's forced follow warps, which this move is not. Installed with the follow warp (its gates' checks
/// are that install's). `attached`: as for Start. A riding Cait Sith is moved by the Moogle he sits on. True once the member
/// is moved (or a warp already under way on it will). Game thread, outside every seat's scope.
bool Bring(int seat, void* member, bool attached, bool splitShown) noexcept;

/// Each engine tick: drives a started warp until the game clears it. By seat, `members`: each seat's member (null
/// when none); `chocobos`: the chocobo each seat's player rides seated (null when not riding). Game thread.
void Tick(const SeatPawns& members, const SeatPawns& chocobos, bool splitShown, float seconds) noexcept;

/// A warp is being driven.
bool Busy() noexcept;

/// The seat whose warp is being driven, or -1.
int BusySeat() noexcept;

/// `pawn` is a party character in a field action (a ladder, a climb, a crawl, the grappling hook) or another field
/// controller state, by the game's own test (the follow update's gate); true when the test faults. False for a pawn that
/// is no party character, and when the test was not found at install. Game thread.
bool InFieldAction(const void* pawn) noexcept;

/// The pawn's retained AI for a log line: the controller and its pause mask, its state object and type, and whether
/// that state is a checked follow variant (then its teleport range and whether a forced warp is pending).
std::wstring AiText(const void* pawn, Subject subject) noexcept;

/// The game's "this follower must not teleport now" hold (its lifts', research/RE-chocobo-summon-gather.md) set or
/// lifted on `pawn` through the game's own setter, which acts only while the pawn's controller is its AI in FOLLOW: the
/// follower still walks, only the game's warp is refused. A forced request is refused too, so Start lifts the hold from
/// a chocobo; on a character it is the game's own lift hold and is left. Returns the hold as read back from the pawn's
/// checked follow state afterwards; nullopt without one (not in FOLLOW yet), without the setter, or when it faulted.
/// Game thread.
std::optional<bool> HoldOffWarp(void* pawn, Subject subject, bool on) noexcept;

/// The game's setter was found at install (without it HoldOffWarp does nothing).
bool CanHoldOffWarp() noexcept;

/// The hold as it stands on `pawn`'s checked follow state; nullopt without one.
std::optional<bool> WarpHeldOff(const void* pawn, Subject subject) noexcept;

}  // namespace lss::world::party_warp
