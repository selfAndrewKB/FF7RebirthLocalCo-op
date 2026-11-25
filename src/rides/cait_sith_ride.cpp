#include "rides/cait_sith_ride.h"

#include "facts/party.h"
#include "input/member_movement.h"
#include "platform/call_redirect.h"
#include "platform/entry_redirect.h"
#include "platform/image.h"
#include "platform/log.h"
#include "platform/verified_code.h"
#include "platform/vtable_entry.h"
#include "players/cait_sith.h"
#include "players/describe.h"
#include "players/game_globals.h"
#include "players/generation.h"
#include "players/object_fields.h"
#include "players/seats.h"
#include "players/weak_object.h"
#include "scopes/primary_controller.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <utility>

namespace lss::rides::cait_sith_ride {

namespace {

namespace cait = players::cait_sith;

using ActorRideFn   = std::uint8_t (*)(void* actor, std::uint32_t skipMask);
using Key5Fn        = std::uint8_t (*)();
using FieldLeaderFn = void* (*)(std::uint8_t selector);
using LadderFn      = bool (*)(void* character);
using HoldTickFn    = std::uint8_t (*)(void* state, float seconds);

// Set at install.
platform::EntryRedirect g_actorRide;
platform::CallRedirect  g_primaryKey5;  // the primary player's question's tail jump
platform::CallRedirect  g_getOffKey5;   // the get-off cascade's call (crosses a block)
platform::CallRedirect  g_getOffCaitSith;
platform::CallRedirect  g_ladderGetOff;
platform::VTableEntry   g_holdTick;
Key5Fn                  g_key5 = nullptr;  // the game's own key 5, both calls' target
std::atomic<bool>       g_on{false};       // off: every lever passes through

// Game thread, by seat (index 0 unused): the last ride answer logged, the last ladder outcome logged (-1 none, 0 waits,
// 1 climbs), the frame of the hold's last tick (0: not holding), and the refused scopes already said.
std::array<int, players::kMaxPlayers>           g_saidRide{};
std::array<int, players::kMaxPlayers>           g_saidLadder{-1, -1, -1};
std::array<std::uint32_t, players::kMaxPlayers> g_holdFrame{};
bool                                            g_saidLadderRefused = false;
bool                                            g_saidHoldRefused   = false;

/// The active seat whose member `character` is, or -1.
int SeatOf(const void* character) noexcept
{
    const int seat = players::generation::SeatOfMember(character);
    return players::SeatBuilt(seat) && players::generation::Active(seat) ? seat : -1;
}

/// The seat whose primary scope is open on the game thread while the levers are on, or 0.
int AskingSeat() noexcept
{
    return g_on.load(std::memory_order_acquire) && players::generation::OnGameThread() ? scopes::primary_controller::OpenSeat()
                                                                                       : 0;
}

/// The game's frame number (GFrameNumber), or 0 when it cannot be read.
std::uint32_t Frame() noexcept
{
    return ReadAt<std::uint32_t>(players::game_globals::Address(players::game_globals::Global::FrameNumber));
}

/// The seat's ride answer, logged when it changes (Debug).
int Answered(int seat, int ride, const wchar_t* asked) noexcept
{
    int& said = g_saidRide[static_cast<std::size_t>(seat)];
    if (said != ride)
    {
        said = ride;
        platform::LogDebug(L"Cait Sith ride: {}'s Cait Sith {} ({})", players::SeatName(seat),
                           ride == cait::kMounting     ? L"mounts his Moogle"
                           : ride == cait::kRiding     ? L"rides his Moogle"
                           : ride == cait::kGettingOff ? L"gets off his Moogle"
                                                       : L"is on foot",
                           asked);
    }
    return ride;
}

/// The ride of a given actor: the game's answer, or a seat's Cait Sith's own where the game said none.
std::uint8_t ActorRide(void* actor, std::uint32_t skipMask) noexcept
{
    const std::uint8_t answer = reinterpret_cast<ActorRideFn>(g_actorRide.Original())(actor, skipMask);
    if (answer != 0 || (skipMask & facts::kActorRideSkipKey5) != 0 || !g_on.load(std::memory_order_acquire) ||
        !players::generation::OnGameThread())
    {
        return answer;
    }
    const int seat = SeatOf(actor);
    const int ride = seat >= 1 ? cait::RideState(actor) : cait::kNotCaitSith;
    return ride > cait::kNotRiding ? static_cast<std::uint8_t>(Answered(seat, ride, L"asked about him")) : answer;
}

/// The primary player's key 5: inside a seat's primary scope, that seat's member's ride.
std::uint8_t PrimaryKey5() noexcept
{
    const int seat = AskingSeat();
    if (seat < 1)
    {
        return g_key5();
    }
    const int ride = cait::RideState(players::generation::MemberOf(seat));
    return ride == cait::kNotCaitSith ? 0 : static_cast<std::uint8_t>(Answered(seat, ride, L"asked as the primary player"));
}

/// The get-off cascade's field leader, whose Moogle it gets off: inside a seat's primary scope, that seat's Cait Sith.
void* GetOffCaitSith(std::uint8_t selector) noexcept
{
    const auto original = reinterpret_cast<FieldLeaderFn>(g_getOffCaitSith.Original());
    const int   seat   = AskingSeat();
    void* const member = seat >= 1 ? players::generation::MemberOf(seat) : nullptr;
    if (member == nullptr || cait::RideState(member) <= cait::kNotRiding)  // only a riding Cait Sith is got off
    {
        return original(selector);
    }
    platform::Log(L"Cait Sith ride: {}'s Cait Sith gets off his Moogle (the game's own get-off)", players::SeatName(seat));
    return member;
}

struct LadderCall
{
    void* character;
    bool  result;
};

void RunLadder(void* context) noexcept
{
    auto& call  = *static_cast<LadderCall*>(context);
    call.result = reinterpret_cast<LadderFn>(g_ladderGetOff.Original())(call.character);
}

/// The ladder's forced get-off: for a seat's Cait Sith, in the seat's primary scope.
bool LadderGetOff(void* character) noexcept
{
    const auto original = reinterpret_cast<LadderFn>(g_ladderGetOff.Original());
    const int  seat     = g_on.load(std::memory_order_acquire) && players::generation::OnGameThread() ? SeatOf(character)
                                                                                                    : -1;
    if (seat < 1 || cait::RideState(character) == cait::kNotCaitSith)
    {
        return original(character);
    }
    LadderCall call{character, false};
    if (!input::member_movement::InPrimaryScope(seat, character, &RunLadder, &call))
    {
        if (!g_saidLadderRefused)
        {
            g_saidLadderRefused = true;
            platform::Log(L"Cait Sith ride: {}'s scope was refused at a ladder; it waits this frame (said once)",
                          players::SeatName(seat));
        }
        return false;  // the game's own "wait" while he gets off
    }
    // The notify runs each frame near the ladder: said when the outcome changes.
    if (std::exchange(g_saidLadder[static_cast<std::size_t>(seat)], call.result ? 1 : 0) != (call.result ? 1 : 0))
    {
        platform::Log(L"Cait Sith ride: {}'s Cait Sith at a ladder: {}", players::SeatName(seat),
                      call.result ? L"climbs (on foot)" : L"waits (getting off, or a get-off requested)");
    }
    return call.result;
}

struct HoldCall
{
    void*        state;
    float        seconds;
    std::uint8_t result;
};

void RunHold(void* context) noexcept
{
    auto& call  = *static_cast<HoldCall*>(context);
    call.result = reinterpret_cast<HoldTickFn>(g_holdTick.Original())(call.state, call.seconds);
}

/// The hold-and-throw state's tick: a seat's character's in the seat's sticks, buttons and primary scopes.
std::uint8_t HoldTick(void* state, float seconds) noexcept
{
    const auto original = reinterpret_cast<HoldTickFn>(g_holdTick.Original());
    if (!g_on.load(std::memory_order_acquire) || !players::generation::OnGameThread())
    {
        return original(state, seconds);
    }
    const void* const holder    = ReadPointer(state, facts::kCtrlStateHolder);
    const void* const character = holder != nullptr ? players::weak_object::ObjectAt(
                                                          static_cast<const std::byte*>(holder) + facts::kHolderCharacterWeak)
                                                    : nullptr;
    const int seat = SeatOf(character);
    if (seat < 1 || scopes::primary_controller::OpenSeat() == seat)
    {
        return original(state, seconds);  // not a seat's, or already inside that seat's scopes
    }
    const std::uint32_t frame = Frame();
    if (std::exchange(g_holdFrame[static_cast<std::size_t>(seat)], frame) == 0)
    {
        platform::LogDebug(L"Cait Sith ride: {}'s {} holds an object (its tick in their scopes)", players::SeatName(seat),
                           players::NameOf(character));
    }
    HoldCall call{state, seconds, 0};
    if (!input::member_movement::InPadScopes(seat, character, &RunHold, &call))
    {
        if (!g_saidHoldRefused)
        {
            g_saidHoldRefused = true;
            platform::Log(L"Cait Sith ride: {}'s scopes were refused for a hold's tick; it ran as player 1's (said once)",
                          players::SeatName(seat));
        }
        return original(state, seconds);
    }
    return call.result;
}

}  // namespace

void Tick() noexcept
{
    if (!players::generation::OnGameThread())
    {
        return;
    }
    const std::uint32_t frame = Frame();
    for (int seat = 1; seat <= players::kSeatsBuilt; ++seat)
    {
        std::uint32_t& last = g_holdFrame[static_cast<std::size_t>(seat)];
        if (last != 0 && frame - last > 1)  // no hold tick last frame: the hold ended
        {
            last = 0;
            platform::LogDebug(L"Cait Sith ride: {} lets go of the held object", players::SeatName(seat));
        }
    }
}

void Install(const platform::GameImage& image) noexcept
{
    const auto actorRide = platform::FindFunction(image, facts::kActorRide);
    const auto key5      = platform::FindFunction(image, facts::kRideKey5);
    const auto leader    = platform::FindFunction(image, facts::kResolveFieldLeader);
    const auto ladder    = platform::FindFunction(image, facts::kLadderGetOff);
    const auto jump      = image.Rebase(facts::kPrimaryRideKey5Jump, 5);
    const auto call      = image.Rebase(facts::kGetOffKey5Call, 5);
    const auto getOff    = image.Rebase(facts::kGetOffCaitSithCall, 5);
    const auto notify    = image.Rebase(facts::kLadderGetOffCall, 5);
    bool       rides     = cait::RideKnown() && actorRide && key5 && leader && ladder && jump && call && getOff && notify;
    if (rides)
    {
        g_key5 = reinterpret_cast<Key5Fn>(*key5);
        // The get-off cascade's call crosses a block: placed from this thread, before any world exists (no thread at it).
        rides = g_primaryKey5.InstallTailJump(*jump, *key5, reinterpret_cast<std::uintptr_t>(&PrimaryKey5)) &&
                g_getOffKey5.InstallFromOwnThread(*call, *key5, reinterpret_cast<std::uintptr_t>(&PrimaryKey5)) &&
                g_getOffCaitSith.InstallFromOwnThread(*getOff, *leader, reinterpret_cast<std::uintptr_t>(&GetOffCaitSith)) &&
                g_ladderGetOff.InstallFromOwnThread(*notify, *ladder, reinterpret_cast<std::uintptr_t>(&LadderGetOff)) &&
                g_actorRide.Install(*actorRide,
                                    image.EntryInstruction(facts::kActorRide.address,
                                                           std::span(facts::kActorRideBytes).first(facts::kActorRideFirst)),
                                    reinterpret_cast<std::uintptr_t>(&ActorRide));
        if (!rides)
        {
            // Still at the install: every placed lever comes back, the crossing call too.
            for (platform::CallRedirect* redirect : {&g_primaryKey5, &g_getOffKey5, &g_getOffCaitSith, &g_ladderGetOff})
            {
                if (redirect->IsInstalled() && !redirect->Restore())
                {
                    platform::Log(L"Cait Sith ride: a call was changed while placing; left in place (it passes through)");
                }
            }
        }
    }
    const bool holds =
        platform::ReplaceSlot(image, facts::kHoldTick, reinterpret_cast<std::uintptr_t>(&HoldTick), g_holdTick);
    g_on.store(true, std::memory_order_release);
    platform::Log(L"Cait Sith ride: his ride answered for players 2 and 3 {}; the hold and throw in their scopes {}",
                  rides ? L"yes" : L"NO (a check failed: they pass every rider's gate and a ladder engages him mounted)",
                  holds ? L"yes" : L"NO (it reads every pad and player 1's controller)");
}

void Remove() noexcept
{
    g_on.store(false, std::memory_order_release);
    if (g_actorRide.IsInstalled() && !g_actorRide.Restore())
    {
        platform::Log(L"Cait Sith ride: the actor ride's entry was changed after us; left in place (it passes through)");
    }
    // A call crossing a block stays (only its own thread may put it back) and passes through from here on.
    for (platform::CallRedirect* redirect : {&g_primaryKey5, &g_getOffKey5, &g_getOffCaitSith, &g_ladderGetOff})
    {
        if (redirect->IsInstalled() && !redirect->Crosses() && !redirect->Restore())
        {
            platform::Log(L"Cait Sith ride: a redirected call was changed after us; left in place (it passes through)");
        }
    }
    if (!g_holdTick.Restore())
    {
        platform::Log(L"Cait Sith ride: the hold's tick slot was changed after us; left in place (it passes through)");
    }
}

}  // namespace lss::rides::cait_sith_ride
