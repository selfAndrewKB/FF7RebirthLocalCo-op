#include "battle/moogle_watch.h"

#include "battle/equal_targeting.h"
#include "battle/lock_on.h"
#include "facts/party.h"
#include "platform/call_redirect.h"
#include "platform/entry_redirect.h"
#include "platform/image.h"
#include "platform/log.h"
#include "platform/verified_code.h"
#include "platform/vtable_entry.h"
#include "players/cait_sith.h"
#include "players/generation.h"
#include "players/object_fields.h"
#include "players/seats.h"
#include "players/weak_object.h"
#include "scopes/primary_controller.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <string>
#include <utility>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

namespace lss::battle::moogle_watch {

namespace {

using OpenFn      = std::uint8_t (*)(void* reels, void* a2, void* a3, std::uint8_t a4, std::uint8_t a5,
                                std::uint8_t ownerType);
using FocusFn     = std::uintptr_t (*)(void* reels, std::uint8_t push);
using DodgeStepFn = void (*)(void* component, void* a2);

constexpr std::size_t kFocusSites = std::size(facts::kReelsFocusCalls);

// Set at install.
platform::EntryRedirect                         g_open;
std::array<platform::CallRedirect, kFocusSites> g_focus;
platform::VTableEntry                           g_dodgeStep;
std::atomic<bool>                               g_on{false};  // off: every lever forwards without a line

/// A reels' line is written: the watch is on, Debug is on, and this is the game thread (the primary scope is its).
bool ReelsLine() noexcept
{
    return g_on.load(std::memory_order_acquire) && platform::Enabled(platform::Level::Debug) &&
           players::generation::OnGameThread();
}

/// The player whose member has player type `type` this frame (0 player 1, s a seat), or -1.
int PlayerOfType(int type) noexcept
{
    const auto types = equal_targeting::Types();
    for (int player = 0; types && player < players::kMaxPlayers; ++player)
    {
        if (types->Has(player) && types->type[player] == type)
        {
            return player;
        }
    }
    return -1;
}

std::uint8_t Open(void* reels, void* a2, void* a3, std::uint8_t a4, std::uint8_t a5, std::uint8_t ownerType) noexcept
{
    if (ReelsLine())
    {
        const auto types = equal_targeting::Types();
        const int  owner = PlayerOfType(ownerType);
        platform::LogDebug(L"Moogle watch: Lucky Slots' reels open for type {} ({}); player 1's type {}; primary scope "
                           L"open for {}",
                           ownerType, owner >= 0 ? players::SeatName(owner) : L"no player",
                           types && types->Has(0) ? types->type[0] : -1, scopes::primary_controller::OpenSeat());
    }
    return reinterpret_cast<OpenFn>(g_open.Original())(reels, a2, a3, a4, a5, ownerType);
}

template <std::size_t I>
std::uintptr_t Focus(void* reels, std::uint8_t push) noexcept
{
    if (ReelsLine())
    {
        platform::LogDebug(L"Moogle watch: Lucky Slots' reels {} their focus layer (call site {} of {}); primary scope "
                           L"open for {}",
                           push != 0 ? L"push" : L"pop", I + 1, kFocusSites, scopes::primary_controller::OpenSeat());
    }
    return reinterpret_cast<FocusFn>(g_focus[I].Original())(reels, push);
}

template <std::size_t... I>
constexpr std::array<FocusFn, kFocusSites> FocusWrappers(std::index_sequence<I...>) noexcept
{
    return {&Focus<I>...};
}
constexpr auto kFocusWrappers = FocusWrappers(std::make_index_sequence<kFocusSites>{});

void DodgeStep(void* component, void* a2) noexcept
{
    if (g_on.load(std::memory_order_acquire) && platform::Enabled(platform::Level::Debug))
    {
        const bool  game   = players::generation::OnGameThread();
        const void* owner  = game ? players::weak_object::ObjectOf(
                                       ReadField<std::uint64_t>(component, facts::kFatMoogleComponentOwner))
                                  : nullptr;
        const int   seat   = owner != nullptr ? players::generation::SeatOfMember(owner) : -1;
        const bool  seated = seat >= 1;
        const std::wstring thread = std::to_wstring(GetCurrentThreadId());
        const std::wstring whose  = seated             ? std::wstring(players::SeatName(seat))
                                    : !game            ? L"owner not resolved (thread " + thread + L")"
                                    : owner != nullptr ? std::wstring(L"not a seat's")
                                                       : std::wstring(L"no owner");
        platform::LogDebug(L"Moogle watch: a Moogle's dodge step: {}{}; player 1's lock byte {}; the seat's own lock {}",
                           whose, seated && players::cait_sith::SeatMounted(seat) ? L", ridden" : L"",
                           lock_on::Locked(0) ? 1 : 0, seated ? (lock_on::Locked(seat) ? L"1" : L"0") : L"-");
    }
    reinterpret_cast<DodgeStepFn>(g_dodgeStep.Original())(component, a2);
}

}  // namespace

void Install(const platform::GameImage& image) noexcept
{
    const auto open  = platform::FindFunction(image, facts::kReelsOpen);
    const auto focus = platform::FindFunction(image, facts::kReelsFocus);
    const auto first = std::span(facts::kReelsOpenBytes).first(facts::kReelsOpenFirst);
    const bool opens = open && g_open.Install(*open, image.EntryInstruction(facts::kReelsOpen.address, first),
                                              reinterpret_cast<std::uintptr_t>(&Open));
    // One of the focus calls crosses a block: placed from this thread, before any world exists (no thread at it).
    std::size_t focused = 0;
    for (std::size_t i = 0; focus && i < kFocusSites; ++i)
    {
        const auto site = image.Rebase(facts::kReelsFocusCalls[i], 5);
        if (site && g_focus[i].InstallFromOwnThread(*site, *focus, reinterpret_cast<std::uintptr_t>(kFocusWrappers[i])))
        {
            ++focused;
        }
    }
    const bool steps =
        platform::ReplaceSlot(image, facts::kMoogleDodgeStep, reinterpret_cast<std::uintptr_t>(&DodgeStep), g_dodgeStep);
    g_on.store(true, std::memory_order_release);
    platform::Log(L"Moogle watch: Lucky Slots' reel opens {}, their focus calls {} of {}, the Moogle's dodge steps {} "
                  L"(Debug lines only)",
                  opens ? L"logged" : L"NOT logged", focused, kFocusSites, steps ? L"logged" : L"NOT logged");
}

void Remove() noexcept
{
    g_on.store(false, std::memory_order_release);
    if (g_open.IsInstalled() && !g_open.Restore())
    {
        platform::Log(L"Moogle watch: the reels' open was changed after us; left in place (it passes through)");
    }
    // A focus call crossing a block stays (only its own thread may put it back): it forwards without a line.
    for (platform::CallRedirect& call : g_focus)
    {
        if (call.IsInstalled() && !call.Crosses() && !call.Restore())
        {
            platform::Log(L"Moogle watch: a reel focus call was changed after us; left in place (it passes through)");
        }
    }
    if (!g_dodgeStep.Restore())
    {
        platform::Log(L"Moogle watch: the dodge-step slot was changed after us; left in place (it passes through)");
    }
}

}  // namespace lss::battle::moogle_watch
