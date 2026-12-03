#pragma once

namespace surround_vis {

// Keeps the most recent `Size` samples of one channel, so every FFT frame sees
// a full window of real audio. Without it each ~33 ms frame (about 1,600
// samples at 48 kHz) only partly filled a 2,048-sample FFT, and the zero-padded
// tail made the spectrum jagged and jumpy.
template <int Size>
class AnalysisWindow {
public:
  void push(const float* samples, int count) {
    if (count <= 0) return;
    if (count >= Size) {
      std::copy_n(samples + (count - Size), Size, buffer.begin());
    } else {
      std::move(buffer.begin() + count, buffer.end(), buffer.begin());
      std::copy_n(samples, count, buffer.end() - count);
    }
    hasData = true;
  }

  void reset() {
    buffer.fill(0.f);
    hasData = false;
  }

  bool hasAnyData() const noexcept { return hasData; }
  const std::array<float, static_cast<size_t>(Size)>& samples() const noexcept { return buffer; }

private:
  std::array<float, static_cast<size_t>(Size)> buffer{};
  bool hasData{false};
};

}  // namespace surround_vis
