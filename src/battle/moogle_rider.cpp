#include "battle/moogle_rider.h"

#include "battle/equal_targeting.h"
#include "facts/party.h"
#include "platform/call_redirect.h"
#include "platform/guarded.h"
#include "platform/image.h"
#include "platform/log.h"
#include "platform/verified_code.h"
#include "platform/vtable_entry.h"
#include "players/cait_sith.h"
#include "players/generation.h"
#include "players/object_fields.h"
#include "players/seats.h"
#include "scopes/leader_answer.h"
#include "scopes/thread_hold.h"

#include <array>
#include <atomic>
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

// Set at install.
platform::CallRedirect                                              g_leaderRead;
platform::VTableEntry                                               g_tick;
std::array<platform::VTableEntry, std::size(facts::kSetRiderSlots)> g_setRider;
VehicleRiderFn                                                      g_vehicleRider = nullptr;

/// What a lever answered for a seat, said once per seat (Debug), by kind.
enum Kind
{
    kRiderIsLeader,
    kRiderTarget,
    kRidden,
    kKinds,
};
constexpr const wchar_t* kKindText[kKinds] = {L"its rider counts as the player for its behaviour",
                                              L"it follows its rider's target",
                                              L"its ridden mode starts as for the player's"};
std::array<std::array<std::atomic<bool>, players::kMaxPlayers>, kKinds> g_said{};

void SayOnce(Kind kind, int seat) noexcept
{
    if (platform::Enabled(platform::Level::Debug) &&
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
    return true;
}

void Remove() noexcept
{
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
