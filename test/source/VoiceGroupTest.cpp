#include <gtest/gtest.h>
#include "TestProcessor.h"

namespace surround_vis::test {

TEST(VoiceGroup, PlaceholderMapsToNoGroup) {
  EXPECT_EQ(groupIdFromChoiceIndex(0), kNoGroup);
}

TEST(VoiceGroup, ChoicesMapToSharedMemorySlots) {
  // Choice 1 = Soprano -> slot 0 ... choice 6 = Bass -> slot 5.
  EXPECT_EQ(groupIdFromChoiceIndex(1), static_cast<int>(VoiceGroup::Soprano));
  EXPECT_EQ(groupIdFromChoiceIndex(3), static_cast<int>(VoiceGroup::Alto));
  EXPECT_EQ(groupIdFromChoiceIndex(6), static_cast<int>(VoiceGroup::Bass));
}

TEST(VoiceGroup, OutOfRangeMapsToNoGroup) {
  EXPECT_EQ(groupIdFromChoiceIndex(-1), kNoGroup);
  EXPECT_EQ(groupIdFromChoiceIndex(7), kNoGroup);
}

TEST(VoiceGroup, EveryValidGroupFitsASharedMemorySlot) {
  for (int choice = 1; choice <= static_cast<int>(VoiceGroup::Count); ++choice) {
    const int id = groupIdFromChoiceIndex(choice);
    EXPECT_GE(id, 0);
    EXPECT_LT(id, kGroupCount);
  }
}

TEST(VoiceGroup, ParameterDefaultsToPlaceholder) {
  TestProcessor processor;
  const auto& voiceGroup = processor.parameters.voiceGroup;
  EXPECT_EQ(voiceGroup.choices.size(), 1 + static_cast<int>(VoiceGroup::Count));
  EXPECT_EQ(voiceGroup.getIndex(), 0);
  EXPECT_EQ(voiceGroup.choices[0], "-- Select Group --");
  EXPECT_EQ(voiceGroup.choices[1], "Soprano");
  EXPECT_EQ(voiceGroup.choices[6], "Bass");
}

}  // namespace surround_vis::test
