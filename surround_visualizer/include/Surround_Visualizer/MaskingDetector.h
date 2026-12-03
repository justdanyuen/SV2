#pragma once

namespace surround_vis {

// Finds frequency regions where two or more voice groups compete at similar
// levels, which is where one part is most likely to mask another.
//
// The 20 Hz - 10 kHz display range is split into third-octave bands. In each
// band, every visible group's level is the mean power of its FFT bins. A group
// counts in a band only if it is above the absolute floor and within
// `ownRangeDb` of its own loudest band, so a part's quiet spill doesn't count.
// A band is a collision when at least two groups count and the second loudest
// is within `rangeDb` of the loudest. Severity rises as the two get closer and
// as more groups join in.
//
// With a focus (focusMask != 0) the question changes to "what is covering
// these groups?": a band is flagged when a focused group counts and another
// group is no more than `rangeDb` quieter than it. The louder the other group
// is relative to the focused one, the worse. Only the loudest such group is
// reported for each band.
class MaskingDetector {
public:
  static constexpr int   kBandCount  = 27;      // 1/3-octave, 20 Hz -> ~10 kHz
  static constexpr float kMinFreqHz  = 20.f;
  static constexpr float kMaxFreqHz  = 10000.f;

  struct Settings {
    float floorDb{-50.f};  // ignore groups quieter than this in a band
    float rangeDb{6.f};    // "similar level" window between the top two groups
    float ownRangeDb{15.f};  // band must be this close to the group's own peak band
  };

  struct Band {
    float    lowHz{0.f};
    float    highHz{0.f};
    float    severity{0.f};    // 0 = clear, 1 = worst (smoothed)
    uint8_t  groupMask{0};     // bit gi set = group gi involved
  };

  MaskingDetector() {
    for (int i = 0; i < kBandCount; ++i) {
      auto& b  = bands[static_cast<size_t>(i)];
      b.lowHz  = bandEdgeHz(i);
      b.highHz = juce::jmin(bandEdgeHz(i + 1), kMaxFreqHz);
    }
  }

  static float bandEdgeHz(int index) noexcept {
    return kMinFreqHz * std::pow(2.f, static_cast<float>(index) / 3.f);
  }

  // Instant (unsmoothed) severity for a single band, given each group's band
  // level in dB (only entries where present[gi] is true are considered).
  static float bandSeverity(const float (&levelDb)[kGroupCount],
                            const bool (&present)[kGroupCount],
                            const Settings& s,
                            uint8_t& outMask) noexcept {
    outMask = 0;
    float top1 = -1000.f, top2 = -1000.f;
    for (int gi = 0; gi < kGroupCount; ++gi) {
      if (!present[gi] || levelDb[gi] < s.floorDb) continue;
      if (levelDb[gi] > top1)      { top2 = top1; top1 = levelDb[gi]; }
      else if (levelDb[gi] > top2) { top2 = levelDb[gi]; }
    }
    if (top2 < s.floorDb || top1 - top2 > s.rangeDb) return 0.f;

    int competing = 0;
    for (int gi = 0; gi < kGroupCount; ++gi) {
      if (present[gi] && levelDb[gi] >= s.floorDb && top1 - levelDb[gi] <= s.rangeDb) {
        outMask = static_cast<uint8_t>(outMask | (1u << gi));
        ++competing;
      }
    }
    const float closeness = 1.f - (top1 - top2) / s.rangeDb;            // 0..1
    const float crowding  = static_cast<float>(competing - 2) * 0.25f;  // +0.25 per extra group
    return juce::jlimit(0.f, 1.f, 0.4f + 0.6f * closeness + crowding);
  }

  // Severity for a band when focusing on some groups: the worst case over the
  // focused groups of "another group is close to or louder than me".
  static float focusedBandSeverity(const float (&levelDb)[kGroupCount],
                                   const bool (&present)[kGroupCount],
                                   uint8_t focusMask,
                                   const Settings& s,
                                   uint8_t& outMask) noexcept {
    outMask = 0;
    float worst = 0.f;
    for (int f = 0; f < kGroupCount; ++f) {
      if (!(focusMask & (1u << f)) || !present[f] || levelDb[f] < s.floorDb) continue;
      // Only the loudest other group is reported, to keep the display clear.
      int   loudest = -1;
      float loudestOther = -1000.f;
      for (int o = 0; o < kGroupCount; ++o) {
        if (o == f || !present[o] || levelDb[o] < s.floorDb) continue;
        if (levelDb[o] >= levelDb[f] - s.rangeDb && levelDb[o] > loudestOther) {
          loudest = o;
          loudestOther = levelDb[o];
        }
      }
      if (loudest < 0) continue;
      const auto mask = static_cast<uint8_t>(1u << loudest);
      // -rangeDb (other just quiet enough to matter) -> 0.4, +rangeDb or more -> 1
      const float d = (loudestOther - levelDb[f] + s.rangeDb) / (2.f * s.rangeDb);
      const float sev = juce::jlimit(0.f, 1.f, 0.4f + 0.6f * d);
      outMask = static_cast<uint8_t>(outMask | mask | (1u << f));
      worst = juce::jmax(worst, sev);
    }
    return worst;
  }

  // groupBins[gi] may be nullptr for groups that are hidden or inactive.
  // Bins are linear magnitudes as shown in the spectrum view.
  void update(const std::array<const float*, kGroupCount>& groupBins,
              double sampleRate) {
    const float binHz = static_cast<float>(sampleRate) /
                        (2.f * static_cast<float>(kFftBinCount));
    for (int bi = 0; bi < kBandCount; ++bi) {
      auto& band = bands[static_cast<size_t>(bi)];
      int lo = static_cast<int>(std::ceil(band.lowHz / binHz));
      int hi = static_cast<int>(std::floor(band.highHz / binHz));
      lo = juce::jlimit(1, kFftBinCount - 1, lo);
      hi = juce::jlimit(lo, kFftBinCount - 1, hi);

      for (int gi = 0; gi < kGroupCount; ++gi) {
        const float* bins = groupBins[static_cast<size_t>(gi)];
        if (bins == nullptr) { bandLevelDb[gi][bi] = -100.f; continue; }
        float power = 0.f;
        for (int b = lo; b <= hi; ++b) power += bins[b] * bins[b];
        power /= static_cast<float>(hi - lo + 1);
        bandLevelDb[gi][bi] = juce::Decibels::gainToDecibels(std::sqrt(power), -100.f);
      }
    }

    float peakDb[kGroupCount];
    for (int gi = 0; gi < kGroupCount; ++gi)
      peakDb[gi] = *std::max_element(std::begin(bandLevelDb[gi]), std::end(bandLevelDb[gi]));

    for (int bi = 0; bi < kBandCount; ++bi) {
      auto& band = bands[static_cast<size_t>(bi)];
      float levelDb[kGroupCount]{};
      bool  present[kGroupCount]{};
      for (int gi = 0; gi < kGroupCount; ++gi) {
        levelDb[gi] = bandLevelDb[gi][bi];
        present[gi] = groupBins[static_cast<size_t>(gi)] != nullptr &&
                      levelDb[gi] >= peakDb[gi] - settings.ownRangeDb;
      }

      uint8_t mask = 0;
      const float target = focusMask != 0
          ? focusedBandSeverity(levelDb, present, focusMask, settings, mask)
          : bandSeverity(levelDb, present, settings, mask);
      // Rise quickly, fall slowly, so highlights don't flicker.
      const float rate = target > band.severity ? 0.25f : 0.04f;
      band.severity += (target - band.severity) * rate;
      if (target > 0.f) band.groupMask = mask;
      else if (band.severity < 0.02f) band.groupMask = 0;
    }
  }

  void reset() {
    for (auto& b : bands) { b.severity = 0.f; b.groupMask = 0; }
  }

  const std::array<Band, kBandCount>& getBands() const noexcept { return bands; }
  Settings settings;
  uint8_t  focusMask{0};  // bit gi = focus on group gi; 0 = no focus

private:
  std::array<Band, kBandCount> bands{};
  float bandLevelDb[kGroupCount][kBandCount]{};
};

}  // namespace surround_vis
