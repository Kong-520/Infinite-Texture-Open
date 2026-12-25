#include "services/RenderMatrix.h"
#include <cassert>
#include <cmath>
#include <iostream>

using namespace infinite;

static float lengthOfColumn(const RenderMatrix& matrix, size_t column) {
    return std::sqrt(matrix[column * 4] * matrix[column * 4] +
        matrix[column * 4 + 1] * matrix[column * 4 + 1] +
        matrix[column * 4 + 2] * matrix[column * 4 + 2]);
}

static float maxDiff(const RenderMatrix& a, const RenderMatrix& b) {
    float best = 0.0f;
    for (size_t i = 0; i < a.size(); ++i) best = std::max(best, std::abs(a[i] - b[i]));
    return best;
}

int main() {
    RenderMatrix identity = identityMatrix();
    RenderMatrix dropped = appendDroppedTransform(identity, 0.5, 125, 100, 18);
    assert(std::abs(lengthOfColumn(dropped, 0) - 1.25f) < 1e-4f);
    assert(std::abs(dropped[15] - 1.0f) < 1e-6f);
    for (float value : dropped) assert(std::isfinite(value));

    // 3D dropped item: grounded flat item rests completely flat & still (zero spinning on floor).
    Dropped3DState flatT1{.ageSeconds = 0.5, .phaseOffset = 0.0, .onGround = true, .isBlock = false, .settleProgress = 1.0};
    Dropped3DState flatT2{.ageSeconds = 5.5, .phaseOffset = 0.0, .onGround = true, .isBlock = false, .settleProgress = 1.0};
    RenderMatrix flatA = appendDropped3DTransform(identity, flatT1, 125, 100, 18);
    RenderMatrix flatB = appendDropped3DTransform(identity, flatT2, 125, 100, 18);
    assert(std::abs(lengthOfColumn(flatA, 0) - 1.25f) < 1e-4f);
    assert(maxDiff(flatA, flatB) < 1e-6f); // zero fidget-spin once settled on ground!
    assert(std::abs(flatA[5]) < 1e-5f); // cos(-90 deg) == 0 -> flat horizontal
    assert(flatA[9] > 1.2f); // local +Z maps to world +Y so stacked items pile upward

    // Grounded 3D block sits upright & still.
    Dropped3DState blockGround{.ageSeconds = 2.0, .phaseOffset = 0.0, .onGround = true, .isBlock = true, .settleProgress = 1.0};
    RenderMatrix blockMat = appendDropped3DTransform(identity, blockGround, 100, 100, 18);
    assert(maxDiff(blockMat, identity) < 1e-5f);

    // Airborne 3D tumble rotates smoothly across axes & settles cleanly on landing.
    Dropped3DState air1{.ageSeconds = 0.5, .phaseOffset = 0.2, .onGround = false, .isBlock = false};
    Dropped3DState air2{.ageSeconds = 0.502, .phaseOffset = 0.2, .onGround = false, .isBlock = false};
    RenderMatrix airA = appendDropped3DTransform(identity, air1, 125, 100, 18);
    RenderMatrix airB = appendDropped3DTransform(identity, air2, 125, 100, 18);
    assert(maxDiff(airA, airB) < 0.03f && maxDiff(airA, airB) > 1e-4f);

    const std::array<double, 3> airAng = droppedAirborneAngles(0.5, 0.2, 100, 18);
    Dropped3DState settling{.ageSeconds = 0.5, .phaseOffset = 0.2, .onGround = true, .isBlock = false,
        .settleProgress = 0.5, .airYaw = airAng[0], .airPitch = airAng[1], .airRoll = airAng[2]};
    RenderMatrix midSettle = appendDropped3DTransform(identity, settling, 125, 100, 18);
    for (float value : midSettle) assert(std::isfinite(value));

    // Classic first-person transform check.
    RenderMatrix first = appendFirstPersonTransform(identity, 1.0, 1.0f, 0.8f, 125, 8);
    assert(std::abs(first[5] - 1.0f) > 1e-4f || std::abs(first[6]) > 1e-4f);
    RenderMatrix staticPose = appendFirstPersonTransform(identity, 1.0, 0.0f, 0.0f, 125, 8);
    assert(maxDiff(staticPose, identity) < 1e-6f);

    // Upgraded hand-space transform: camera look sway + landing dip + sprint stance + silky slash arc.
    FirstPersonMotion idle{.idleSeconds = 0.7};
    FirstPersonMotion swaying{.idleSeconds = 0.7, .lookSwayYaw = 0.25f, .lookSwayPitch = -0.15f};
    FirstPersonMotion swinging{.idleSeconds = 0.7, .swing = 0.45f};
    FirstPersonMotion usingSwing{.idleSeconds = 0.7, .swing = 0.45f, .usingItem = true};
    RenderMatrix idleHand = appendFirstPersonHandTransform(identity, idle, 100, 4);
    RenderMatrix swayHand = appendFirstPersonHandTransform(identity, swaying, 100, 4);
    RenderMatrix swingHand = appendFirstPersonHandTransform(identity, swinging, 100, 4);
    RenderMatrix useHand = appendFirstPersonHandTransform(identity, usingSwing, 100, 4);
    assert(maxDiff(swayHand, idleHand) > 0.03f);
    assert(std::abs(swingHand[12] - idleHand[12]) > 0.15f);
    assert(std::abs(swingHand[14] - idleHand[14]) > 0.10f);
    assert(maxDiff(useHand, idleHand) > 0.04f && maxDiff(useHand, swingHand) > 0.10f);
    for (float value : swingHand) assert(std::isfinite(value));

    std::cout << "PASS render matrix 3D dropped item & first-person hand animation checks\n";
    return 0;
}
