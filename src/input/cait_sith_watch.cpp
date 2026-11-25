#include "input/cait_sith_watch.h"

#include "camera/camera_access.h"
#include "facts/cameras.h"
#include "facts/move_state.h"
#include "facts/party.h"
#include "input/member_movement.h"
#include "platform/log.h"
#include "players/actor_fields.h"
#include "players/cait_sith.h"
#include "players/generation.h"
#include "players/object_fields.h"
#include "players/seats.h"
#include "players/unreal_access.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace lss::input::cait_sith_watch {

namespace {

using Clock = std::chrono::steady_clock;

constexpr float kEverySeconds = 1.0f;    // while sprinting or moving
constexpr float kMovingCm     = 100.0f;  // per second: slower is standing
constexpr float kStillCm      = 1.0f;    // a smaller move between two ticks is jitter, too short for a direction
constexpr float kDegrees      = 180.0f / std::numbers::pi_v<float>;

/// A seat's watch between ticks (index 0 unused). Game thread.
struct SeatWatch
{
    const void*       body       = nullptr;  // the moved body last seen, so a new one starts fresh
    float             at[3]      = {};       // its place at the last tick
    Clock::time_point when{};                // and the time it was read (ticks the game skips leave gaps)
    bool              placed     = false;
    float             before[3]  = {};       // its holder's direction before this tick
    bool              beforeRead = false;
    float             handed[3]  = {};       // the direction this seat's tick handed it last
    std::uint8_t      held       = 0;        // the sprint latch last logged
    std::uint8_t      edge       = 0;
    float             sinceLine  = 0.0f;
};
std::array<SeatWatch, players::kMaxPlayers> g_watch;

/// `character`'s control holder's move (`offset`: the direction or the scaled one) into `out`: false when unreadable.
bool HolderMove(const void* character, std::uint32_t offset, float (&out)[3]) noexcept
{
    const void* holder = players::actor_fields::ControlHolder(character);
    return holder != nullptr && Read(holder, offset, out);
}

/// A direction's yaw in degrees (the world's), or NAN for one too short to name.
float YawOf(const float (&direction)[3], float shortest = 0.0f) noexcept
{
    return std::hypot(direction[0], direction[1]) <= shortest ? NAN : std::atan2(direction[1], direction[0]) * kDegrees;
}

/// The camera yaw of `controller`'s camera manager in degrees, or NAN.
float CameraYaw(const void* controller) noexcept
{
    float       rotation[3] = {NAN, NAN, NAN};
    const void* manager     = camera::camera_access::CameraManagerOf(controller);
    return manager != nullptr && Read(manager, facts::kCameraManagerViewRotation, rotation) ? rotation[1] : NAN;
}

float BodyYaw(const void* actor) noexcept
{
    float yaw = NAN;
    return players::unreal::ActorYaw(actor, yaw) ? yaw * kDegrees : NAN;
}

/// The body a seat's Cait Sith moves now (his Moogle while he rides, else himself), or null when the seat's member is
/// not Cait Sith or the log is not at Debug. Game thread.
const void* MovedBody(int seat, const void* state) noexcept
{
    if (!players::SeatIndex(seat) || !players::generation::OnGameThread() || !platform::Enabled(platform::Level::Debug) ||
        !member_movement::IsCaitSithState(state))
    {
        return nullptr;
    }
    return players::cait_sith::SeatMounted(seat) ? players::cait_sith::SeatMoogle(seat) : players::generation::MemberOf(seat);
}

}  // namespace

void BeforeTick(int seat, const void* state) noexcept
{
    if (const void* const body = MovedBody(seat, state); body != nullptr)
    {
        SeatWatch& watch = g_watch[static_cast<std::size_t>(seat)];
        watch.beforeRead = HolderMove(body, facts::kCharCtrlHolderMoveDirection, watch.before);
    }
}

void AfterTick(int seat, const void* state, float deltaTime) noexcept
{
    const void* const body = MovedBody(seat, state);
    if (body == nullptr)
    {
        if (players::SeatIndex(seat))
        {
            g_watch[static_cast<std::size_t>(seat)] = SeatWatch{};  // a fresh start when he plays again, or the log is turned up
        }
        return;
    }
    SeatWatch&              watch  = g_watch[static_cast<std::size_t>(seat)];
    const void* const       member = players::generation::MemberOf(seat);
    const Clock::time_point now    = Clock::now();
    float                   at[3]  = {};
    const bool              placed = players::unreal::ActorLocation(body, at);
    const bool              moved  = placed && watch.placed && watch.body == body;
    const float             gap    = moved ? std::chrono::duration<float>(now - watch.when).count() : 0.0f;
    float                   went[3] = {};
    for (int i = 0; moved && i < 3; ++i)
    {
        went[i] = at[i] - watch.at[i];
    }
    const float  speed = gap > 0.0f ? std::hypot(went[0], went[1]) / gap : 0.0f;
    std::uint8_t held  = 0;
    std::uint8_t edge  = 0;
    Read(state, facts::kMoveStateSprintHeld, held);
    Read(state, facts::kMoveStateSprintEdge, edge);
    float      handed[3] = {};
    float      scaled[3] = {};
    float      own[3]    = {};
    const bool handedRead = HolderMove(body, facts::kCharCtrlHolderMoveDirection, handed);
    const bool scaledRead = HolderMove(body, facts::kCharCtrlHolderMoveScaled, scaled);
    const bool ownRead    = HolderMove(member, facts::kCharCtrlHolderMoveDirection, own);
    watch.sinceLine += deltaTime;
    if (held != watch.held || edge != watch.edge ||
        ((held != 0 || speed >= kMovingCm) && watch.sinceLine >= kEverySeconds))
    {
        watch.sinceLine = 0.0f;
        platform::LogDebug(
            L"Cait Sith sprint: {} sprint held {} edge {}, moving {}; its holder before the tick {:.0f} deg (the tick before "
            L"handed {:.0f}), after {:.0f} at {:.0f}{}; his own {:.0f}{}; it went {:.0f} deg at {:.0f} cm/s; yaws: "
            L"it {:.0f}, Cait Sith {:.0f}; cameras: {} {:.0f}, player 1 {:.0f}",
            players::SeatName(seat), held, edge, body == member ? L"himself" : L"his Moogle",
            watch.beforeRead ? YawOf(watch.before) : NAN, YawOf(watch.handed),
            YawOf(handed), scaledRead ? std::hypot(scaled[0], scaled[1]) : NAN, handedRead ? L"" : L" (unreadable)",
            YawOf(own), ownRead ? L"" : L" (unreadable)", moved ? YawOf(went, kStillCm) : NAN, speed, BodyYaw(body),
            BodyYaw(member), players::SeatName(seat), CameraYaw(players::generation::ControllerOf(seat)),
            CameraYaw(players::generation::PlayerOneController()));
    }
    watch.held   = held;
    watch.edge   = edge;
    watch.body   = body;
    watch.placed = placed;
    watch.when   = now;
    for (int i = 0; i < 3; ++i)
    {
        watch.at[i]     = at[i];
        watch.handed[i] = handedRead ? handed[i] : 0.0f;
    }
}

}  // namespace lss::input::cait_sith_watch
