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

using MoogleFn = void* (*)(const void* character);

MoogleFn g_moogleIfOut = nullptr;  // set once at install

/// A seat's Moogle and ride flag as of the last tick (index 0, player 1's, unused). Written on the game thread.
struct SeatMoogleState
{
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
    g_moogleIfOut = reinterpret_cast<MoogleFn>(*moogle);
    return true;
}

void* MoogleOf(const void* character) noexcept
{
    void* moogle = nullptr;
    return character != nullptr && g_moogleIfOut != nullptr && platform::CallGuarded(g_moogleIfOut, moogle, character)
               ? moogle
               : nullptr;
}

namespace {

/// `character` rides `moogle` (its own, out): his ride flag is set and his root is attached to the Moogle's. Both,
/// so a mount or a dismount half done (the flag and the attachment change apart) counts as neither.
bool Rides(const void* character, const void* moogle) noexcept
{
    std::uint8_t ride = 0;
    return moogle != nullptr && Read(character, facts::kCaitSithMounted, ride) && ride != 0 &&
           unreal::RootAttachParent(character) == unreal::RootOf(moogle);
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
        SeatMoogleState& state  = g_seats[static_cast<std::size_t>(seat)];
        const void*      member = generation::Active(seat) ? generation::MemberOf(seat) : nullptr;
        const void*      moogle     = MoogleOf(member);
        const bool       mounted    = Rides(member, moogle);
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
