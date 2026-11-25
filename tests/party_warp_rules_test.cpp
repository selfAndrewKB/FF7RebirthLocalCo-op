// Host-side tests for a player's ask to be brought back (world/party_warp_rules.h): the double click, "beside" and the
// spots tried.

#include "world/party_warp_rules.h"

#include "expect.h"

#include <cmath>
#include <cstdio>
#include <cwchar>
#include <numbers>

namespace {

using namespace lss::world::party_warp_rules;

void DoubleClicks()
{
    std::puts("party warp: two presses within 400 ms are a double click, the pair then spent");
    DoubleClick c;
    EXPECT(!c.Press(1000));
    EXPECT(c.Press(1300));   // the second within 400 ms
    EXPECT(!c.Press(1350));  // a third starts a new pair
    EXPECT(!c.Press(1800));  // too late for that one: a new pair again
    EXPECT(c.Press(2200));   // exactly 400 ms
    EXPECT(!c.Press(3000));
    EXPECT(!c.Press(3401));  // 401 ms: no
    static_assert(DoubleClick{1000}.Press(1400), "constexpr");
}

void BesideOrNot()
{
    std::puts("party warp: beside player 1's character in the plane and in height, or not");
    EXPECT(Beside(0.0f, 0.0f));
    EXPECT(Beside(150.0f, 0.0f));  // where the move brings a member
    EXPECT(Beside(299.0f, 149.0f) && Beside(299.0f, -149.0f));
    EXPECT(!Beside(300.0f, 0.0f));  // too far
    EXPECT(!Beside(100.0f, 150.0f));  // a floor above
    EXPECT(!Beside(100.0f, -150.0f));
    std::puts("party warp: a ridden chocobo's beside is the follow warp's landing");
    EXPECT(Beside(400.0f, 0.0f, kChocoboNearCm) && Beside(800.0f, 0.0f, kChocoboNearCm));
    EXPECT(!Beside(1000.0f, 0.0f, kChocoboNearCm));
    EXPECT(!Beside(100.0f, 150.0f, kChocoboNearCm));
}

bool Near(float radians, float x, float y)
{
    return std::fabs(std::cos(radians) - x) < 1e-4f && std::fabs(std::sin(radians) - y) < 1e-4f;
}

void SpotsInOrder()
{
    std::puts("party warp: the spots tried, behind first, then left, right, in front");
    const auto east = Spots(0.0f);  // facing +X: behind is -X, left -Y, right +Y
    EXPECT(Near(east[0], -1, 0) && Near(east[1], 0, -1) && Near(east[2], 0, 1) && Near(east[3], 1, 0));
    const auto north = Spots(std::numbers::pi_v<float> / 2.0f);  // facing +Y: behind -Y, left +X, right -X
    EXPECT(Near(north[0], 0, -1) && Near(north[1], 1, 0) && Near(north[2], -1, 0) && Near(north[3], 0, 1));
    EXPECT(std::wcscmp(SpotName(0), L"behind it") == 0);
    EXPECT(std::wcscmp(SpotName(3), L"in front of it") == 0);
    EXPECT(std::wcscmp(SpotName(kTries), L"nowhere") == 0);
}

}  // namespace

int main()
{
    DoubleClicks();
    BesideOrNot();
    SpotsInOrder();
    return lss::test::Report();
}
