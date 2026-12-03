#pragma once

namespace surround_vis {

class PluginProcessor;

class SurroundVisualizerComponent : public juce::Component {
public:
  explicit SurroundVisualizerComponent(PluginProcessor& p);
  ~SurroundVisualizerComponent() override = default;

  void paint(juce::Graphics&) override;
  void resized() override {}

  // Called by PluginEditor's timer every ~33ms to update data.
  void tick();

  // Draw directly into a graphics context with explicit bounds.
  // Used when the editor calls this from its own paint() method.
  void drawInto(juce::Graphics& g, juce::Rectangle<int> bounds, uint8_t enabledMask = 0x3F);

  // For mockup renders: feed a group directly, bypassing shared memory.
  void setGroupForPreview(int groupIdx, const ChannelLayout& layout,
                          const float* rms, float lfe);

private:

  // -----------------------------------------------------------------------
  // Snapshot data — written on timer thread, read on paint thread (same
  // message thread, so no lock needed).
  // -----------------------------------------------------------------------
  struct GroupData {
    bool  enabled{false};
    int   colorId{-1};
    ChannelLayout layout{ChannelLayout::fivePointOne()};
    std::array<float, kMaxChannels> chRms{};  // smoothed, per layout channel
    float lfeRms{0.f};
    float lfeSmooth{0.f};
    float lfePeak{0.f};       // peak hold value
    int   lfePeakHoldTicks{0}; // frames since peak was set
  };
  std::array<GroupData, kGroupCount> groups;

  // -----------------------------------------------------------------------
  // Drawing helpers
  // -----------------------------------------------------------------------
  void drawGrid        (juce::Graphics&, float cx, float cy, float maxR) const;
  void drawSpeakers    (juce::Graphics&, float cx, float cy, float maxR) const;
  void drawHeightSpeakers(juce::Graphics&, float cx, float cy, float ringR) const;
  void drawHeightMiniView(juce::Graphics&, float W) const;
  bool anyHeights() const;
  void drawLfeZone     (juce::Graphics&, float cx, float cy, float maxR) const;
  void drawLfeArcs     (juce::Graphics&, float cx, float cy, float maxR) const;
  enum class Speakers { All, Bed, Heights };
  void drawPolarCurves (juce::Graphics&, float cx, float cy, float maxR,
                        Speakers which = Speakers::All,
                        bool labels = true) const;
  void drawListener    (juce::Graphics&, float cx, float cy) const;
  void drawLfeMeterStrip(juce::Graphics&, float W, float H) const;

  // Interpolated polar level for a group at a given angle (radians).
  // Uses every directional channel of the group's layout — LFE excluded.
  float polarLevel(int groupIdx, float angleRad, Speakers which = Speakers::All) const;

  // Test mode drives the five 5.1 directions: L, R, C, Ls, Rs.
  static void setTestDirection(GroupData& grp, int dir, float value);

  // Speakers to draw: the union of the layouts of every visible group,
  // so a 7.1.4 Soprano and a 5.1 Bass both get their speakers shown.
  std::vector<juce::AudioChannelSet::ChannelType> speakersToDraw() const;

  // Geometry — angles in radians, canvas convention (0=right, CW positive).
  // Speaker display azimuth 0 (front) is 12 o'clock, so canvas = 270 + az.
  // In 5.1: C=12, R=~2, Rs=~4:30, Ls=~7:30, L=~9:30, LFE zone=6
  static constexpr float DEG = juce::MathConstants<float>::pi / 180.f;
  static float canvasAngle(float azimuthDeg) noexcept {
    return (270.f + azimuthDeg) * DEG;
  }

  static constexpr int POLAR_STEPS = 360;
  static constexpr int SMOOTH_HALF = 4;

  // Color table matching the voice group order
  static juce::Colour groupColour(int id);

  PluginProcessor& svProcessor;

  // Test-mode phase accumulator — produces animated dummy data when
  // no real audio is flowing.
  float testPhase{0.f};
  bool  useTestData{true};

  void generateTestData();

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SurroundVisualizerComponent)
};

}  // namespace surround_vis
