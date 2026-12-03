#include <gtest/gtest.h>
#include "TestProcessor.h"

namespace surround_vis::test {

using CS = juce::AudioChannelSet;

TEST(SpeakerLayoutTest, CoreFormatsAreSupported) {
  for (const auto& set : {CS::mono(), CS::stereo(), CS::quadraphonic(),
                          CS::create5point1(), CS::create7point1(),
                          CS::create7point1point2(), CS::create7point1point4()})
    EXPECT_TRUE(isSupportedLayout(set)) << set.getDescription();
}

TEST(SpeakerLayoutTest, OtherFormatsAreRejected) {
  for (const auto& set : {CS::createLCR(), CS::createLCRS(), CS::create5point0(),
                          CS::create7point0(), CS::create5point1point4(),
                          CS::create9point1point6(), CS::ambisonic(1),
                          CS::discreteChannels(4), CS::disabled()})
    EXPECT_FALSE(isSupportedLayout(set)) << set.getDescription();
}

TEST(SpeakerLayoutTest, EverySupportedChannelHasADisplayPosition) {
  for (const auto& set : {CS::mono(), CS::stereo(), CS::quadraphonic(),
                          CS::create5point1(), CS::create7point1(),
                          CS::create7point1point2(), CS::create7point1point4()}) {
    ASSERT_LE(set.size(), kMaxChannels);
    const auto layout = ChannelLayout::fromChannelSet(set);
    for (int ch = 0; ch < layout.numChannels; ++ch)
      EXPECT_TRUE(layout.speaker(ch).known)
          << set.getDescription() << " channel " << ch;
  }
}

TEST(SpeakerLayoutTest, MonoIsTheCentreSpeaker) {
  // Before this change mono was drawn hard left, as if it were L.
  const auto layout = ChannelLayout::fromChannelSet(CS::mono());
  ASSERT_EQ(layout.numChannels, 1);
  EXPECT_STREQ(layout.speaker(0).label, "C");
  EXPECT_FLOAT_EQ(layout.speaker(0).azimuthDeg, 0.f);
}

TEST(SpeakerLayoutTest, FivePointOneKeepsItsOriginalLook) {
  const auto layout = ChannelLayout::fivePointOne();
  ASSERT_EQ(layout.numChannels, 6);
  // JUCE order L, R, C, LFE, Ls, Rs; display angles as before the change.
  EXPECT_FLOAT_EQ(layout.speaker(0).azimuthDeg, -60.f);
  EXPECT_FLOAT_EQ(layout.speaker(1).azimuthDeg, 60.f);
  EXPECT_FLOAT_EQ(layout.speaker(2).azimuthDeg, 0.f);
  EXPECT_TRUE(layout.isLfe(3));
  EXPECT_FLOAT_EQ(layout.speaker(4).azimuthDeg, -120.f);
  EXPECT_FLOAT_EQ(layout.speaker(5).azimuthDeg, 120.f);
  EXPECT_FALSE(layout.hasHeights());
}

TEST(SpeakerLayoutTest, AtmosBedHasFourHeightsAndOneLfe) {
  const auto layout = ChannelLayout::fromChannelSet(CS::create7point1point4());
  ASSERT_EQ(layout.numChannels, 12);
  int heights = 0, lfes = 0;
  for (int ch = 0; ch < layout.numChannels; ++ch) {
    heights += layout.speaker(ch).isHeight ? 1 : 0;
    lfes    += layout.isLfe(ch) ? 1 : 0;
  }
  EXPECT_EQ(heights, 4);
  EXPECT_EQ(lfes, 1);
  EXPECT_TRUE(layout.hasHeights());
}

TEST(SpeakerLayoutTest, LfeLevelFollowsTheLayout) {
  float rms[kMaxChannels]{};
  rms[3] = 0.5f;
  EXPECT_FLOAT_EQ(lfeRmsOf(ChannelLayout::fivePointOne(), rms), 0.5f);
  // In quad, channel 3 is Rs, not LFE.
  EXPECT_FLOAT_EQ(lfeRmsOf(ChannelLayout::fromChannelSet(CS::quadraphonic()), rms), 0.f);
  EXPECT_FLOAT_EQ(lfeRmsOf(ChannelLayout::fromChannelSet(CS::stereo()), rms), 0.f);
}

TEST(SpeakerLayoutTest, ShortNames) {
  EXPECT_EQ(layoutShortName(CS::create7point1point4()), "7.1.4");
  EXPECT_EQ(layoutShortName(CS::create5point1()), "5.1");
  EXPECT_EQ(layoutShortName(CS::quadraphonic()), "Quad");
}

}  // namespace surround_vis::test
