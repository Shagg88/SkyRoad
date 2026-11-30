#pragma once
#include <cstdint>
#include <functional>

namespace audio {

constexpr uint32_t kRate = 48000;

// the output's channels: 2 (stereo), or 6 for 5.1 surround ([audio] output = 1; Shagg 2026-11-29) in the order
// front left, front right, centre, LFE, back left, back right; fixed for the run
uint32_t Channels();

// the platform output pulls interleaved float frames of Channels() channels from render
void StartOutput(std::function<void(float* out, uint32_t frames)> render);

}  // namespace audio
