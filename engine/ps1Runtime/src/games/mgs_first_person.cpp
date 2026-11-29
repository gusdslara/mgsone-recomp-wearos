// Walking in first person (USA v1.0).
//
// The retail game stops Snake while the first-person view is up. Every frame
// Snake's actor hands its CONTROL to GM_ActControl (0x80026FA4), which moves
// it by CONTROL.step with the map's collision. Just before that call the
// player's step is set from the host's walk stick, turned by the view's yaw,
// so walls, doors and floors stop him the way they stop the original walk.
// Nothing else is written: the original body still runs on the same frame.

#include "runtime/cpu_context.h"
#include "runtime/memory.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>


namespace {
constexpr uint32_t kPlayerControl = 0x800AE16Cu; // GM_PlayerControl
constexpr uint32_t kPlayerStatus = 0x800AE1C8u;  // GM_PlayerStatus
constexpr uint32_t kRotYaw = 0x0Au;              // CONTROL.rot.vy, 4096 a turn
constexpr uint32_t kStepX = 0x44u;               // CONTROL.step.vx
constexpr uint32_t kStepZ = 0x48u;               // CONTROL.step.vz
// GM_PlayerStatus while the first-person view is up (0xC009 there, 0 standing).
constexpr uint32_t kFirstPerson = 0x8u;
// Snake's own steps, logged on a phone: 108 units a frame running, 33 to 45
// walking. The walk stick gives the same two paces: a light push walks, and
// past kRunPush he runs as he does on the map view.
constexpr float kWalk = 40.f;
constexpr float kRun = 108.f;
constexpr float kRunPush = 0.6f;

// The walk stick, -1..1 each way (x right, y down), written by the host.
std::atomic<float> walkX{0.f}, walkY{0.f};

bool inRam(uint32_t address) {
  return (address & 0x1fffffffu) < ps1::Memory::RAM_SIZE - 0x80u;
}
} // namespace

extern "C" void mgsSetFirstPersonWalk(float x, float y) {
  walkX.store(x, std::memory_order_relaxed);
  walkY.store(y, std::memory_order_relaxed);
}

void mgsBeforeActControl(recomp_context *ctx) {
  if (!ctx || !ctx->mem || ctx->nativeResumePc)
    return;
  auto &memory = *ctx->mem;
  const uint32_t control = memory.read32(kPlayerControl);
  if (!control || ctx->r4 != control || !inRam(control))
    return;
  const float x = walkX.load(std::memory_order_relaxed);
  const float y = walkY.load(std::memory_order_relaxed);
  if (x == 0.f && y == 0.f)
    return;
  if (!(memory.read32(kPlayerStatus) & kFirstPerson))
    return;
  const float yaw = static_cast<float>(memory.read16(control + kRotYaw) & 4095) * (6.2831853f / 4096.f);
  const float s = std::sin(yaw), c = std::cos(yaw);
  // The view looks along (sin, cos) of its heading (1024 is +x, 2048 is -z)
  // and its right is (-cos, sin): checked in game with Snake's position at
  // several headings.
  const float length = std::sqrt(x * x + y * y);
  const float push = std::min(1.f, length);
  const float pace = push >= kRunPush ? kRun : kWalk * (0.5f + 0.5f * push / kRunPush);
  const float forward = -y / length * pace, right = x / length * pace;
  const float dx = forward * s - right * c;
  const float dz = forward * c + right * s;
  memory.write16(control + kStepX, static_cast<uint16_t>(static_cast<int16_t>(std::lround(dx))));
  memory.write16(control + kStepZ, static_cast<uint16_t>(static_cast<int16_t>(std::lround(dz))));
}
