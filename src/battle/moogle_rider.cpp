#include "battle/moogle_rider.h"

#include "battle/equal_targeting.h"
#include "facts/party.h"
#include "platform/call_redirect.h"
#include "platform/every.h"
#include "platform/guarded.h"
#include "platform/image.h"
#include "platform/log.h"
#include "platform/verified_code.h"
#include "platform/vtable_entry.h"
#include "players/cait_sith.h"
#include "players/generation.h"
#include "players/object_fields.h"
#include "players/seats.h"
#include "players/weak_object.h"
#include "scopes/leader_answer.h"
#include "scopes/thread_hold.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

namespace lss::battle::moogle_rider {

namespace {

// The leader resolver takes nothing; at this one call rdx still holds the character the caller asks about, so the
// replacement takes it as its second argument (the first, rcx, is whatever the caller left there).
using LeaderFn       = void* (*)(void* unused, const void* asked);
using TickFn         = void (*)(void* component, float deltaTime);
using SetRiderFn     = void (*)(void* controller, void* rider);
using VehicleRiderFn = void* (*)(const void* controller);
using ResolveFn      = void* (*)();
using TargetRuleFn   = std::uint8_t (*)(void* selector, void* a2, void* a3, void* a4, int a5);
using DecoratorFn    = bool (*)(void* decorator, void* treeComponent, void* nodeMemory);

// Set at install.
platform::CallRedirect                                              g_leaderRead;
platform::VTableEntry                                               g_tick;
std::array<platform::VTableEntry, std::size(facts::kSetRiderSlots)> g_setRider;
VehicleRiderFn                                                      g_vehicleRider = nullptr;
platform::CallRedirect                                              g_leaderTargetRead, g_targetRule;
platform::VTableEntry                                               g_leaderTargetDeco;
std::atomic<bool>                                                   g_on{false};  // off: the leader-target levers pass through

/// The seat's Cait Sith whose Moogle this thread's AI asks for now (the leader-target askers hold it), else null.
thread_local const void* t_askingOwner = nullptr;

/// What a lever answered for a seat, said once per seat (Debug), by kind.
enum Kind
{
    kRiderIsLeader,
    kRiderTarget,
    kRidden,
    kTargetRule,
    kTargetDecorator,
    kKinds,
};
constexpr const wchar_t* kKindText[kKinds] = {L"its rider counts as the player for its behaviour",
                                              L"it follows its rider's target",
                                              L"its ridden mode starts as for the player's",
                                              L"on foot its target choice takes its rider's target for the leader's",
                                              L"on foot its attack is kept or dropped on its rider's target"};
std::array<std::array<std::atomic<bool>, players::kMaxPlayers>, kKinds> g_said{};

void SayOnce(Kind kind, int seat) noexcept
{
    if (players::SeatIndex(seat) && platform::Enabled(platform::Level::Debug) &&
        !g_said[kind][static_cast<std::size_t>(seat)].exchange(true, std::memory_order_relaxed))
    {
        platform::LogDebug(L"Moogle rider: {}'s Moogle: {} (first answer, thread {})", players::SeatName(seat),
                           kKindText[kind], GetCurrentThreadId());
    }
}

/// Any built seat's member rides his Moogle now (the cheap test before any game call).
bool AnyMounted() noexcept
{
    for (int seat = 1; seat <= players::kSeatsBuilt; ++seat)
    {
        if (players::cait_sith::SeatMounted(seat))
        {
            return true;
        }
    }
    return false;
}

/// The seat whose member `rider` is, while that seat's player is in, or -1.
int RiderSeat(const void* rider) noexcept
{
    const int seat = players::generation::SeatOfMember(rider);
    return players::SeatBuilt(seat) && players::generation::Active(seat) ? seat : -1;
}

/// The leader read inside the rider test: the asked character when it is a seat's member riding his Moogle.
void* LeaderRead(void* unused, const void* asked) noexcept
{
    const int seat = RiderSeat(asked);
    if (seat >= 1 && players::cait_sith::SeatMounted(seat))
    {
        SayOnce(kRiderIsLeader, seat);
        return const_cast<void*>(asked);
    }
    return reinterpret_cast<LeaderFn>(g_leaderRead.Original())(unused, asked);
}

/// The seat's member's player type when `rider` is a seat's member (and, with `mounted`, riding his Moogle), else
/// leader_answer's kNoType.
int RiderType(const void* rider, bool mounted, int& seat) noexcept
{
    seat             = RiderSeat(rider);
    const auto types = seat >= 1 ? equal_targeting::Types() : std::nullopt;
    return types && types->Has(seat) && (!mounted || players::cait_sith::SeatMounted(seat))
               ? types->type[seat]
               : scopes::leader_answer::kNoType;
}

void Tick(void* component, float deltaTime) noexcept
{
    const auto        original   = reinterpret_cast<TickFn>(g_tick.Original());
    const void* const controller = AnyMounted() ? ReadPointer(component, facts::kAiComponentController) : nullptr;
    void*             rider      = nullptr;
    if (controller == nullptr || !platform::CallGuarded(g_vehicleRider, rider, controller))
    {
        original(component, deltaTime);
        return;
    }
    int       seat = -1;
    const int type = rider != nullptr ? RiderType(rider, true, seat) : scopes::leader_answer::kNoType;
    if (type == scopes::leader_answer::kNoType)
    {
        original(component, deltaTime);
        return;
    }
    SayOnce(kRiderTarget, seat);
    scopes::thread_hold::HoldingExchange(&scopes::leader_answer::ExchangeThread, type, original, component, deltaTime);
}

template <std::size_t I>
void SetRider(void* controller, void* rider) noexcept
{
    const auto original = reinterpret_cast<SetRiderFn>(g_setRider[I].Original());
    int        seat     = -1;
    const int  type     = RiderType(rider, false, seat);
    if (type == scopes::leader_answer::kNoType)
    {
        original(controller, rider);
        return;
    }
    SayOnce(kRidden, seat);
    scopes::thread_hold::HoldingExchange(&scopes::leader_answer::ExchangeThread, type, original, controller, rider);
}

constexpr std::array<SetRiderFn, 3> kSetRiderWrappers{&SetRider<0>, &SetRider<1>, &SetRider<2>};
static_assert(kSetRiderWrappers.size() == std::size(facts::kSetRiderSlots), "a wrapper per set-rider slot");

/// Any built seat's member has his Moogle out now (the cheap test before any game memory is read).
bool AnyMoogle() noexcept
{
    for (int seat = 1; seat <= players::kSeatsBuilt; ++seat)
    {
        if (players::cait_sith::SeatMoogle(seat) != nullptr)
        {
            return true;
        }
    }
    return false;
}

/// An on-foot asker's calls while a seat's Moogle is out, for the status line: those whose asking AI's pawn was found,
/// and those whose pawn is a seat's Moogle. Any thread.
struct AskCounts
{
    std::atomic<std::uint32_t> calls{0}, pawns{0}, moogles{0};
};
AskCounts       g_ruleAsks, g_decoratorAsks;
platform::Every g_status{std::chrono::seconds(10)};  // game thread

/// The seat's Cait Sith whose Moogle the controller at `field` bytes into `object` drives, else null; nothing is read
/// while no seat has a Moogle out. Any thread.
const void* MoogleOwner(const void* object, std::uint32_t field, AskCounts& counts) noexcept
{
    if (object == nullptr || !g_on.load(std::memory_order_acquire) || !AnyMoogle())
    {
        return nullptr;
    }
    counts.calls.fetch_add(1, std::memory_order_relaxed);
    const void* const controller = ReadPointer(object, field);
    const void* const pawn = controller != nullptr ? players::weak_object::ObjectIn(controller, facts::kAiControllerPawn) : nullptr;
    if (pawn == nullptr)
    {
        return nullptr;
    }
    counts.pawns.fetch_add(1, std::memory_order_relaxed);
    const void* const owner = players::cait_sith::SeatMoogleOwner(pawn);
    counts.moogles.fetch_add(owner != nullptr ? 1 : 0, std::memory_order_relaxed);
    return owner;
}

/// The leader read inside "the leader's target": while this thread asks for a seat's Moogle, its Cait Sith (the
/// leader the Moogle answers to, as player 1's Moogle answers to player 1's Cait Sith), while he is still that seat's
/// member (a member changed since the last tick gets the game's answer).
void* LeaderTargetRead() noexcept
{
    const void* const owner = g_on.load(std::memory_order_acquire) ? t_askingOwner : nullptr;
    return owner != nullptr && RiderSeat(owner) >= 1 ? const_cast<void*>(owner)
                                                     : reinterpret_cast<ResolveFn>(g_leaderTargetRead.Original())();
}

std::uint8_t TargetRule(void* selector, void* a2, void* a3, void* a4, int a5) noexcept
{
    const auto        original = reinterpret_cast<TargetRuleFn>(g_targetRule.Original());
    const void* const owner    = MoogleOwner(selector, facts::kTargetSelectorController, g_ruleAsks);
    if (owner == nullptr)
    {
        return original(selector, a2, a3, a4, a5);
    }
    SayOnce(kTargetRule, players::cait_sith::SeatOfBody(owner));
    return scopes::thread_hold::Holding(t_askingOwner, owner, original, selector, a2, a3, a4, a5);
}

bool TargetDecorator(void* decorator, void* treeComponent, void* nodeMemory) noexcept
{
    const auto        original = reinterpret_cast<DecoratorFn>(g_leaderTargetDeco.Original());
    const void* const owner    = MoogleOwner(treeComponent, facts::kTreeComponentController, g_decoratorAsks);
    if (owner == nullptr)
    {
        return original(decorator, treeComponent, nodeMemory);
    }
    SayOnce(kTargetDecorator, players::cait_sith::SeatOfBody(owner));
    return scopes::thread_hold::Holding(t_askingOwner, owner, original, decorator, treeComponent, nodeMemory);
}

}  // namespace

namespace {

/// The leader-target levers, all or none (the riding levers above stand without them). The leader read's call crosses
/// a block: placed from this thread, before any world exists (no thread at it).
void InstallLeaderTarget(const platform::GameImage& image) noexcept
{
    const auto leader = platform::FindFunction(image, facts::kResolvePartyLeader);
    const auto rule   = platform::FindFunction(image, facts::kTargetRule);
    const auto read   = image.Rebase(facts::kLeaderTargetLeaderCall, 5);
    bool       placed = players::weak_object::Known() && leader && rule && read &&
                  g_leaderTargetRead.InstallFromOwnThread(*read, *leader, reinterpret_cast<std::uintptr_t>(&LeaderTargetRead)) &&
                  g_targetRule.Install(image, facts::kTargetRuleCall, *rule, reinterpret_cast<std::uintptr_t>(&TargetRule)) &&
                  platform::ReplaceSlot(image, facts::kLeaderTargetDeco, reinterpret_cast<std::uintptr_t>(&TargetDecorator),
                                        g_leaderTargetDeco);
    if (!placed)
    {
        // Still at the install: every placed lever comes back, the crossing call too.
        for (platform::CallRedirect* redirect : {&g_leaderTargetRead, &g_targetRule})
        {
            if (redirect->IsInstalled() && !redirect->Restore())
            {
                platform::Log(L"Moogle rider: a call was changed while placing; left in place (it passes through)");
            }
        }
        platform::Log(L"Moogle rider: on foot the Moogles of players 2 and 3 follow player 1's target (a check failed)");
        return;
    }
    g_on.store(true, std::memory_order_release);
    platform::Log(L"Moogle rider: on foot a seat's Moogle takes its Cait Sith's target where AI allies take the leader's");
}

}  // namespace
bool Install(const platform::GameImage& image) noexcept
{
    const auto test    = platform::FindFunction(image, facts::kRiderIsLeader);
    const auto leader  = platform::FindFunction(image, facts::kResolvePartyLeader);
    const auto vehicle = platform::FindFunction(image, facts::kVehicleRider);
    if (!scopes::leader_answer::Replaced() || !equal_targeting::Installed() || !test || !leader || !vehicle)
    {
        platform::Log(L"Moogle rider: UNAVAILABLE (a check failed); players 2's and 3's Moogle fights as an AI ally's");
        return false;
    }
    g_vehicleRider = reinterpret_cast<VehicleRiderFn>(*vehicle);
    bool placed =
        g_leaderRead.Install(image, facts::kRiderIsLeaderLeaderCall, *leader,
                             reinterpret_cast<std::uintptr_t>(&LeaderRead)) &&
        platform::ReplaceSlot(image, facts::kRiderTargetTick, reinterpret_cast<std::uintptr_t>(&Tick), g_tick);
    for (std::size_t i = 0; placed && i < g_setRider.size(); ++i)
    {
        placed = platform::ReplaceSlot(image, facts::kSetRiderSlots[i],
                                       reinterpret_cast<std::uintptr_t>(kSetRiderWrappers[i]), g_setRider[i]);
    }
    if (!placed)
    {
        Remove();
        platform::Log(L"Moogle rider: UNAVAILABLE (a lever could not be placed); players 2's and 3's Moogle fights as an AI "
                      L"ally's");
        return false;
    }
    platform::Log(L"Moogle rider: a seat's riding Cait Sith counts as the player for his Moogle's behaviour, target and "
                  L"ridden mode");
    InstallLeaderTarget(image);
    return true;
}

void StatusTick() noexcept
{
    if (!g_on.load(std::memory_order_acquire) || !platform::Enabled(platform::Level::Debug) ||
        !g_status.Due(platform::Every::Clock::now()))
    {
        return;
    }
    const std::uint32_t ruleCalls = platform::Take(g_ruleAsks.calls), rulePawns = platform::Take(g_ruleAsks.pawns),
                        ruleMoogles = platform::Take(g_ruleAsks.moogles);
    const std::uint32_t decoCalls = platform::Take(g_decoratorAsks.calls), decoPawns = platform::Take(g_decoratorAsks.pawns),
                        decoMoogles = platform::Take(g_decoratorAsks.moogles);
    if (AnyMoogle() || ruleCalls != 0 || decoCalls != 0)
    {
        platform::LogDebug(L"Moogle rider (10 s): on foot, while a seat's Moogle is out: target rule tries {} (asking AI's "
                           L"pawn found {}, a seat's Moogle {}); leader-target decorator checks {} (pawn found {}, a seat's "
                           L"Moogle {})",
                           ruleCalls, rulePawns, ruleMoogles, decoCalls, decoPawns, decoMoogles);
    }
}

void Remove() noexcept
{
    g_on.store(false, std::memory_order_release);
    // A call crossing a block stays (only its own thread may put it back) and passes through from here on.
    for (platform::CallRedirect* redirect : {&g_leaderTargetRead, &g_targetRule})
    {
        if (redirect->IsInstalled() && !redirect->Crosses() && !redirect->Restore())
        {
            platform::Log(L"Moogle rider: a leader-target call was changed after us; left in place (it passes through)");
        }
    }
    if (!g_leaderTargetDeco.Restore())
    {
        platform::Log(L"Moogle rider: the leader-target decorator's slot was changed after us; left in place (it passes "
                      L"through)");
    }
    if (g_leaderRead.IsInstalled() && !g_leaderRead.Restore())
    {
        platform::Log(L"Moogle rider: the rider test's leader read was changed after us; left in place (it passes "
                      L"through)");
    }
    bool restored = g_tick.Restore();
    for (platform::VTableEntry& entry : g_setRider)
    {
        restored = entry.Restore() && restored;
    }
    if (!restored)
    {
        platform::Log(L"Moogle rider: a slot was changed after us; left in place (it passes through)");
    }
}

}  // namespace lss::battle::moogle_rider
