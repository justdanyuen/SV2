#pragma once

namespace surround_vis {

class PluginProcessor;

class SpectrumVisualizerComponent : public juce::Component {
public:
  explicit SpectrumVisualizerComponent(PluginProcessor& p);
  ~SpectrumVisualizerComponent() override = default;

  void paint(juce::Graphics&) override;
  void resized() override {}

  // Called by PluginEditor's timer every ~33ms to update data.
  void tick();

  // Draw directly into a graphics context with explicit bounds.
  void drawInto(juce::Graphics& g, juce::Rectangle<int> bounds, uint8_t enabledMask = 0x3F);

  // Makes the colliding parts of group curves glow (see MaskingDetector).
  void setShowMasking(bool show) noexcept { showMasking = show; }
  // Groups to focus masking on (bit gi = group gi). 0 = show the worst
  // collisions between any groups.
  void setMaskingFocus(uint8_t mask) noexcept {
    if (mask != masking.focusMask) masking.reset();
    masking.focusMask = mask;
  }
  bool getShowMasking() const noexcept { return showMasking; }

private:

  struct GroupData {
    bool  enabled{false};
    int   colorId{-1};
    float lfeLevel{0.f};
    float bins[kFftBinCount]{};
    float smoothBins[kFftBinCount]{};
  };
  std::array<GroupData, kGroupCount> groups;

  // Summed master curve — average of all enabled groups
  float masterBins[kFftBinCount]{};

  void generateTestData();
  void drawGrid    (juce::Graphics&, juce::Rectangle<float> area) const;
  void drawCurves  (juce::Graphics&, juce::Rectangle<float> area) const;
  void drawLegend  (juce::Graphics&, juce::Rectangle<float> area) const;
  void updateMasking();
  void drawMaskingCurves(juce::Graphics&, juce::Rectangle<float> area) const;
  void drawMaskingLabel (juce::Graphics&, juce::Rectangle<float> area) const;
  float freqToX(float hz, float areaX, float areaW) const;

  // Curves are drawn through log-spaced points with 1/6-octave smoothing.
  static constexpr int   kDisplayPoints    = 240;
  static constexpr float kSmoothingOctaves = 1.f / 6.f;
  static constexpr int   kMaxUnfocusedHighlights = 3;
  using DisplayCurve = std::array<float, static_cast<size_t>(kDisplayPoints)>;
  std::array<DisplayCurve, kGroupCount> displayCurves{};
  DisplayCurve masterDisplay{};

  static float displayPointHz(int index) noexcept;
  void smoothToDisplay(const float* bins, DisplayCurve& out) const;
  void updateDisplayCurves();
  float magnitudeToY(float linear, juce::Rectangle<float> area) const;
  juce::Path curvePath(const DisplayCurve& curve, juce::Rectangle<float> area,
                       int first, int last) const;
  std::vector<int> visibleMaskingBands() const;

  // Maps a linear bin index to an x position using a log frequency scale.
  float binToX(int bin, float areaX, float areaW, double sampleRate) const;

  static juce::Colour groupColour(int id);

  MaskingDetector masking;
  bool            showMasking{true};

  PluginProcessor& svProcessor;
  float testPhase{0.f};
  bool  useTestData{true};
  double cachedSampleRate{48000.0};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumVisualizerComponent)
};

}  // namespace surround_vis
