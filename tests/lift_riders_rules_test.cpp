// Host-side tests for who a lift ride boards (world/lift_riders_rules.h), run without the game.

#include "world/lift_riders_rules.h"

#include "expect.h"

#include <cstdio>
#include <string_view>

namespace {

using namespace lss::world::lift_riders_rules;

int g_lift  = 0;  // stand-ins for two floor components
int g_other = 0;

void Straggler()
{
    std::puts("lift riders: warped only when farther than the game's 80 cm from the slot");
    constexpr float kSlot[3] = {100.0f, 200.0f, 50.0f};
    constexpr float kOn[3]   = {100.0f, 200.0f, 50.0f};
    constexpr float kNear[3] = {179.0f, 200.0f, 50.0f};
    constexpr float kEdge[3] = {100.0f, 280.0f, 50.0f};
    constexpr float kOff[3]  = {100.0f, 200.0f, 131.0f};
    constexpr float kFar[3]  = {-500.0f, 900.0f, 50.0f};
    EXPECT(!OffSlot(kOn, kSlot));
    EXPECT(!OffSlot(kNear, kSlot));
    EXPECT(!OffSlot(kEdge, kSlot));
    EXPECT(OffSlot(kOff, kSlot));
    EXPECT(OffSlot(kFar, kSlot));
    // Measured in space, not per axis: 50 cm on each axis is 86.6 cm away, 40 on each 69.3.
    constexpr float kDiagonalOff[3] = {150.0f, 250.0f, 100.0f};
    constexpr float kDiagonalOn[3]  = {140.0f, 240.0f, 90.0f};
    EXPECT(OffSlot(kDiagonalOff, kSlot));
    EXPECT(!OffSlot(kDiagonalOn, kSlot));
    EXPECT(DistanceCm(kEdge, kSlot) == 80.0f);
}

void Refusals()
{
    std::puts("lift riders: a free member is boarded, Cait Sith on his Moogle too, anything else says why not");
    EXPECT(Refusal(Member{.tag = 7}) == nullptr);
    EXPECT(Refusal(Member{.tag = 7, .attached = true, .onOwnPartner = true}) == nullptr);
    EXPECT(Refusal(Member{.tag = 0}) != nullptr);
    EXPECT(Refusal(Member{.tag = 7, .heldByStory = true}) != nullptr);
    EXPECT(Refusal(Member{.tag = 7, .inFieldAction = true}) != nullptr);
    EXPECT(Refusal(Member{.tag = 7, .attached = true}) != nullptr);
    // The first reason that applies is the one said; a field action refuses even Cait Sith on his Moogle.
    using Text = std::wstring_view;
    EXPECT(Text(Refusal(Member{.tag = 0, .heldByStory = true})) == Text(Refusal(Member{.tag = 0})));
    EXPECT(Text(Refusal(Member{.tag = 7, .heldByStory = true, .inFieldAction = true})) ==
           Text(Refusal(Member{.tag = 7, .heldByStory = true})));
    EXPECT(Refusal(Member{.tag = 7, .inFieldAction = true, .attached = true, .onOwnPartner = true}) != nullptr);
}

void LeaderBoarding()
{
    std::puts("lift riders: player 1 boarded only when not on the lift");
    EXPECT(JudgeLeader(&g_lift, &g_lift) == Leader::Aboard);
    EXPECT(JudgeLeader(&g_lift, &g_other) == Leader::Board);
    EXPECT(JudgeLeader(&g_lift, nullptr) == Leader::Board);
    EXPECT(JudgeLeader(nullptr, &g_lift) == Leader::NoLift);
    EXPECT(JudgeLeader(nullptr, nullptr) == Leader::NoLift);
}

}  // namespace

int main()
{
    Straggler();
    Refusals();
    LeaderBoarding();
    return lss::test::Report();
}
