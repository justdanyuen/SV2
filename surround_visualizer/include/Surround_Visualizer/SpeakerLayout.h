#pragma once

#include <array>
#include <cstdint>

namespace surround_vis {

// Largest channel count SV2 analyses (7.1.4 = 12 channels).
inline constexpr int kMaxChannels = 12;

// Where a speaker sits, for drawing. Angles are display angles in degrees,
// 0 = front, positive = to the listener's right. They are spread wider than
// the real speaker angles so the 5.1 view keeps its original look:
// L/R at 60 degrees and Ls/Rs at 120 degrees.
struct SpeakerInfo {
  bool        known{false};
  bool        isLfe{false};
  bool        isHeight{false};
  float       azimuthDeg{0.f};
  const char* label{""};
};

// Display data for one JUCE channel type.
inline SpeakerInfo speakerInfoFor(juce::AudioChannelSet::ChannelType type) noexcept {
  using CS = juce::AudioChannelSet;
  struct Entry { CS::ChannelType type; SpeakerInfo info; };
  // A table rather than a switch: only these types appear in the supported
  // formats, and -Wswitch-enum would flag every other JUCE channel type.
  static const Entry kTable[] = {
    {CS::left,              {true, false, false,  -60.f, "L"}},
    {CS::right,             {true, false, false,   60.f, "R"}},
    {CS::centre,            {true, false, false,    0.f, "C"}},
    {CS::LFE,               {true, true,  false,    0.f, "LFE"}},
    {CS::leftSurround,      {true, false, false, -120.f, "Ls"}},
    {CS::rightSurround,     {true, false, false,  120.f, "Rs"}},
    {CS::leftSurroundSide,  {true, false, false,  -95.f, "Lss"}},
    {CS::rightSurroundSide, {true, false, false,   95.f, "Rss"}},
    {CS::leftSurroundRear,  {true, false, false, -145.f, "Lrs"}},
    {CS::rightSurroundRear, {true, false, false,  145.f, "Rrs"}},
    {CS::topFrontLeft,      {true, false, true,   -45.f, "Ltf"}},
    {CS::topFrontRight,     {true, false, true,    45.f, "Rtf"}},
    {CS::topRearLeft,       {true, false, true,  -135.f, "Ltr"}},
    {CS::topRearRight,      {true, false, true,   135.f, "Rtr"}},
    {CS::topSideLeft,       {true, false, true,   -90.f, "Lts"}},
    {CS::topSideRight,      {true, false, true,    90.f, "Rts"}},
  };
  for (const auto& e : kTable)
    if (e.type == type) return e.info;
  return {};
}

// The formats SV2 accepts (Justin, 2026-12-03: "core set only").
// The plugin's input and output must be the same one of these.
inline bool isSupportedLayout(const juce::AudioChannelSet& set) {
  using CS = juce::AudioChannelSet;
  return set == CS::mono()
      || set == CS::stereo()
      || set == CS::quadraphonic()
      || set == CS::create5point1()
      || set == CS::create7point1()
      || set == CS::create7point1point2()
      || set == CS::create7point1point4();
}

// Short format name for the UI, e.g. "7.1.4".
inline juce::String layoutShortName(const juce::AudioChannelSet& set) {
  using CS = juce::AudioChannelSet;
  if (set == CS::mono())                return "Mono";
  if (set == CS::stereo())              return "Stereo";
  if (set == CS::quadraphonic())        return "Quad";
  if (set == CS::create5point1())       return "5.1";
  if (set == CS::create7point1())       return "7.1";
  if (set == CS::create7point1point2()) return "7.1.2";
  if (set == CS::create7point1point4()) return "7.1.4";
  return set.getDescription();
}

// The channel types of one instance's bus, in buffer order, as plain bytes
// so they can live in shared memory. A count of 0 means "unknown".
struct ChannelLayout {
  int32_t numChannels{0};
  uint8_t types[kMaxChannels]{};

  static ChannelLayout fromChannelSet(const juce::AudioChannelSet& set) {
    ChannelLayout out;
    const int n = juce::jmin(set.size(), kMaxChannels);
    for (int i = 0; i < n; ++i)
      out.types[i] = static_cast<uint8_t>(set.getTypeOfChannel(i));
    out.numChannels = n;
    return out;
  }

  // Classic 5.1 in JUCE order, used for test-mode animation.
  static ChannelLayout fivePointOne() {
    return fromChannelSet(juce::AudioChannelSet::create5point1());
  }

  juce::AudioChannelSet::ChannelType typeOf(int ch) const noexcept {
    return static_cast<juce::AudioChannelSet::ChannelType>(types[ch]);
  }

  SpeakerInfo speaker(int ch) const noexcept { return speakerInfoFor(typeOf(ch)); }

  bool isLfe(int ch) const noexcept { return speaker(ch).isLfe; }

  bool hasHeights() const noexcept {
    for (int ch = 0; ch < numChannels; ++ch)
      if (speaker(ch).isHeight) return true;
    return false;
  }

  bool operator==(const ChannelLayout& o) const noexcept {
    if (numChannels != o.numChannels) return false;
    for (int i = 0; i < numChannels; ++i)
      if (types[i] != o.types[i]) return false;
    return true;
  }
};

// Combined LFE level of a channel set (power sum, so two LFEs add properly).
inline float lfeRmsOf(const ChannelLayout& layout, const float* rms) noexcept {
  float power = 0.f;
  for (int ch = 0; ch < layout.numChannels; ++ch)
    if (layout.isLfe(ch)) power += rms[ch] * rms[ch];
  return std::sqrt(power);
}

}  // namespace surround_vis
