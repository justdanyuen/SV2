#include <gtest/gtest.h>
#include "TestProcessor.h"

namespace surround_vis::test {
namespace {

constexpr double kSampleRate = 48000.0;

// A flat-ish spectrum with one strong region, as linear magnitudes.
std::vector<float> spectrumWithPeak(float lowHz, float highHz, float peakDb,
                                    float floorDb = -70.f) {
  std::vector<float> bins(static_cast<size_t>(kFftBinCount));
  const float binHz = static_cast<float>(kSampleRate) / (2.f * kFftBinCount);
  for (int b = 0; b < kFftBinCount; ++b) {
    const float f = static_cast<float>(b) * binHz;
    const float db = (f >= lowHz && f <= highHz) ? peakDb : floorDb;
    bins[static_cast<size_t>(b)] = juce::Decibels::decibelsToGain(db);
  }
  return bins;
}

const MaskingDetector::Band* bandAt(const MaskingDetector& d, float hz) {
  for (const auto& b : d.getBands())
    if (hz >= b.lowHz && hz < b.highHz) return &b;
  return nullptr;
}

void settle(MaskingDetector& d, const std::array<const float*, kGroupCount>& bins) {
  for (int i = 0; i < 100; ++i) d.update(bins, kSampleRate);
}

}  // namespace

TEST(MaskingDetector, BandsCoverTheDisplayRange) {
  MaskingDetector d;
  const auto& bands = d.getBands();
  EXPECT_FLOAT_EQ(bands.front().lowHz, 20.f);
  EXPECT_FLOAT_EQ(bands.back().highHz, 10000.f);
  for (size_t i = 1; i < bands.size(); ++i)
    EXPECT_FLOAT_EQ(bands[i].lowHz, bands[i - 1].highHz);
}

TEST(MaskingDetector, SeverityNeedsTwoGroupsAtSimilarLevels) {
  MaskingDetector::Settings s;
  uint8_t mask = 0;
  float level[kGroupCount]{-10.f, -12.f, -40.f, -100.f, -100.f, -100.f};
  bool present[kGroupCount]{true, true, true, false, false, false};
  EXPECT_GT(MaskingDetector::bandSeverity(level, present, s, mask), 0.f);
  EXPECT_EQ(mask, 0b000011);

  float apart[kGroupCount]{-10.f, -20.f, -100.f, -100.f, -100.f, -100.f};
  EXPECT_EQ(MaskingDetector::bandSeverity(apart, present, s, mask), 0.f);

  bool alone[kGroupCount]{true, false, false, false, false, false};
  EXPECT_EQ(MaskingDetector::bandSeverity(level, alone, s, mask), 0.f);
}

TEST(MaskingDetector, QuietGroupsBelowFloorDontCollide) {
  MaskingDetector::Settings s;
  uint8_t mask = 0;
  float level[kGroupCount]{-60.f, -61.f, -100.f, -100.f, -100.f, -100.f};
  bool present[kGroupCount]{true, true, false, false, false, false};
  EXPECT_EQ(MaskingDetector::bandSeverity(level, present, s, mask), 0.f);
}

TEST(MaskingDetector, CloserAndMoreCrowdedIsWorse) {
  MaskingDetector::Settings s;
  uint8_t mask = 0;
  bool two[kGroupCount]{true, true, false, false, false, false};
  bool three[kGroupCount]{true, true, true, false, false, false};
  float near[kGroupCount]{-10.f, -10.5f, -11.f, -100.f, -100.f, -100.f};
  float far[kGroupCount]{-10.f, -15.f, -100.f, -100.f, -100.f, -100.f};
  const float sNear  = MaskingDetector::bandSeverity(near, two, s, mask);
  const float sFar   = MaskingDetector::bandSeverity(far, two, s, mask);
  const float sThree = MaskingDetector::bandSeverity(near, three, s, mask);
  EXPECT_GT(sNear, sFar);
  EXPECT_GT(sThree, sNear);
  EXPECT_EQ(mask, 0b000111);
}

TEST(MaskingDetector, FlagsOverlapBetweenTwoGroups) {
  const auto alto  = spectrumWithPeak(200.f, 400.f, -12.f);
  const auto tenor = spectrumWithPeak(250.f, 500.f, -14.f);
  MaskingDetector d;
  settle(d, {nullptr, nullptr, alto.data(), tenor.data(), nullptr, nullptr});

  const auto* overlap = bandAt(d, 300.f);
  ASSERT_NE(overlap, nullptr);
  EXPECT_GT(overlap->severity, 0.4f);
  EXPECT_EQ(overlap->groupMask, (1u << 2) | (1u << 3));

  // Where only one group sings, or neither, there's no collision.
  EXPECT_LT(bandAt(d, 2000.f)->severity, 0.01f);
  EXPECT_LT(bandAt(d, 60.f)->severity, 0.01f);
}

TEST(MaskingDetector, SeparatedGroupsDontCollide) {
  const auto soprano = spectrumWithPeak(800.f, 1600.f, -12.f);
  const auto bass    = spectrumWithPeak(80.f, 200.f, -12.f);
  MaskingDetector d;
  settle(d, {soprano.data(), nullptr, nullptr, nullptr, nullptr, bass.data()});
  for (const auto& b : d.getBands())
    EXPECT_LT(b.severity, 0.01f) << b.lowHz << " Hz";
}

TEST(MaskingDetector, HiddenGroupsAreIgnored) {
  const auto alto  = spectrumWithPeak(200.f, 400.f, -12.f);
  const auto tenor = spectrumWithPeak(250.f, 500.f, -12.f);
  MaskingDetector d;
  settle(d, {nullptr, nullptr, alto.data(), nullptr, nullptr, nullptr});
  EXPECT_LT(bandAt(d, 300.f)->severity, 0.01f);
  juce::ignoreUnused(tenor);
}

TEST(MaskingDetector, SeverityFadesOutAfterCollisionEnds) {
  const auto alto  = spectrumWithPeak(200.f, 400.f, -12.f);
  const auto tenor = spectrumWithPeak(250.f, 500.f, -12.f);
  MaskingDetector d;
  settle(d, {nullptr, nullptr, alto.data(), tenor.data(), nullptr, nullptr});
  ASSERT_GT(bandAt(d, 300.f)->severity, 0.4f);

  d.update({nullptr, nullptr, alto.data(), nullptr, nullptr, nullptr}, kSampleRate);
  EXPECT_GT(bandAt(d, 300.f)->severity, 0.3f);  // falls slowly, no flicker
  settle(d, {nullptr, nullptr, alto.data(), nullptr, nullptr, nullptr});
  EXPECT_LT(bandAt(d, 300.f)->severity, 0.02f);
  EXPECT_EQ(bandAt(d, 300.f)->groupMask, 0);
}

TEST(MaskingDetector, SpillFarBelowAGroupsPeakIsIgnored) {
  // Both groups are loud somewhere else; at 3 kHz they're 30 dB down from
  // their own peaks, so even though they match each other it isn't flagged.
  auto a = spectrumWithPeak(200.f, 300.f, -6.f, -36.f);
  auto b = spectrumWithPeak(600.f, 800.f, -6.f, -36.f);
  MaskingDetector d;
  settle(d, {a.data(), b.data(), nullptr, nullptr, nullptr, nullptr});
  EXPECT_LT(bandAt(d, 3000.f)->severity, 0.01f);
}

TEST(MaskingDetector, FocusFlagsLouderGroupsCoveringTheFocusedOne) {
  MaskingDetector::Settings s;
  uint8_t mask = 0;
  bool present[kGroupCount]{true, true, true, false, false, false};
  // Focus on group 0. Group 1 is 4 dB louder, group 2 is 20 dB quieter.
  float level[kGroupCount]{-20.f, -16.f, -40.f, -100.f, -100.f, -100.f};
  const float sev = MaskingDetector::focusedBandSeverity(level, present, 0b000001, s, mask);
  EXPECT_GT(sev, 0.8f);
  EXPECT_EQ(mask, 0b000011);  // the quieter group isn't involved
}

TEST(MaskingDetector, FocusReportsOnlyTheLoudestOtherGroup) {
  MaskingDetector::Settings s;
  uint8_t mask = 0;
  bool present[kGroupCount]{true, true, true, true, false, false};
  float level[kGroupCount]{-20.f, -18.f, -14.f, -22.f, -100.f, -100.f};
  EXPECT_GT(MaskingDetector::focusedBandSeverity(level, present, 0b000001, s, mask), 0.f);
  EXPECT_EQ(mask, 0b000101);  // focused group 0 + loudest other (group 2)
}

TEST(MaskingDetector, FocusIgnoresCollisionsNotInvolvingFocusedGroups) {
  MaskingDetector::Settings s;
  uint8_t mask = 0;
  bool present[kGroupCount]{true, true, true, false, false, false};
  // Groups 1 and 2 collide; focused group 0 isn't singing in this band.
  float level[kGroupCount]{-65.f, -12.f, -12.f, -100.f, -100.f, -100.f};
  EXPECT_EQ(MaskingDetector::focusedBandSeverity(level, present, 0b000001, s, mask), 0.f);
  EXPECT_EQ(mask, 0);
}

TEST(MaskingDetector, FocusSeverityGrowsAsTheOtherGroupGetsLouder) {
  MaskingDetector::Settings s;
  uint8_t mask = 0;
  bool present[kGroupCount]{true, true, false, false, false, false};
  float quieter[kGroupCount]{-20.f, -25.f, -100.f, -100.f, -100.f, -100.f};
  float louder[kGroupCount]{-20.f, -15.f, -100.f, -100.f, -100.f, -100.f};
  EXPECT_GT(MaskingDetector::focusedBandSeverity(louder, present, 1, s, mask),
            MaskingDetector::focusedBandSeverity(quieter, present, 1, s, mask));
}

TEST(MaskingDetector, FocusedUpdateOnlyShowsTheFocusedGroupsCollisions) {
  const auto alto     = spectrumWithPeak(200.f, 400.f, -12.f);
  const auto tenor    = spectrumWithPeak(250.f, 500.f, -12.f);
  const auto soprano  = spectrumWithPeak(1000.f, 2000.f, -12.f);
  const auto mezzo    = spectrumWithPeak(1200.f, 2400.f, -12.f);
  MaskingDetector d;
  d.focusMask = 1u << 2;  // Alto
  settle(d, {soprano.data(), mezzo.data(), alto.data(), tenor.data(), nullptr, nullptr});
  EXPECT_GT(bandAt(d, 300.f)->severity, 0.4f);
  EXPECT_EQ(bandAt(d, 300.f)->groupMask, (1u << 2) | (1u << 3));
  EXPECT_LT(bandAt(d, 1500.f)->severity, 0.01f);  // Soprano/Mezzo not shown
}

}  // namespace surround_vis::test
