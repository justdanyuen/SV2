#pragma once

namespace surround_vis {

enum class VoiceGroup : int {
  Soprano  = 0,
  Mezzo    = 1,
  Alto     = 2,
  Tenor    = 3,
  Baritone = 4,
  Bass     = 5,
  Count    = 6
};

// The voice-group dropdown starts with a "-- Select Group --" placeholder at
// choice index 0, so Soprano is choice 1 but shared-memory group 0.
inline constexpr int kNoGroup = -1;

// Converts a voiceGroup choice index to a shared-memory group id
// (0 = Soprano ... 5 = Bass). Returns kNoGroup for the placeholder or an
// out-of-range index.
constexpr int groupIdFromChoiceIndex(int choiceIndex) noexcept {
  constexpr int groupCount = static_cast<int>(VoiceGroup::Count);
  return (choiceIndex >= 1 && choiceIndex <= groupCount) ? choiceIndex - 1
                                                         : kNoGroup;
}

struct Parameters {
  explicit Parameters(juce::AudioProcessor&);

  juce::AudioParameterChoice& voiceGroup;
  juce::AudioParameterBool&   enabled;
  juce::AudioParameterChoice& role;
  juce::AudioParameterFloat&  analysisTrim;

  JUCE_DECLARE_NON_COPYABLE(Parameters)
  JUCE_DECLARE_NON_MOVEABLE(Parameters)
};

}  // namespace surround_vis
