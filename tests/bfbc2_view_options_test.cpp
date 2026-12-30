#include "bfbc2_view_options.h"

#include <cmath>
#include <cstdio>
#include <numbers>

namespace {

bool Check(bool condition, const char* expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "line %d: %s\n", line, expression);
  }
  return condition;
}

#define CHECK(expression)                             \
  do {                                                \
    if (!Check((expression), #expression, __LINE__)) \
      return 1;                                       \
  } while (false)

constexpr float kDegrees = std::numbers::pi_v<float> / 180.0f;

bool Near(double left, double right, double tolerance) {
  return std::abs(left - right) <= tolerance;
}

double Horizontal(float angle) {
  return 2.0 * std::atan(std::tan(angle / 2.0) * 16.0 / 9.0) / kDegrees;
}

}  // namespace

int main() {
  using bfbc2::ScaleCameraAngle;
  constexpr float kPlayer = 45.1f * kDegrees;
  constexpr float kScope = 13.94f * kDegrees;

  // The default changes nothing, and is what the player's camera has.
  CHECK(ScaleCameraAngle(kPlayer, bfbc2::kDefaultFieldOfView) == kPlayer);
  CHECK(Near(Horizontal(kPlayer), bfbc2::kDefaultFieldOfView, 0.2));
  for (const int choice : bfbc2::kFieldOfViewChoices) {
    CHECK(choice >= bfbc2::kMinFieldOfView && choice <= bfbc2::kMaxFieldOfView);
    CHECK(Near(Horizontal(ScaleCameraAngle(kPlayer, choice)), choice, 0.2));
  }
  // A scope keeps its magnification.
  const auto magnification = [](float hip, float scope) {
    return std::tan(hip / 2.0) / std::tan(scope / 2.0);
  };
  CHECK(Near(magnification(ScaleCameraAngle(kPlayer, 100), ScaleCameraAngle(kScope, 100)),
             magnification(kPlayer, kScope), 0.001));
  // No camera is widened beyond a usable picture, and none is narrowed for it.
  CHECK(ScaleCameraAngle(110.0f * kDegrees, 110) <= 120.001f * kDegrees);
  CHECK(ScaleCameraAngle(150.0f * kDegrees, 110) == 150.0f * kDegrees);
  // Values that are no camera angle stay as they are.
  CHECK(ScaleCameraAngle(0.0f, 110) == 0.0f);
  CHECK(ScaleCameraAngle(-1.0f, 110) == -1.0f);
  CHECK(std::isnan(ScaleCameraAngle(std::nanf(""), 110)));

  bfbc2::GameValueOverride value;
  // Without a choice nothing is written.
  CHECK(!value.Update(1, 100.0f, std::nullopt));
  CHECK(value.Update(1, 100.0f, 200.0f) == 200.0f);
  CHECK(!value.Update(1, 200.0f, 200.0f));
  CHECK(value.Update(1, 200.0f, 300.0f) == 300.0f);
  // The game's own value comes back, once.
  CHECK(value.Update(1, 300.0f, std::nullopt) == 100.0f);
  CHECK(!value.Update(1, 100.0f, std::nullopt));
  // The game sets another value itself.
  CHECK(value.Update(1, 100.0f, 200.0f) == 200.0f);
  CHECK(value.Update(1, 80.0f, 200.0f) == 200.0f);
  CHECK(value.Update(1, 200.0f, std::nullopt) == 80.0f);
  // A new object starts with its own value.
  CHECK(value.Update(1, 80.0f, 200.0f) == 200.0f);
  CHECK(value.Update(2, 120.0f, 200.0f) == 200.0f);
  CHECK(value.Update(2, 200.0f, std::nullopt) == 120.0f);
  CHECK(value.Update(2, 120.0f, 200.0f) == 200.0f);
  CHECK(!value.Update(3, 90.0f, std::nullopt));
  // The choice is the game's own value.
  CHECK(!value.Update(3, 90.0f, 90.0f));
  CHECK(!value.Update(3, 90.0f, std::nullopt));
  return 0;
}
