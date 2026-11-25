#include "world/lift_riders.h"

#include "facts/party.h"
#include "facts/world.h"
#include "platform/call_redirect.h"
#include "platform/guarded.h"
#include "platform/image.h"
#include "platform/log.h"
#include "platform/verified_code.h"
#include "players/actor_fields.h"
#include "players/describe.h"
#include "players/generation.h"
#include "players/object_fields.h"
#include "players/seats.h"
#include "players/unreal_access.h"
#include "world/lift_riders_rules.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace lss::world::lift_riders {

namespace {

namespace rules = lift_riders_rules;

using NamesFn  = void* (*)(void* set, bool includeLeader);
using AddFn    = void* (*)(void* set, std::uint32_t* outId, const void* const* keyAndValue);
using LeaderFn = void* (*)();

// Set at install, then only read.
platform::CallRedirect g_call;
AddFn                  g_add      = nullptr;
LeaderFn               g_leader   = nullptr;
const void*            g_identity = nullptr;  // the game's FTransform::Identity, the value each rider is added with

/// After the game's fill: each playing seat's member on player 1's floor, added by its first tag.
void AddSeatMembers(void* set) noexcept
{
    void* leader = nullptr;
    if (!platform::CallGuarded(g_leader, leader) || leader == nullptr)
    {
        platform::Log(L"lift ride: the party leader could not be read; players 2 and 3 are not carried");
        return;
    }
    const void* const floor    = ReadPointer(leader, facts::kCharacterMovementBase);
    float             oneAt[3] = {};
    const bool        oneRead  = players::unreal::ActorLocation(leader, oneAt);
    for (int seat = 1; seat <= players::kSeatsBuilt; ++seat)
    {
        void* const member = players::generation::Active(seat) ? players::generation::MemberOf(seat) : nullptr;
        float       at[3]  = {};
        if (member == nullptr || member == leader)
        {
            continue;
        }
        if (!oneRead || !players::unreal::ActorLocation(member, at))
        {
            platform::Log(L"lift ride: {}'s {} is not carried: its place or player 1's could not be read", players::SeatName(seat),
                          players::NameOf(member));
            continue;
        }
        const void* const   base    = ReadPointer(member, facts::kCharacterMovementBase);
        const std::uint64_t tag     = players::actor_fields::FirstTag(member);
        const float         flat    = std::hypot(at[0] - oneAt[0], at[1] - oneAt[1]);
        const auto          verdict = rules::Judge(floor, base, flat, at[2] - oneAt[2], tag);
        if (const wchar_t* why = rules::Why(verdict))
        {
            platform::Log(L"lift ride: {}'s {} is not carried: {} (its base {}, player 1's {})", players::SeatName(seat),
                          players::NameOf(member), why, base, floor);
            continue;
        }
        const void* const keyAndValue[2] = {&tag, g_identity};
        std::uint32_t     id             = 0;
        void*             answer         = nullptr;
        if (!platform::CallGuarded(g_add, answer, set, &id, static_cast<const void* const*>(keyAndValue)))
        {
            platform::Log(L"lift ride: adding {}'s {} to the riders FAULTED; it rides on the floor only", players::SeatName(seat),
                          players::NameOf(member));
            continue;
        }
        platform::Log(L"lift ride: {}'s {} added to the lift's riders, as the game adds its own", players::SeatName(seat),
                      players::NameOf(member));
    }
}

void* RiderNames(void* set, bool includeLeader) noexcept
{
    void* const result = reinterpret_cast<NamesFn>(g_call.Original())(set, includeLeader);
    if (includeLeader && set != nullptr && players::generation::OnGameThread() && players::generation::AnyActive())
    {
        AddSeatMembers(set);
    }
    return result;
}

}  // namespace

bool Install(const platform::GameImage& image) noexcept
{
    const auto  names    = platform::FindFunction(image, facts::kLiftRiderNames);
    const auto  add      = platform::FindFunction(image, facts::kNameMapAdd);
    const auto  leader   = platform::FindFunction(image, facts::kResolvePartyLeader);
    const auto  identity = image.Rebase(facts::kIdentityTransform, sizeof(facts::kIdentityTransformValue));
    const auto* value    = identity ? reinterpret_cast<const float*>(*identity) : nullptr;
    const bool  holds    = value != nullptr && std::equal(std::begin(facts::kIdentityTransformValue),
                                                          std::end(facts::kIdentityTransformValue), value);
    if (!names || !add || !leader || !holds)
    {
        platform::Log(L"lift ride: an engine check failed (rider list {}, map add {}, leader {}, identity transform {}); "
                      L"players 2 and 3 ride lifts on the floor only (going up they may fall through)",
                      names ? L"ok" : L"FAILED", add ? L"ok" : L"FAILED", leader ? L"ok" : L"FAILED", holds ? L"ok" : L"FAILED");
        return false;
    }
    g_add      = reinterpret_cast<AddFn>(*add);
    g_leader   = reinterpret_cast<LeaderFn>(*leader);
    g_identity = value;
    if (!g_call.Install(image, facts::kLiftAttachRiderNamesCall, *names, reinterpret_cast<std::uintptr_t>(&RiderNames)))
    {
        platform::Log(L"lift ride: the ride's call of its rider list is not as the research read it; players 2 and 3 ride lifts "
                      L"on the floor only");
        return false;
    }
    platform::Log(L"lift ride: players 2 and 3 standing on player 1's floor at a lift's start are carried with it, as the "
                  L"game's own riders");
    return true;
}

void Remove() noexcept
{
    if (g_call.IsInstalled() && !g_call.Restore())
    {
        platform::Log(L"lift ride: the ride's call was changed after us; left in place (it passes through)");
    }
}

}  // namespace lss::world::lift_riders
