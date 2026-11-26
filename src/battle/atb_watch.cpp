#include "battle/atb_watch.h"

#include "facts/party.h"
#include "platform/guarded.h"
#include "platform/image.h"
#include "platform/log.h"
#include "platform/verified_code.h"
#include "platform/vtable_entry.h"
#include "players/actor_fields.h"
#include "players/cait_sith.h"
#include "players/describe.h"
#include "players/game_globals.h"
#include "players/generation.h"
#include "players/object_fields.h"
#include "players/seats.h"

#include <intrin.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>

namespace lss::battle::atb_watch {

namespace {

using Clock         = std::chrono::steady_clock;
using ComponentOfFn = void* (*)(const void* character);
using AddFn         = std::uint64_t (*)(void* component, float amount, std::uint64_t a3, std::uint64_t force);
using FloatFn       = float (*)(void* status);

constexpr auto  kStall = std::chrono::seconds(3);
constexpr auto  kEvery = std::chrono::seconds(1);
constexpr float kRose  = 0.001f;  // a smaller change is no change

// Set at install.
ComponentOfFn         g_componentOf    = nullptr;
platform::VTableEntry g_add;
std::uintptr_t        g_timeGainReturn = 0;
std::atomic<bool>     g_on{false};

std::atomic<std::uint32_t> g_offThread{0};  // AddATB calls seen off the game thread (not read there)

/// Gains counted by the AddATB wrapper. Game thread.
struct Gains
{
    std::uint32_t calls = 0, timeCalls = 0, refused = 0;
    float         asked = 0.0f, rose = 0.0f;
};

/// A player's member's gauge between ticks (index: the player's seat, 0 player 1). Game thread.
struct PlayerWatch
{
    const void*       character = nullptr;
    void*             component = nullptr;  // this tick's: the wrapper matches gains to the player by it
    float             value     = 0.0f;
    float             max       = 0.0f;
    Clock::time_point lastRise{};
    Clock::time_point summaryAt{};
    bool              stalled = false;
    Gains             second;  // since the last summary
    Gains             stall;   // since the value last rose or fell
};
std::array<PlayerWatch, players::kMaxPlayers> g_players;

/// The value or the maximum (its status object's slot `slot`) of `component`'s ATB into `out`: false when unreadable.
bool StatusFloat(void* component, std::uint32_t slot, float& out) noexcept
{
    void* const status = ReadPointer(component, facts::kAtbStatus);
    void* const table  = status != nullptr ? ReadPointer(status, 0) : nullptr;
    const auto  fn     = table != nullptr ? reinterpret_cast<FloatFn>(ReadPointer(table, slot)) : nullptr;
    return fn != nullptr && platform::CallGuarded(fn, out, status);
}

void* ComponentOf(const void* character) noexcept
{
    void* component = nullptr;
    return character != nullptr && platform::CallGuarded(g_componentOf, component, character) ? component : nullptr;
}

std::uint64_t AddAtb(void* component, float amount, std::uint64_t a3, std::uint64_t force) noexcept
{
    const auto original = reinterpret_cast<AddFn>(g_add.Original());
    if (!g_on.load(std::memory_order_acquire) || component == nullptr)
    {
        return original(component, amount, a3, force);
    }
    if (!players::generation::OnGameThread())
    {
        g_offThread.fetch_add(1, std::memory_order_relaxed);
        return original(component, amount, a3, force);
    }
    PlayerWatch* watch = nullptr;
    for (PlayerWatch& candidate : g_players)
    {
        if (candidate.component == component)
        {
            watch = &candidate;
            break;
        }
    }
    if (watch == nullptr)
    {
        return original(component, amount, a3, force);
    }
    const bool   byTime = reinterpret_cast<std::uintptr_t>(_ReturnAddress()) == g_timeGainReturn;
    float        before = 0.0f;
    float        after  = 0.0f;
    const bool   read   = StatusFloat(component, facts::kAtbStatusValueSlot, before);
    const auto   result = original(component, amount, a3, force);
    const float  rose   = read && StatusFloat(component, facts::kAtbStatusValueSlot, after) ? after - before : 0.0f;
    for (Gains* gains : {&watch->second, &watch->stall})
    {
        ++gains->calls;
        gains->timeCalls += byTime ? 1 : 0;
        gains->refused += amount > 0.0f && rose <= 0.0f ? 1 : 0;
        gains->asked += amount;
        gains->rose += rose;
    }
    return result;
}

/// The character `player` plays now (player 1's pawn, a seat's member while its player is in), or null.
const void* CharacterOf(int player) noexcept
{
    if (player == 0)
    {
        return players::actor_fields::Pawn(players::generation::PlayerOneController());
    }
    return players::generation::Active(player) ? players::generation::MemberOf(player) : nullptr;
}

/// The game's reasons a gain may be refused or the time gain stopped, for the stall line.
std::wstring Gates(const void* character, const void* component)
{
    void* const gameState =
        players::actor_fields::RootGameState(players::game_globals::Object(players::game_globals::Global::GameRoot));
    std::wstring text = std::format(
        L"battle flag {}, freeze byte {}, control state {}, time-gain freeze counts {} {}",
        ReadField<std::uint8_t>(component, facts::kAtbBattleFlag), ReadField<std::uint8_t>(component, facts::kAtbFreeze),
        ReadField<std::uint8_t>(players::actor_fields::ControlHolder(character), facts::kCharCtrlHolderState),
        ReadField<std::int32_t>(gameState, facts::kAtbFreezeCountA), ReadField<std::int32_t>(gameState, facts::kAtbFreezeCountB));
    if (const void* const moogle = players::cait_sith::MoogleOf(character); moogle != nullptr)
    {
        text += std::format(L"; Cait Sith {}, his Moogle's control state {}",
                            players::cait_sith::MountedMoogleOf(character) != nullptr ? L"rides his Moogle" : L"on foot",
                            ReadField<std::uint8_t>(players::actor_fields::ControlHolder(moogle), facts::kCharCtrlHolderState));
    }
    return text;
}

void Watch(int player, Clock::time_point now) noexcept
{
    PlayerWatch&      watch     = g_players[static_cast<std::size_t>(player)];
    const void* const character = CharacterOf(player);
    void* const       component = ComponentOf(character);
    float             value     = 0.0f;
    float             max       = 0.0f;
    if (component == nullptr || ReadField<std::uint8_t>(component, facts::kAtbBattleFlag) == 0 ||
        !StatusFloat(component, facts::kAtbStatusValueSlot, value) || !StatusFloat(component, facts::kAtbStatusMaxSlot, max))
    {
        watch = PlayerWatch{};  // out of a fight: the next one starts fresh
        return;
    }
    if (component != watch.component || character != watch.character)
    {
        watch           = PlayerWatch{};
        watch.character = character;
        watch.component = component;
        watch.value     = value;
        watch.max       = max;
        watch.lastRise  = now;
        watch.summaryAt = now;
        return;
    }
    const wchar_t* const who    = players::SeatName(player);
    const bool           rose   = value > watch.value + kRose;
    const bool           spent  = value < watch.value - kRose;
    const float          stood  = std::chrono::duration<float>(now - watch.lastRise).count();
    const bool           ended  = watch.stalled && (rose || spent);
    const bool           starts = !watch.stalled && !rose && !spent && value < max - kRose && now - watch.lastRise >= kStall;
    try
    {
        if (ended)
        {
            platform::Log(L"ATB: {}'s {} {} after standing {:.1f} s ({:.0f} of {:.0f})", who, players::NameOf(character),
                          rose ? L"rises again" : L"is spent", stood, value, max);
        }
        if (starts)
        {
            platform::Log(L"ATB: {}'s {} has not risen for 3 s at {:.0f} of {:.0f}: {} gain(s) asked in that time ({} by "
                          L"time; {:.1f} asked, {:.1f} risen, {} refused); {}",
                          who, players::NameOf(character), value, max, watch.stall.calls, watch.stall.timeCalls,
                          watch.stall.asked, watch.stall.rose, watch.stall.refused, Gates(character, component));
        }
        if (platform::Enabled(platform::Level::Debug) && now - watch.summaryAt >= kEvery)
        {
            platform::LogDebug(L"ATB (1 s): {}'s {} {:.0f} of {:.0f}; gains {} ({} by time; {:.1f} asked, {:.1f} risen, "
                               L"{} refused); AddATB calls off the game thread so far {}",
                               who, players::NameOf(character), value, max, watch.second.calls, watch.second.timeCalls,
                               watch.second.asked, watch.second.rose, watch.second.refused,
                               g_offThread.load(std::memory_order_relaxed));
        }
    }
    catch (...)
    {
    }
    if (rose || spent)
    {
        watch.stalled  = false;
        watch.lastRise = now;  // after a spend the wait counts from here
        watch.stall    = Gains{};
    }
    watch.stalled = watch.stalled || starts;
    if (now - watch.summaryAt >= kEvery)
    {
        watch.second    = Gains{};
        watch.summaryAt = now;
    }
    watch.value = value;
    watch.max   = max;
}

}  // namespace

bool Install(const platform::GameImage& image) noexcept
{
    const auto getter     = platform::FindFunction(image, facts::kBattlePlayerComponentOf);
    const auto timeReturn = image.Rebase(facts::kAtbTimeGainReturn);
    if (!getter || !timeReturn ||
        !platform::ReplaceSlot(image, facts::kAddAtb, reinterpret_cast<std::uintptr_t>(&AddAtb), g_add))
    {
        platform::Log(L"ATB watch: UNAVAILABLE (a check failed); the members' ATB is not logged");
        return false;
    }
    g_componentOf    = reinterpret_cast<ComponentOfFn>(*getter);
    g_timeGainReturn = *timeReturn;
    g_on.store(true, std::memory_order_release);
    platform::Log(L"ATB watch: each player's member's ATB in a fight logged (a gauge standing 3 s below its maximum at "
                  L"Info with the game's refusal reasons, a summary each second at Debug)");
    return true;
}

void Remove() noexcept
{
    g_on.store(false, std::memory_order_release);
    if (!g_add.Restore())
    {
        platform::Log(L"ATB watch: the AddATB slot was changed after us; left in place (it passes through)");
    }
}

void Tick() noexcept
{
    if (!g_on.load(std::memory_order_acquire) || !players::generation::OnGameThread())
    {
        return;
    }
    const Clock::time_point now = Clock::now();
    for (int player = 0; player <= players::kSeatsBuilt; ++player)
    {
        Watch(player, now);
    }
}

}  // namespace lss::battle::atb_watch
