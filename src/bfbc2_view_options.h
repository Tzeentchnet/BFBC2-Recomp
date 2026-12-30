#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

// The view and detail options that the launcher, the Escape menu and the game
// share. Uses no SDK, so that the launcher can include it.
namespace bfbc2 {

// Horizontal degrees on a 16:9 screen. The game's own player camera has 45.1
// degrees from top to bottom, which is 73 from side to side.
inline constexpr int kDefaultFieldOfView = 73;
inline constexpr int kMinFieldOfView = 60;
inline constexpr int kMaxFieldOfView = 110;
inline constexpr std::array<int, 7> kFieldOfViewChoices = {73, 80, 85, 90, 95, 100, 110};

// Meters. The game spreads one shadow map over the whole distance: at 300 m,
// shadows close to the player begin to disappear.
inline constexpr int kDefaultShadowDistance = 100;
inline constexpr int kMinShadowDistance = 50;
inline constexpr int kMaxShadowDistance = 200;
inline constexpr std::array<int, 4> kShadowDistanceChoices = {50, 100, 150, 200};

// How the picture is brought to the size of the window (docs/SETTINGS.md).
struct UpscalerChoice {
  const char* value;
  const char* label;
};
inline constexpr std::array<UpscalerChoice, 4> kUpscalerChoices = {{
    {"off", "Off"},
    {"fsr1", "FSR 1"},
    {"fsr3", "FSR 3.1"},
    {"fsr", "FSR 4 or 3.1 (automatic)"},
}};

// The camera angle for the player's field of view, both in radians from top to
// bottom. The picture gets wider or narrower by the same factor whatever the
// camera does, so a scope keeps its magnification.
inline float ScaleCameraAngle(float camera_angle, int field_of_view) {
  constexpr double kRadians = std::numbers::pi / 180.0;
  constexpr double kPlayerCameraAngle = 45.1 * kRadians;
  constexpr double kWidestCameraAngle = 120.0 * kRadians;
  constexpr double kAspectRatio = 16.0 / 9.0;
  if (field_of_view == kDefaultFieldOfView || !(camera_angle > 0.0f) ||
      !(camera_angle < std::numbers::pi_v<float>)) {
    return camera_angle;
  }
  const double factor = std::tan(field_of_view * kRadians / 2.0) /
                        (std::tan(kPlayerCameraAngle / 2.0) * kAspectRatio);
  const double scaled = 2.0 * std::atan(std::tan(camera_angle / 2.0) * factor);
  return static_cast<float>(
      std::min(scaled, std::max<double>(camera_angle, kWidestCameraAngle)));
}

// Keeps one number of a game object at the player's choice, and gives the game
// its own number back when the choice returns to the default.
class GameValueOverride {
 public:
  // Takes the object's address and present value and returns the value that the
  // object must be given, if it needs another one. No choice means the default.
  std::optional<float> Update(uint32_t object, float present, std::optional<float> choice) {
    if (object != object_ || !written_ || present != *written_) {
      object_ = object;
      written_.reset();
      original_ = present;
    }
    if (choice) {
      written_ = choice;
      return *choice == present ? std::nullopt : choice;
    }
    if (!written_) {
      return std::nullopt;
    }
    written_.reset();
    return original_ == present ? std::nullopt : std::optional(original_);
  }

 private:
  uint32_t object_ = 0;
  float original_ = 0.0f;
  std::optional<float> written_;
};

}  // namespace bfbc2
