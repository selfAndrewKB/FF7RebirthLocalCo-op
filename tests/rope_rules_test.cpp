// Host-side tests for the hook ropes players 2 and 3 may swing on (traversal/rope_rules.h), run without the game.

#include "traversal/rope_rules.h"

#include "expect.h"

#include <cstddef>
#include <cstdio>

namespace {

using namespace lss::traversal::rope_rules;

void TestAdmitted()
{
    std::puts("admitted: every rope but the story ropes, by name without case");
    EXPECT(!Admitted(L"obl2250_HookRope_A2_1"));
    EXPECT(!Admitted(L"OBL2250_HOOKROPE_b2_6"));
    EXPECT(Admitted(L"obl2250_HookRope_A1_1"));   // no state waits on its start
    EXPECT(Admitted(L"obl2250_HookRope_A2_2"));
    EXPECT(Admitted(L"obl2250_HookRope_B2_10"));  // a longer name is another rope
    EXPECT(Admitted(L"2400-GONGA_SampleHookRope_17"));
    for (std::size_t i = 0; i < kStoryRopes.size(); ++i)
    {
        EXPECT(!Admitted(kStoryRopes[i]));
        for (std::size_t j = i + 1; j < kStoryRopes.size(); ++j)
        {
            EXPECT(!lss::world::lever_rules::SameName(kStoryRopes[i], kStoryRopes[j]));  // no rope listed twice
        }
    }
}

void TestAdmittedRope()
{
    std::puts("admitted rope: held back when its actor's name or its point's key names a story rope");
    EXPECT(AdmittedRope(L"obl2250_HookRope_A1_1", L"obl2250_HookRope_A1_1"));
    EXPECT(AdmittedRope(L"obl2250_HookRope_A1_1", L"None"));   // a rope without a tag: its name decides
    EXPECT(!AdmittedRope(L"obl2250_HookRope_A2_1", L"None"));
    EXPECT(!AdmittedRope(L"SomeOtherActorName", L"obl2250_HookRope_B2_6"));
    EXPECT(!AdmittedRope(L"obl2250_HookRope_B2_6", L"obl2250_HookRope_B2_6"));
}

}  // namespace

int main()
{
    TestAdmitted();
    TestAdmittedRope();
    return lss::test::Report();
}
