#pragma once

// Each player's member's ATB in a fight, logged (research/RE-cait-sith-atb.md), so a gauge that stops rising shows
// with the game's reasons for refusing a gain next to it.
//
// Every gain goes through the battle-player component's AddATB slot: the time gain, a hit's bonus, a guarded hit (the
// Moogle's goes to its Cait Sith while he rides). The slot is wrapped to count, per player, the calls, the amount asked
// and the amount the value rose; the wrapper reads the value only on the game thread and counts other threads' calls.
// AddATB refuses while the component's battle flag is clear, its freeze byte is set, a held status (Sleep, Stun,
// Petrify) or the state of a KO is on, and the value is clamped to the maximum. The time gain also stops while the
// game state's DisableUpdateBattleParameter counts are non-zero.
//
// Logged, per player playing a member with a battle-player component and its battle flag set:
//   - Info when the value has not risen for 3 s while below the maximum: the value, the gains asked and refused in that
//     time, the battle flag, the freeze byte, the control holder's state, the two freeze counts and, for Cait Sith, his
//     ride and his Moogle's state; and Info when it rises again or is spent, with how long it stood. The time is the
//     wall clock: a pause, a menu or a cutscene that halts the game's time stands the gauge too, and shows as no gains
//     asked;
//   - Debug once a second: the value, the maximum and the second's gains (time gains and others).
// Game thread, from the tick before the session's.

namespace lss::platform {
class GameImage;
}

namespace lss::battle::atb_watch {

/// The component getter and the AddATB slot (each checked; without them nothing is logged). Logged.
bool Install(const platform::GameImage& image) noexcept;

void Remove() noexcept;

/// Game thread, once per engine tick: each player's value, the stall lines and the Debug summary.
void Tick() noexcept;

}  // namespace lss::battle::atb_watch
