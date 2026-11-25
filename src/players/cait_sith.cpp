#include "players/cait_sith.h"

#include "facts/engine.h"
#include "facts/party.h"
#include "platform/guarded.h"
#include "platform/image.h"
#include "platform/log.h"
#include "platform/verified_code.h"
#include "players/describe.h"
#include "players/generation.h"
#include "players/object_fields.h"
#include "players/seats.h"
#include "players/unreal_access.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace lss::players::cait_sith {

namespace {

using MoogleFn    = void* (*)(const void* character);
using TestFn      = std::uint8_t (*)(const void* object);

// Set once at install.
MoogleFn g_moogleIfOut = nullptr;
TestFn   g_isCaitSith  = nullptr;  // null: no ride state is known (RideState answers kNotCaitSith)
TestFn   g_mounting    = nullptr;
TestFn   g_gettingOff  = nullptr;

/// A seat's member, its Moogle and ride flag as of the last tick (index 0, player 1's, unused). Written on the game
/// thread.
struct SeatMoogleState
{
    std::atomic<const void*> member{nullptr};
    std::atomic<const void*> moogle{nullptr};
    std::atomic<bool>        mounted{false};
};
std::array<SeatMoogleState, kMaxPlayers> g_seats;

}  // namespace

bool Install(const platform::GameImage& image) noexcept
{
    const auto moogle = platform::FindFunction(image, facts::kCaitSithMoogleIfOut);
    if (!moogle)
    {
        platform::Log(L"Cait Sith: the game's Moogle lookup differs; the Moogles of players 2 and 3 are not known as theirs");
        return false;
    }
    g_moogleIfOut       = reinterpret_cast<MoogleFn>(*moogle);
    const auto isCait   = platform::FindFunction(image, facts::kIsCaitSith);
    const auto mounting = platform::FindFunction(image, facts::kRideMounting);
    const auto leaving  = platform::FindFunction(image, facts::kRideGettingOff);
    if (isCait && mounting && leaving)
    {
        g_isCaitSith = reinterpret_cast<TestFn>(*isCait);
        g_mounting   = reinterpret_cast<TestFn>(*mounting);
        g_gettingOff = reinterpret_cast<TestFn>(*leaving);
    }
    else
    {
        platform::Log(L"Cait Sith: the game's ride-state helpers differ; his ride is not answered for players 2 and 3");
    }
    return true;
}

bool RideKnown() noexcept
{
    return g_isCaitSith != nullptr;
}

int RideState(const void* character) noexcept
{
    std::uint8_t isCait = 0;
    if (character == nullptr || g_isCaitSith == nullptr || !platform::CallGuarded(g_isCaitSith, isCait, character) ||
        isCait == 0)
    {
        return kNotCaitSith;
    }
    // The game's own order: mounting, then getting off, then riding while his Moogle is out.
    const void*  states  = ReadPointer(character, facts::kCaitSithRideStates);
    std::uint8_t answer  = 0;
    std::uint8_t out     = 0;
    if (states != nullptr && platform::CallGuarded(g_mounting, answer, states) && answer != 0)
    {
        return kMounting;
    }
    if (states != nullptr && platform::CallGuarded(g_gettingOff, answer, states) && answer != 0)
    {
        return kGettingOff;
    }
    return Read(character, facts::kCaitSithMoogleOut, out) && out != 0 ? kRiding : kNotRiding;
}

void* MoogleOf(const void* character) noexcept
{
    void* moogle = nullptr;
    return character != nullptr && g_moogleIfOut != nullptr && platform::CallGuarded(g_moogleIfOut, moogle, character)
               ? moogle
               : nullptr;
}

namespace {

/// `character` rides `moogle` (its own, out): his ride flag is set and his root is attached to the Moogle (the game
/// attaches it to the Moogle's mesh, not its root). Both, so a mount or a dismount half done (the flag and the
/// attachment change apart) counts as neither.
bool Rides(const void* character, const void* moogle) noexcept
{
    std::uint8_t ride = 0;
    return moogle != nullptr && Read(character, facts::kCaitSithMounted, ride) && ride != 0 &&
           unreal::RootAttachOwner(character) == moogle;
}

}  // namespace

void* MountedMoogleOf(const void* character) noexcept
{
    void* const moogle = MoogleOf(character);
    return Rides(character, moogle) ? moogle : nullptr;
}

void* MovedBody(void* character) noexcept
{
    void* const moogle = MountedMoogleOf(character);
    return moogle != nullptr ? moogle : character;
}

void Tick() noexcept
{
    if (g_moogleIfOut == nullptr || !generation::OnGameThread())
    {
        return;
    }
    for (int seat = 1; seat <= kSeatsBuilt; ++seat)
    {
        SeatMoogleState& state      = g_seats[static_cast<std::size_t>(seat)];
        const void*      member     = generation::Active(seat) ? generation::MemberOf(seat) : nullptr;
        const void*      moogle     = MoogleOf(member);
        const bool       mounted    = Rides(member, moogle);
        state.member.store(member);  // before the Moogle: a reader that finds the Moogle finds its member
        const void*      was        = state.moogle.exchange(moogle);
        const bool       wasMounted = state.mounted.exchange(mounted);
        if (was == moogle && wasMounted == mounted)
        {
            continue;
        }
        if (member == nullptr)
        {
            platform::Log(L"Cait Sith: {} no longer plays him (left or changed members)", SeatName(seat));
            continue;
        }
        platform::Log(L"Cait Sith: {}'s {} {} (Moogle {})", SeatName(seat), NameOf(member),
                      moogle == nullptr ? L"has no Moogle out" : mounted ? L"rides his Moogle" : L"has his Moogle out, on foot",
                      moogle);
    }
}

const void* SeatMoogle(int seat) noexcept
{
    return SeatIndex(seat) ? g_seats[static_cast<std::size_t>(seat)].moogle.load() : nullptr;
}

bool SeatMounted(int seat) noexcept
{
    return SeatIndex(seat) && g_seats[static_cast<std::size_t>(seat)].mounted.load();
}

const void* SeatMoogleOwner(const void* moogle) noexcept
{
    for (int seat = 1; moogle != nullptr && seat < kMaxPlayers; ++seat)
    {
        const SeatMoogleState& state = g_seats[static_cast<std::size_t>(seat)];
        if (state.moogle.load() == moogle)
        {
            return state.member.load();
        }
    }
    return nullptr;
}

int SeatOfBody(const void* actor) noexcept
{
    if (const int seat = generation::SeatOfMember(actor); seat >= 0 || actor == nullptr)
    {
        return seat;
    }
    for (int seat = 1; seat < kMaxPlayers; ++seat)
    {
        if (g_seats[static_cast<std::size_t>(seat)].moogle.load() == actor)
        {
            return seat;
        }
    }
    return -1;
}

}  // namespace lss::players::cait_sith
