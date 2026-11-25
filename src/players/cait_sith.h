#pragma once

// Cait Sith's Moogle as part of his player (research/RE-cait-sith-seat.md).
//
// Cait Sith is the one party member with a second body: his Moogle, a separate character the game spawns in his weapon
// slot 2. Out of battle he rides it; in battle it fights beside him, carries him or acts alone. The game treats the
// Moogle as belonging to the character it serves, so wherever the mod asks "whose character is this actor", the
// Moogle of a seat's Cait Sith is that seat's, as Cait Sith himself is.
//
// Once per engine tick (game thread) each playing seat's member is asked through the game's own CaitSith_GetMoogleIfOut
// (its class test and Moogle-out flag) and his ride flag is read; the answers are kept for any thread (pointers compared
// only, never followed, off the game thread), so a Moogle summoned this tick is known from the next. Each change (Moogle
// out, mounted, dismounted, put away) is logged at Info.

#include <cstdint>

namespace lss::platform {
class GameImage;
}

namespace lss::players::cait_sith {

/// Finds the game's function; without it no Moogle is ever known (logged).
bool Install(const platform::GameImage& image) noexcept;

/// Once per engine tick, game thread: every seat's Moogle and ride flag.
void Tick() noexcept;

/// Cait Sith's ride as the game's own "pseudo vehicle key 5" answers it for its leader (CaitSith_FieldLeaderRideState),
/// the same values worked out for any character with the game's own helpers.
inline constexpr int kNotCaitSith = -1;
inline constexpr int kNotRiding   = 0;
inline constexpr int kMounting    = 1;
inline constexpr int kRiding      = 2;  // his Moogle is out: out of battle he rides it
inline constexpr int kGettingOff  = 3;

/// The game's ride-state helpers were found: without them RideState answers kNotCaitSith for everyone.
bool RideKnown() noexcept;

/// `character`'s ride (the values above), or kNotCaitSith for anyone else. Game thread.
int RideState(const void* character) noexcept;

/// `character`'s Moogle when it is Cait Sith with his Moogle out, else null. Game thread (the game's own call).
void* MoogleOf(const void* character) noexcept;

/// `character`'s Moogle when it is Cait Sith riding it (his ride flag set and his root attached to it), else null.
/// Game thread. A move or warp of a riding Cait Sith is the Moogle's: he goes with it, attached.
void* MountedMoogleOf(const void* character) noexcept;

/// The body a move or warp of `character` must be made on: a riding Cait Sith's Moogle, else the character. Game thread.
void* MovedBody(void* character) noexcept;

/// The seat's member's Moogle as of this tick, or null. Any thread; compare only.
const void* SeatMoogle(int seat) noexcept;

/// The seat's member is Cait Sith riding his Moogle, as of this tick. Any thread.
bool SeatMounted(int seat) noexcept;

/// The seat's member (Cait Sith) whose Moogle `moogle` is, as of this tick, or null. Any thread (the member as the
/// seat holds it: a live character while the seat plays him).
const void* SeatMoogleOwner(const void* moogle) noexcept;

/// The seat whose member is `actor` or whose member's Moogle it is (SeatOfMember, widened), or -1. Any thread.
int SeatOfBody(const void* actor) noexcept;

}  // namespace lss::players::cait_sith
