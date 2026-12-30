#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <span>

#include "bfbc2_scene_frame.h"

namespace {

using rex::graphics::GuestDrawObservation;
using rex::graphics::GuestResolveObservation;
using rex::graphics::SceneColorCopy;
using rex::graphics::SceneDrawRole;

bool Check(bool condition, const char* expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "line %d: %s\n", line, expression);
  }
  return condition;
}

#define CHECK(expression)                                  \
  do {                                                     \
    if (!Check(bool(expression), #expression, __LINE__)) { \
      return false;                                        \
    }                                                      \
  } while (false)

using Vector = std::array<float, 3>;

uint32_t Bits(float value) { return std::bit_cast<uint32_t>(value); }

float Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

struct Lens {
  float near_plane;
  float far_plane;
  float scale_x = 1.3547f;
  float scale_y = 2.4083f;
};

// World-to-clip rows of a camera that looks along -Z after turning by yaw.
void StoreCamera(std::array<uint32_t, 2048>& constants, size_t first_row, size_t eye_row,
                 const Vector& eye, float yaw, const Lens& lens) {
  const Vector right = {std::cos(yaw), 0.0f, -std::sin(yaw)};
  const Vector up = {0.0f, 1.0f, 0.0f};
  const Vector forward = {-std::sin(yaw), 0.0f, -std::cos(yaw)};
  const float a = lens.far_plane / (lens.far_plane - lens.near_plane);
  const float b = -a * lens.near_plane;
  auto store = [&](size_t row, const Vector& axis, float scale, float offset) {
    for (size_t i = 0; i < 3; ++i) {
      constants[(first_row + row) * 4 + i] = Bits(axis[i] * scale);
    }
    constants[(first_row + row) * 4 + 3] = Bits(-Dot(axis, eye) * scale + offset);
  };
  store(0, right, lens.scale_x, 0.0f);
  store(1, up, lens.scale_y, 0.0f);
  store(2, forward, a, b);
  store(3, forward, 1.0f, 0.0f);
  for (size_t i = 0; i < 3; ++i) {
    constants[eye_row * 4 + i] = Bits(eye[i]);
  }
}

// The game's depth ranges for near 0.1 m and far 4500 m.
constexpr Lens kNearLens = {0.1f, 7.48f};
constexpr Lens kMiddleLens = {7.48f, 21.34f};
constexpr Lens kFarLens = {21.34f, 4500.0f};

std::array<uint32_t, 6> Viewport(float z_scale, float z_offset) {
  return {Bits(640.0f), Bits(640.0f), Bits(-360.0f), Bits(360.0f), Bits(z_scale), Bits(z_offset)};
}
// Maps a lens's 0 to 1 to its part of the inverted depth from 0.1 m to 4500 m.
std::array<uint32_t, 6> DepthRange(const Lens& lens) {
  const auto depth = [](double w) { return (0.1 * 4500.0 / w - 0.1) / (4500.0 - 0.1); };
  const double first = depth(lens.near_plane);
  return Viewport(float(depth(lens.far_plane) - first), float(first));
}
const std::array<uint32_t, 6> kNearViewport = DepthRange(kNearLens);
const std::array<uint32_t, 6> kMiddleViewport = DepthRange(kMiddleLens);
const std::array<uint32_t, 6> kFarViewport = DepthRange(kFarLens);
const std::array<uint32_t, 6> kScreenViewport = Viewport(1.0f, 0.0f);

bool TestCameraDepthIsOneCurve() {
  const Vector eye = {123.5f, 40.25f, -310.75f};
  struct Range {
    Lens lens;
    std::array<uint32_t, 6> viewport;
  };
  for (const Range& range : {Range{kNearLens, kNearViewport}, Range{kMiddleLens, kMiddleViewport},
                             Range{kFarLens, kFarViewport}}) {
    for (const bool second_layout : {false, true}) {
      std::array<uint32_t, 2048> constants{};
      StoreCamera(constants, second_layout ? 4 : 0, second_layout ? 9 : 4, eye, 0.7f, range.lens);
      const auto view = bfbc2::DecodeSceneCamera(constants, range.viewport);
      CHECK(view);
      CHECK(view->eye == eye);
      CHECK(std::abs(view->scale_x - 1.3547f) < 1.0e-4f);
      CHECK(std::abs(view->scale_y - 2.4083f) < 1.0e-4f);
      CHECK(std::abs(view->forward[0] + std::sin(0.7f)) < 1.0e-5f);
      CHECK(std::abs(view->right[0] - std::cos(0.7f)) < 1.0e-5f);
      CHECK(std::abs(view->near_plane() - 0.1f) < 1.0e-3f);
      CHECK(std::abs(view->far_plane() / 4500.0f - 1.0f) < 0.02f);
    }
  }
  return true;
}

bool TestOtherConstantsAreNoCamera() {
  std::array<uint32_t, 2048> constants{};
  CHECK(!bfbc2::DecodeSceneCamera(constants, kFarViewport));
  // Object-to-clip rows: the object's own position moves the eye.
  StoreCamera(constants, 0, 4, {10.0f, 2.0f, 3.0f}, 0.2f, kFarLens);
  constants[4 * 4] = Bits(12.0f);
  CHECK(!bfbc2::DecodeSceneCamera(constants, kFarViewport));
  // A shader that scales the object.
  StoreCamera(constants, 0, 4, {10.0f, 2.0f, 3.0f}, 0.2f, kFarLens);
  for (size_t i = 12; i < 16; ++i) {
    constants[i] = Bits(std::bit_cast<float>(constants[i]) * 2.0f);
  }
  CHECK(!bfbc2::DecodeSceneCamera(constants, kFarViewport));
  for (uint32_t& word : constants) {
    word = 0x7FC00000;
  }
  CHECK(!bfbc2::DecodeSceneCamera(constants, kFarViewport));
  CHECK(!bfbc2::DecodeSceneCamera(std::span(constants).first(16), kFarViewport));
  return true;
}

bool TestCameraCuts() {
  std::array<uint32_t, 2048> constants{};
  const auto view = [&](const Vector& eye, float yaw, float zoom) {
    Lens lens = kFarLens;
    lens.scale_x *= zoom;
    lens.scale_y *= zoom;
    StoreCamera(constants, 0, 4, eye, yaw, lens);
    return *bfbc2::DecodeSceneCamera(constants, kFarViewport);
  };
  const auto start = view({0.0f, 2.0f, 0.0f}, 0.0f, 1.0f);
  CHECK(!bfbc2::IsCameraCut(start, start));
  CHECK(!bfbc2::IsCameraCut(start, view({0.3f, 2.0f, 0.2f}, 0.4f, 1.1f)));
  CHECK(bfbc2::IsCameraCut(start, view({30.0f, 2.0f, 0.0f}, 0.0f, 1.0f)));
  CHECK(bfbc2::IsCameraCut(start, view({0.0f, 2.0f, 0.0f}, 2.0f, 1.0f)));
  CHECK(bfbc2::IsCameraCut(start, view({0.0f, 2.0f, 0.0f}, 0.0f, 4.0f)));
  return true;
}

constexpr uint32_t kDepthTexture = 0x0BD28000;
constexpr uint32_t kColorTexture = 0x0C0C0000;
constexpr uint32_t kFrontBuffer = 0x1F488000;

class Frame {
 public:
  Frame() {
    StoreCamera(constants_, 0, 4, {5.0f, 6.0f, 7.0f}, 0.1f, kFarLens);
  }

  void Bind(uint32_t index, uint32_t address, uint32_t width = 1280, uint32_t height = 720) {
    fetches_[index * 6] = 2;
    fetches_[index * 6 + 1] = address | 0x1D;
    fetches_[index * 6 + 2] = (width - 1) | ((height - 1) << 13);
  }
  void UseWeaponCamera() {
    Lens lens = kNearLens;
    lens.scale_x = 2.0993f;
    lens.scale_y = 3.732f;
    StoreCamera(constants_, 0, 4, {5.0f, 6.0f, 7.0f}, 0.1f, lens);
  }
  void UseWorldCamera(const Lens& lens) {
    StoreCamera(constants_, 0, 4, {5.0f, 6.0f, 7.0f}, 0.1f, lens);
  }

  SceneDrawRole Draw(uint32_t surface, uint32_t color, uint32_t depth,
                     const std::array<uint32_t, 6>& viewport, uint32_t mode = 4,
                     uint32_t color_mask = 0xF, uint32_t depth_control = 0x00700766) {
    GuestDrawObservation draw;
    draw.shader_float_constants = constants_.data();
    draw.shader_float_constant_count = 512;
    draw.rb_surface_info = surface;
    draw.rb_color_info[0] = color;
    draw.rb_depth_info = depth;
    draw.rb_color_mask = color_mask;
    draw.rb_depthcontrol = depth_control;
    draw.rb_modecontrol = mode;
    std::copy(viewport.begin(), viewport.end(), draw.viewport);
    draw.fetch_constants = fetches_.data();
    return tracker.OnDraw(draw);
  }
  SceneDrawRole DrawScene(const std::array<uint32_t, 6>& viewport,
                          uint32_t depth_control = 0x00700766) {
    return Draw(0x14000500, 0x000C0000, 0x000102D0, viewport, 4, 0xF, depth_control);
  }
  // Draws to the scene and returns which copy of its color is needed before.
  SceneColorCopy GetCopy(const std::array<uint32_t, 6>& viewport, uint32_t depth_control) {
    return DrawScene(viewport, depth_control) == SceneDrawRole::kScene ? tracker.color_copy()
                                                                       : SceneColorCopy::kNone;
  }
  SceneDrawRole DrawOutput(uint32_t color_mask = 0xF, uint32_t depth_control = 0x00700730) {
    return Draw(0x14000500, 0, 0x2D0, kScreenViewport, 4, color_mask, depth_control);
  }
  bool Resolve(uint32_t color, uint32_t depth, uint32_t control, uint32_t address,
               uint32_t surface = 0x14000500) {
    GuestResolveObservation resolve;
    resolve.rb_surface_info = surface;
    resolve.rb_color_info0 = color;
    resolve.rb_depth_info = depth;
    resolve.rb_copy_control = control;
    resolve.rb_copy_dest_base = address;
    return tracker.OnResolve(resolve);
  }

  bfbc2::SceneFrameTracker tracker;

 private:
  std::array<uint32_t, 2048> constants_{};
  std::array<uint32_t, 32 * 6> fetches_{};
};

bool TestGameplayFrame() {
  Frame frame;
  // Shadow maps, and the weapon that is drawn before the world.
  CHECK(frame.Draw(0x10000410, 0, 0, kScreenViewport) == SceneDrawRole::kNone);
  frame.UseWeaponCamera();
  CHECK(frame.DrawScene(kNearViewport) == SceneDrawRole::kScene);
  CHECK(!frame.tracker.camera());
  frame.UseWorldCamera(kFarLens);
  CHECK(frame.DrawScene(kFarViewport) == SceneDrawRole::kScene);
  CHECK(frame.tracker.camera());
  CHECK(std::abs(frame.tracker.camera()->scale_x - 1.3547f) < 1.0e-4f);

  // Scene depth, read by half-resolution particles.
  CHECK(!frame.Resolve(0x000C0000, 0x000102D0, 0x00000004, kDepthTexture));
  CHECK(!frame.tracker.depth_fetch());
  frame.Bind(3, kDepthTexture);
  CHECK(frame.Draw(0x0A000280, 0x000505A0, 0x00010710, kScreenViewport) == SceneDrawRole::kNone);
  CHECK(frame.tracker.depth_fetch());
  CHECK(((*frame.tracker.depth_fetch())[1] & 0x1FFFF000) == kDepthTexture);
  CHECK(frame.Draw(0x0A000280, 0x000505A0, 0x00010710, Viewport(-1.0f, 1.0f)) ==
        SceneDrawRole::kScene);
  // Their full-screen composition.
  CHECK(frame.DrawScene(kScreenViewport) == SceneDrawRole::kNone);

  // Nothing of the output exists before the scene color is read.
  CHECK(!frame.Resolve(0x000C0000, 0x000102D0, 0x00100000, kColorTexture));
  CHECK(frame.DrawOutput() == SceneDrawRole::kNone);
  // Bloom reads the scene, but at another size.
  frame.Bind(0, kColorTexture);
  CHECK(frame.Draw(0x05000140, 0x000705A0, 0x2D0, kScreenViewport) == SceneDrawRole::kNone);
  CHECK(frame.DrawOutput() == SceneDrawRole::kComposite);
  CHECK(frame.tracker.color_fetch_index() == 0);

  // The HUD, its masks, and draws that write nothing.
  CHECK(frame.Draw(0x05020280, 0, 0x2D0, kScreenViewport, 5) == SceneDrawRole::kOverlayClear);
  CHECK(frame.DrawOutput() == SceneDrawRole::kOverlay);
  CHECK(frame.DrawOutput(0, 0x00709731) == SceneDrawRole::kOverlay);
  CHECK(frame.DrawOutput(0, 0) == SceneDrawRole::kNone);
  CHECK(frame.Resolve(0, 0x2D0, 0x00100000, kFrontBuffer));

  frame.tracker.EndFrame();
  CHECK(!frame.tracker.camera());
  CHECK(!frame.tracker.depth_fetch());
  // The fetch constants still hold the old addresses.
  CHECK(frame.DrawOutput() == SceneDrawRole::kNone);
  return true;
}

bool TestEffects() {
  constexpr uint32_t kSolid = 0x00700766;
  constexpr uint32_t kSeeThrough = 0x00700762;
  const std::array<uint32_t, 6> fog = Viewport(-1.0f, 1.0f);
  const std::array<uint32_t, 6> weapon = Viewport(-0.986658f, 1.0f);
  Frame frame;
  // Decals are drawn before the fog.
  CHECK(frame.GetCopy(kFarViewport, kSolid) == SceneColorCopy::kNone);
  CHECK(frame.GetCopy(kFarViewport, kSeeThrough) == SceneColorCopy::kNone);
  CHECK(frame.GetCopy(fog, kSeeThrough) == SceneColorCopy::kNone);
  CHECK(frame.GetCopy(fog, kSeeThrough) == SceneColorCopy::kNone);
  CHECK(frame.GetCopy(kFarViewport, kSeeThrough) == SceneColorCopy::kBeforeEffects);
  CHECK(frame.GetCopy(kNearViewport, kSeeThrough) == SceneColorCopy::kNone);
  CHECK(frame.DrawScene(kScreenViewport, kSeeThrough) == SceneDrawRole::kNone);
  CHECK(frame.GetCopy(weapon, kSolid) == SceneColorCopy::kAfterEffects);
  CHECK(frame.GetCopy(weapon, kSolid) == SceneColorCopy::kNone);
  CHECK(frame.GetCopy(weapon, kSeeThrough) == SceneColorCopy::kNone);

  // Nothing between the fog and the weapon.
  frame.tracker.EndFrame();
  CHECK(frame.GetCopy(fog, kSeeThrough) == SceneColorCopy::kNone);
  CHECK(frame.GetCopy(weapon, kSolid) == SceneColorCopy::kNone);
  CHECK(frame.GetCopy(weapon, kSeeThrough) == SceneColorCopy::kNone);

  // A frame without fog.
  frame.tracker.EndFrame();
  CHECK(frame.GetCopy(kFarViewport, kSolid) == SceneColorCopy::kNone);
  CHECK(frame.GetCopy(kFarViewport, kSeeThrough) == SceneColorCopy::kNone);
  CHECK(frame.GetCopy(weapon, kSolid) == SceneColorCopy::kNone);
  return true;
}

bool TestMenuFrame() {
  // A movie or a menu without a scene has no composite draw.
  Frame frame;
  frame.Bind(0, 0x0E000000);
  CHECK(frame.DrawOutput() == SceneDrawRole::kNone);
  CHECK(!frame.Resolve(0, 0x2D0, 0x00100000, kFrontBuffer));
  // The right address with another size isn't the scene.
  CHECK(!frame.Resolve(0x000C0000, 0x000102D0, 0x00100000, kColorTexture));
  frame.Bind(0, kColorTexture, 640, 360);
  CHECK(frame.DrawOutput() == SceneDrawRole::kNone);
  frame.Bind(5, kColorTexture);
  CHECK(frame.DrawOutput() == SceneDrawRole::kComposite);
  CHECK(frame.tracker.color_fetch_index() == 5);
  return true;
}

bool TestUpscaleSize() {
  using bfbc2::GetUpscaleSize;
  using bfbc2::UpscaleSize;
  constexpr UpscaleSize kScene = {1280, 720};
  CHECK((GetUpscaleSize(kScene, {1920, 1080}) == UpscaleSize{1920, 1080}));
  CHECK((GetUpscaleSize(kScene, {1920, 1200}) == UpscaleSize{1920, 1080}));
  CHECK((GetUpscaleSize(kScene, {3440, 1440}) == UpscaleSize{2560, 1440}));
  CHECK((GetUpscaleSize(kScene, {2296, 941}) == UpscaleSize{1673, 941}));
  // Not smaller than the scene, and not larger than 3 times its size.
  CHECK((GetUpscaleSize(kScene, {1000, 1000}) == kScene));
  CHECK((GetUpscaleSize(kScene, {0, 0}) == kScene));
  CHECK((GetUpscaleSize(kScene, {7680, 4320}) == UpscaleSize{3840, 2160}));
  CHECK((GetUpscaleSize(kScene, {7680, 2100}) == UpscaleSize{3733, 2100}));
  return true;
}

}  // namespace

int main() {
  if (!TestCameraDepthIsOneCurve() || !TestOtherConstantsAreNoCamera() || !TestCameraCuts() ||
      !TestGameplayFrame() || !TestEffects() || !TestMenuFrame() || !TestUpscaleSize()) {
    return 1;
  }
  std::puts("BFBC2 scene frame tests passed");
  return 0;
}
