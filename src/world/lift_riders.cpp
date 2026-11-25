#include "world/lift_riders.h"

#include "facts/party.h"
#include "facts/world.h"
#include "platform/call_redirect.h"
#include "platform/guarded.h"
#include "platform/image.h"
#include "platform/log.h"
#include "platform/sparse_array.h"
#include "platform/verified_code.h"
#include "players/actor_fields.h"
#include "players/cait_sith.h"
#include "players/describe.h"
#include "players/generation.h"
#include "players/object_fields.h"
#include "players/seats.h"
#include "players/unreal_access.h"
#include "session/party_member.h"
#include "world/lift_riders_rules.h"
#include "world/party_warp.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <string>

namespace lss::world::lift_riders {

namespace {

namespace rules = lift_riders_rules;

using PhaseZeroFn = std::int32_t (*)(void* cmd);
using NamesFn     = void* (*)(void* set, bool includeLeader);
using AddFn       = void* (*)(void* set, std::uint32_t* outId, const void* const* keyAndValue);
using WalkFn      = bool (*)(std::uint64_t key, std::uint8_t brain, void* desc);
using WarpFn      = bool (*)(bool unused, void* actor, const float* rotator, const float* feet);
using RotatorFn   = float* (*)(const float* quat, float* out);
using ResolveFn   = void* (*)(const void* handle);
using LeaderFn    = void* (*)();

// Set at install, then only read.
platform::CallRedirect g_phaseZero;  // the tick's call of the ride's first step
platform::CallRedirect g_slotNames;  // the first step's call of the builder: the slots
platform::CallRedirect g_slotWalk;   // the first step's walk request per slot
platform::CallRedirect g_riderNames; // the attach's call of the builder: the carry
AddFn                  g_add          = nullptr;
WarpFn                 g_warp         = nullptr;
RotatorFn              g_rotator      = nullptr;
ResolveFn              g_resolve      = nullptr;
LeaderFn               g_leader       = nullptr;
std::uintptr_t         g_handleVTable = 0;
const void*            g_identity     = nullptr;  // the game's FTransform::Identity, the value each name is added with
std::atomic<bool>      g_on{false};  // off: every redirect passes through (the crossing calls stay placed after Remove)

/// A player's character the ride boards: seat 0 is player 1.
struct Boarder
{
    int           seat      = 0;
    void*         character = nullptr;
    std::uint64_t tag       = 0;
};

/// The ride being started, from its first step to its attach. The game runs one lift command at a time, and the attach
/// follows its own first step, so the attach's call reads what that step boarded. Game thread.
struct Ride
{
    const void*                               liftMesh = nullptr;
    std::array<Boarder, players::kMaxPlayers> boarders{};
    int                                       count    = 0;
    bool                                      slotting = false;  // inside the first step
    platform::Level                           level    = platform::Level::Info;  // Debug on a retried step
};
static_assert(players::kSeatsBuilt + 1 <= players::kMaxPlayers, "every seat and player 1 board at once");
Ride        g_ride;
const void* g_announced = nullptr;  // the command whose first step was logged at Info, until it makes its slots

/// The boarder's player and character for a log line (players::Who names seats only, not player 1).
std::wstring Who(const Boarder& boarder)
{
    return std::wstring(players::SeatName(boarder.seat)) + L"'s " + players::NameOf(boarder.character);
}

const Boarder* BoarderOf(std::uint64_t tag) noexcept
{
    const auto end = g_ride.boarders.begin() + g_ride.count;
    const auto it  = std::find_if(g_ride.boarders.begin(), end, [tag](const Boarder& b) { return b.tag == tag; });
    return it == end ? nullptr : &*it;
}

/// The command's lift mesh, found as the first step finds the lift; null when it does not resolve.
const void* LiftMesh(const void* cmd) noexcept
{
    alignas(16) std::byte handle[facts::kLiftHandleSize] = {};
    std::memcpy(handle, &g_handleVTable, sizeof(g_handleVTable));
    if (!platform::CopyGuarded(handle + facts::kLiftHandleRow, static_cast<const std::byte*>(cmd) + facts::kLiftCmdRow,
                               facts::kLiftRowSize) ||
        !platform::CopyGuarded(handle + facts::kLiftHandleRowFlag, static_cast<const std::byte*>(cmd) + facts::kLiftCmdRowFlag,
                               1))
    {
        return nullptr;
    }
    void* lift = nullptr;
    if (!platform::CallGuarded(g_resolve, lift, static_cast<const void*>(handle)) || lift == nullptr)
    {
        return nullptr;
    }
    return ReadPointer(lift, facts::kLiftMesh);
}

/// What boarding needs to know of `character` at the ride's start.
rules::Member Describe(void* character, void* playerController) noexcept
{
    return rules::Member{
        .tag           = players::actor_fields::FirstTag(character),
        .heldByStory   = playerController != nullptr && players::actor_fields::Controller(character) != playerController,
        .inFieldAction = party_warp::InFieldAction(character),
        .attached      = players::unreal::RootAttachParent(character) != nullptr,
        .onOwnPartner  = players::cait_sith::MountedMoogleOf(character) != nullptr,
    };
}

/// Before the game's first step: who the ride boards, logged.
void Prepare(const void* cmd) noexcept
{
    void* leader = nullptr;
    if (!platform::CallGuarded(g_leader, leader) || leader == nullptr)
    {
        platform::LogAt(g_ride.level, L"lift ride: the party leader could not be read; nobody is boarded (players 2 and 3 are "
                        L"not carried)");
        return;
    }
    g_ride.liftMesh = LiftMesh(cmd);
    for (int seat = 1; seat <= players::kSeatsBuilt; ++seat)
    {
        void* const member = players::generation::Active(seat) ? players::generation::MemberOf(seat) : nullptr;
        if (member == nullptr || member == leader)
        {
            continue;
        }
        const rules::Member described = Describe(member, players::generation::ControllerOf(seat));
        const Boarder       boarder{seat, member, described.tag};
        if (const wchar_t* why = rules::Refusal(described))
        {
            platform::LogAt(g_ride.level, L"lift ride: {} is not boarded: {}; it is not carried either", Who(boarder), why);
            continue;
        }
        g_ride.boarders[g_ride.count++] = boarder;
    }
    const void* const leaderBase = ReadPointer(leader, facts::kCharacterMovementBase);
    const Boarder     one{0, leader, 0};
    switch (rules::JudgeLeader(g_ride.liftMesh, leaderBase))
    {
        case rules::Leader::Aboard:
            platform::LogAt(g_ride.level, L"lift ride: {} stands on the lift; left as in single player", Who(one));
            break;
        case rules::Leader::NoLift:
            platform::LogAt(g_ride.level, L"lift ride: the lift's mesh did not resolve; {} is left as in single player (its "
                            L"base {})", Who(one), leaderBase);
            break;
        case rules::Leader::Board:
        {
            const rules::Member described = Describe(leader, nullptr);
            if (const wchar_t* why = rules::Refusal(described))
            {
                platform::LogAt(g_ride.level, L"lift ride: {} stands off the lift (its base {}, the lift's {}) but is not "
                                L"boarded: {}", Who(one), leaderBase, g_ride.liftMesh, why);
                break;
            }
            platform::LogAt(g_ride.level, L"lift ride: {} stands off the lift (its base {}, the lift's {}); boarded with the "
                            L"seats", Who(one), leaderBase, g_ride.liftMesh);
            g_ride.boarders[g_ride.count++] = {0, leader, described.tag};
            break;
        }
    }
}

/// After the game's first step made the slots: each boarder off its slot is warped onto it, as phase 1 warps a
/// straggler.
void WarpBoarders(const void* cmd) noexcept
{
    std::array<bool, players::kMaxPlayers> slotted{};
    platform::ForEachSparseElement(reinterpret_cast<std::uintptr_t>(cmd) + facts::kLiftCmdSlots, facts::kLiftSlotElement,
                                   [&slotted](std::uintptr_t element) {
        std::uint64_t key = 0;
        if (!platform::CopyGuarded(&key, reinterpret_cast<const void*>(element), sizeof(key)))
        {
            return true;
        }
        const Boarder* const boarder = BoarderOf(key);
        if (boarder == nullptr)
        {
            return true;
        }
        slotted[static_cast<std::size_t>(boarder - g_ride.boarders.data())] = true;
        // A riding Cait Sith stands on his Moogle: its feet are the ones on the floor. The game's warp of him moves the
        // Moogle (his own warp hands it on while he rides), so he is still the one warped, as the game warps its own.
        void* const       body    = players::cait_sith::MovedBody(boarder->character);
        alignas(16) float quat[4] = {};
        alignas(16) float slot[4] = {};
        float             feet[3] = {};
        if (!platform::CopyGuarded(quat, reinterpret_cast<const void*>(element + facts::kLiftSlotRotation), sizeof(quat)) ||
            !platform::CopyGuarded(slot, reinterpret_cast<const void*>(element + facts::kLiftSlotLocation), sizeof(slot)) ||
            !session::party_member::FeetLocation(body, feet))
        {
            platform::Log(L"lift ride: {}'s slot or feet could not be read; not warped (the game's own straggler warp may still "
                          L"board it)", Who(*boarder));
            return true;
        }
        const float away = rules::DistanceCm(feet, slot);
        if (!std::isfinite(away))
        {
            platform::Log(L"lift ride: {}'s slot or feet read as no number; not warped (the game's own straggler warp may "
                          L"still board it)", Who(*boarder));
            return true;
        }
        if (!rules::OffSlot(feet, slot))
        {
            platform::Log(L"lift ride: {} is already on its slot ({:.0f} cm from it); not warped", Who(*boarder), away);
            return true;
        }
        alignas(16) float rotator[4] = {};
        float*            made       = nullptr;
        const bool        ran        = platform::CallGuarded(g_rotator, made, static_cast<const float*>(quat),
                                                             static_cast<float*>(rotator));
        if (!ran || made == nullptr)
        {
            platform::Log(L"lift ride: {}'s slot rotation could not be made into a rotator ({}); not warped", Who(*boarder),
                          ran ? std::wstring(L"no answer") : platform::DescribeFault(platform::LastFault()).text);
            return true;
        }
        bool warped = false;
        if (!platform::CallGuarded(g_warp, warped, false, boarder->character, static_cast<const float*>(rotator),
                                   static_cast<const float*>(slot)))
        {
            platform::Log(L"lift ride: {}'s warp onto its slot, {:.1f} m away, FAULTED ({})", Who(*boarder), away / 100.0f,
                          platform::DescribeFault(platform::LastFault()).text);
            return true;
        }
        float       after[3] = {};
        const float now      = session::party_member::FeetLocation(body, after) ? rules::DistanceCm(after, slot) : NAN;
        platform::Log(L"lift ride: {}'s warp onto its slot, {:.1f} m away: {} (now {} cm from it{})", Who(*boarder),
                      away / 100.0f, warped ? L"moved" : L"the game answered no move",
                      std::isfinite(now) ? std::to_wstring(std::lround(now)) : std::wstring(L"?"),
                      body != boarder->character ? L", on his Moogle" : L"");
        return true;
    });
    for (int i = 0; i < g_ride.count; ++i)
    {
        if (!slotted[static_cast<std::size_t>(i)])
        {
            platform::Log(L"lift ride: {} is not among the ride's slots; not warped", Who(g_ride.boarders[i]));
        }
    }
}

/// The tick's call of the ride's first step.
std::int32_t PhaseZero(void* cmd) noexcept
{
    const auto original = reinterpret_cast<PhaseZeroFn>(g_phaseZero.Original());
    if (!g_on.load(std::memory_order_acquire) || !players::generation::OnGameThread())
    {
        return original(cmd);
    }
    g_ride = Ride{};  // a new ride (or the step retried)
    if (cmd == nullptr || !players::generation::AnyActive())
    {
        return original(cmd);
    }
    // The step returns without slots while the lift does not resolve and runs again next tick: said once at Info.
    g_ride.level = g_announced == cmd ? platform::Level::Debug : platform::Level::Info;
    g_announced  = cmd;
    Prepare(cmd);
    g_ride.slotting          = g_ride.count > 0;
    const std::int32_t result = original(cmd);
    g_ride.slotting          = false;
    std::uint8_t phase       = 0;
    const bool   slotsMade   = Read(cmd, facts::kLiftCmdPhase, phase) && phase == facts::kLiftSlotsPhase;
    if (slotsMade)
    {
        g_announced = nullptr;  // the step is over: a later ride at this command's address is announced afresh
    }
    if (g_ride.count == 0)
    {
        return result;
    }
    if (!slotsMade)
    {
        platform::LogDebug(L"lift ride: the first step made no slots this tick (phase {}: the lift or its exit did not "
                           L"resolve); the game runs it again next tick, and the boarding with it", phase);
        return result;
    }
    WarpBoarders(cmd);
    return result;
}

/// The boarder is still its player's character (a seat may have left, or the leader changed, since the first step).
bool Current(const Boarder& boarder) noexcept
{
    void* leader = nullptr;
    return boarder.seat == 0 ? platform::CallGuarded(g_leader, leader) && leader == boarder.character
                             : players::generation::Active(boarder.seat) &&
                                   players::generation::MemberOf(boarder.seat) == boarder.character;
}

/// Adds each boarder (`withLeader`: player 1's too) to the builder's set, as the builder adds a follower.
void AddBoarders(void* set, bool withLeader, const wchar_t* what) noexcept
{
    for (int i = 0; i < g_ride.count; ++i)
    {
        const Boarder& boarder = g_ride.boarders[i];
        if (boarder.seat == 0 && !withLeader)
        {
            continue;
        }
        if (!Current(boarder))
        {
            platform::Log(L"lift ride: {} no longer plays that character; not added to the {}",
                          players::SeatName(boarder.seat), what);
            continue;
        }
        const void* const keyAndValue[2] = {&boarder.tag, g_identity};
        std::uint32_t     id             = 0;
        void*             answer         = nullptr;
        if (!platform::CallGuarded(g_add, answer, set, &id, static_cast<const void* const*>(keyAndValue)))
        {
            platform::Log(L"lift ride: adding {} to the {} FAULTED", Who(boarder), what);
            continue;
        }
        platform::LogAt(g_ride.level, L"lift ride: {} added to the {} (its base {}, the lift's {})", Who(boarder), what,
                        ReadPointer(boarder.character, facts::kCharacterMovementBase), g_ride.liftMesh);
    }
}

/// The first step's call of the builder: the boarders get slots, computed by the game.
void* SlotNames(void* set, bool includeLeader) noexcept
{
    void* const result = reinterpret_cast<NamesFn>(g_slotNames.Original())(set, includeLeader);
    if (g_ride.slotting && set != nullptr && players::generation::OnGameThread())
    {
        AddBoarders(set, true, L"lift's slots");
    }
    return result;
}

/// The first step's walk request per slot: a boarder is a player's, so it is warped instead of asked to walk.
bool SlotWalk(std::uint64_t key, std::uint8_t brain, void* desc) noexcept
{
    if (g_ride.slotting && players::generation::OnGameThread())
    {
        if (const Boarder* const boarder = BoarderOf(key))
        {
            // The step frees the request itself and never reads this answer.
            platform::LogDebug(L"lift ride: {}'s walk to its slot is not asked for (a player drives it)", Who(*boarder));
            return false;
        }
    }
    return reinterpret_cast<WalkFn>(g_slotWalk.Original())(key, brain, desc);
}

/// The attach's call of the builder: players 2 and 3, once boarded, are carried as player 1 is (player 1 is the game's
/// own rider already).
void* RiderNames(void* set, bool includeLeader) noexcept
{
    void* const result = reinterpret_cast<NamesFn>(g_riderNames.Original())(set, includeLeader);
    if (includeLeader && set != nullptr && g_on.load(std::memory_order_acquire) && players::generation::OnGameThread() &&
        g_ride.count > 0)
    {
        g_ride.level = platform::Level::Info;
        AddBoarders(set, false, L"lift's riders");
        g_ride = Ride{};  // carried from here by the game; nothing later reads the boarders
    }
    return result;
}

/// Puts the redirects back (`crossing`: the calls crossing a block too). The ride's state is the game thread's, reset
/// there at the next first step.
void Restore(bool crossing) noexcept
{
    for (platform::CallRedirect* call : {&g_phaseZero, &g_riderNames, &g_slotWalk, &g_slotNames})
    {
        if (call->IsInstalled() && (crossing || !call->Crosses()) && !call->Restore())
        {
            platform::Log(L"lift ride: a call of the ride was changed after us; left in place (it passes through)");
        }
    }
}

}  // namespace

bool Install(const platform::GameImage& image) noexcept
{
    const auto names     = platform::FindFunction(image, facts::kLiftRiderNames);
    const auto phaseZero = platform::FindFunction(image, facts::kLiftPhaseZero);
    const auto walk      = platform::FindFunction(image, facts::kRequestAiState);
    const auto add       = platform::FindFunction(image, facts::kNameMapAdd);
    const auto warp      = platform::FindFunction(image, facts::kActorWarp);
    const auto rotator   = platform::FindFunction(image, facts::kQuatToRotator);
    const auto resolve   = platform::FindFunction(image, facts::kLiftHandleResolve);
    const auto leader    = platform::FindFunction(image, facts::kResolvePartyLeader);
    const auto vtable    = image.RipTarget(facts::kLiftHandleVTableLea, facts::kLeaRaxOpcode);
    const auto identity  = image.Rebase(facts::kIdentityTransform, sizeof(facts::kIdentityTransformValue));
    const auto* value    = identity ? reinterpret_cast<const float*>(*identity) : nullptr;
    const bool  holds    = value != nullptr && std::equal(std::begin(facts::kIdentityTransformValue),
                                                          std::end(facts::kIdentityTransformValue), value);
    if (!names || !phaseZero || !walk || !add || !warp || !rotator || !resolve || !leader || !vtable || !holds)
    {
        const auto ok = [](bool found) { return found ? L"ok" : L"FAILED"; };
        platform::Log(L"lift ride: an engine check failed (rider list {}, first step {}, walk request {}, map add {}, warp {}, "
                      L"rotator {}, lift handle {} and its table {}, leader {}, identity transform {}); players 2 "
                      L"and 3 are not boarded or carried (going up they may fall through)",
                      ok(names.has_value()), ok(phaseZero.has_value()), ok(walk.has_value()), ok(add.has_value()),
                      ok(warp.has_value()), ok(rotator.has_value()), ok(resolve.has_value()), ok(vtable.has_value()),
                      ok(leader.has_value()), ok(holds));
        return false;
    }
    g_add          = reinterpret_cast<AddFn>(*add);
    g_warp         = reinterpret_cast<WarpFn>(*warp);
    g_rotator      = reinterpret_cast<RotatorFn>(*rotator);
    g_resolve      = reinterpret_cast<ResolveFn>(*resolve);
    g_leader       = reinterpret_cast<LeaderFn>(*leader);
    g_handleVTable = *vtable;
    g_identity     = value;
    // The walk request's call and the tick's call of the first step cross a 16-byte block: placed from this thread, at
    // the mod's install, before any world exists, so no thread can be at them (InstallFromOwnThread's rule).
    const auto place = [&image](platform::CallRedirect& call, std::uintptr_t idaSite, std::uintptr_t target,
                                std::uintptr_t replacement) {
        const auto site = image.Rebase(idaSite, 5);
        return site && call.InstallFromOwnThread(*site, target, replacement);
    };
    const bool slots   = place(g_slotNames, facts::kLiftSlotNamesCall, *names,
                               reinterpret_cast<std::uintptr_t>(&SlotNames));
    const bool walks   = place(g_slotWalk, facts::kLiftSlotWalkCall, *walk, reinterpret_cast<std::uintptr_t>(&SlotWalk));
    const bool riders  = place(g_riderNames, facts::kLiftAttachRiderNamesCall, *names,
                               reinterpret_cast<std::uintptr_t>(&RiderNames));
    const bool started = place(g_phaseZero, facts::kLiftTickPhaseZeroCall, *phaseZero,
                               reinterpret_cast<std::uintptr_t>(&PhaseZero));
    if (!slots || !walks || !riders || !started)
    {
        Restore(true);  // still at the install: the crossing calls may come back too
        const auto ok = [](bool placed) { return placed ? L"ok" : L"FAILED"; };
        platform::Log(L"lift ride: a call of the ride is not as the research read it (slot names {}, walk request {}, riders "
                      L"{}, first step {}); players 2 and 3 are not boarded or carried (going up they may fall through)",
                      ok(slots), ok(walks), ok(riders), ok(started));
        return false;
    }
    g_on.store(true, std::memory_order_release);
    platform::Log(L"lift ride: at a lift's start players 2 and 3, and player 1 when off the lift, are boarded onto the "
                  L"game's slots with its own warp and carried as its own riders");
    return true;
}

void Remove() noexcept
{
    // A call crossing a block is put back only from the one thread that can run it, which unloading is not: it stays,
    // and passes through from here on.
    g_on.store(false, std::memory_order_release);
    Restore(false);
}

}  // namespace lss::world::lift_riders
