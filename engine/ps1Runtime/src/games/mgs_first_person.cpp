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

#include <atomic>
#include <cmath>
#include <cstdint>

#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace {
constexpr uint32_t kPlayerControl = 0x800AE16Cu; // GM_PlayerControl
constexpr uint32_t kPlayerStatus = 0x800AE1C8u;  // GM_PlayerStatus
constexpr uint32_t kRotYaw = 0x0Au;              // CONTROL.rot.vy, 4096 a turn
constexpr uint32_t kStepX = 0x44u;               // CONTROL.step.vx
constexpr uint32_t kStepZ = 0x48u;               // CONTROL.step.vz
// GM_PlayerStatus while the first-person view is up (0xC009 there, 0 standing).
constexpr uint32_t kFirstPerson = 0x8u;
// Snake's own steps, logged on a phone: about 108 units a frame running and
// 33 to 45 walking. The view walks a little faster than his walk at a full push.
constexpr float kSpeed = 56.f;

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
  const uint32_t status = memory.read32(kPlayerStatus);
#ifdef __ANDROID__
  // Calibration log: the status word and the game's own step.
  static uint32_t lastStatus = ~0u;
  static unsigned frame = 0;
  const int16_t sx = static_cast<int16_t>(memory.read16(control + kStepX));
  const int16_t sz = static_cast<int16_t>(memory.read16(control + kStepZ));
  if (status != lastStatus || ((sx || sz) && (++frame % 15) == 0)) {
    lastStatus = status;
    __android_log_print(ANDROID_LOG_INFO, "MGSWalk", "status=%08x yaw=%d step=%d,%d walk=%.2f,%.2f", status,
                        memory.read16(control + kRotYaw) & 4095, sx, sz, walkX.load(), walkY.load());
  }
#endif
  const float x = walkX.load(std::memory_order_relaxed);
  const float y = walkY.load(std::memory_order_relaxed);
  if (x == 0.f && y == 0.f)
    return;
  if (!(status & kFirstPerson))
    return;
  const float yaw = static_cast<float>(memory.read16(control + kRotYaw) & 4095) * (6.2831853f / 4096.f);
  const float s = std::sin(yaw), c = std::cos(yaw);
  // Heading 0 steps toward -z and 1024 toward +x (the game's own steps), and
  // a left turn raises it; right is the heading a quarter turn lower.
  const float forward = -y * kSpeed, right = x * kSpeed;
  const float dx = forward * s - right * c;
  const float dz = -forward * c - right * s;
  memory.write16(control + kStepX, static_cast<uint16_t>(static_cast<int16_t>(std::lround(dx))));
  memory.write16(control + kStepZ, static_cast<uint16_t>(static_cast<int16_t>(std::lround(dz))));
#ifdef __ANDROID__
  static unsigned walked = 0;
  if ((++walked % 15) == 0)
    __android_log_print(ANDROID_LOG_INFO, "MGSWalk", "walk step=%ld,%ld", std::lround(dx), std::lround(dz));
#endif
}
