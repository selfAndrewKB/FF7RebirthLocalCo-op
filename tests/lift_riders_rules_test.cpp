// Host-side tests for which seat's member a lift ride carries (world/lift_riders_rules.h), run without the game.

#include "world/lift_riders_rules.h"

#include "expect.h"

#include <cstdint>
#include <cstdio>
#include <initializer_list>

namespace {

using namespace lss::world::lift_riders_rules;

int g_lift  = 0;  // stand-ins for two floor components
int g_other = 0;

void Judged()
{
    std::puts("lift riders: carried on player 1's floor and near player 1, else why not");
    constexpr std::uint64_t kTag = 0x1234;
    EXPECT(Judge(&g_lift, &g_lift, 150.0f, 0.0f, kTag) == Verdict::Carried);
    EXPECT(Judge(&g_lift, &g_lift, 999.0f, 299.0f, kTag) == Verdict::Carried);
    EXPECT(Judge(&g_lift, &g_lift, 999.0f, -299.0f, kTag) == Verdict::Carried);
    EXPECT(Judge(nullptr, &g_lift, 150.0f, 0.0f, kTag) == Verdict::LeaderInAir);
    EXPECT(Judge(nullptr, nullptr, 150.0f, 0.0f, kTag) == Verdict::LeaderInAir);
    EXPECT(Judge(&g_lift, nullptr, 150.0f, 0.0f, kTag) == Verdict::InAir);
    EXPECT(Judge(&g_lift, &g_other, 150.0f, 0.0f, kTag) == Verdict::OtherFloor);
    EXPECT(Judge(&g_lift, &g_lift, 1000.0f, 0.0f, kTag) == Verdict::TooFar);
    EXPECT(Judge(&g_lift, &g_lift, 150.0f, 300.0f, kTag) == Verdict::TooFar);
    EXPECT(Judge(&g_lift, &g_lift, 150.0f, -300.0f, kTag) == Verdict::TooFar);
    EXPECT(Judge(&g_lift, &g_lift, 150.0f, 0.0f, 0) == Verdict::NoTag);
}

void Reasons()
{
    std::puts("lift riders: every refusal has its reason, a carry none");
    EXPECT(Why(Verdict::Carried) == nullptr);
    for (const Verdict v : {Verdict::LeaderInAir, Verdict::InAir, Verdict::OtherFloor, Verdict::TooFar, Verdict::NoTag})
    {
        EXPECT(Why(v) != nullptr);
    }
}

}  // namespace

int main()
{
    Judged();
    Reasons();
    return lss::test::Report();
}
