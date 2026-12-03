#include "surround_plugin.h"

namespace surround_vis {

SpectrumVisualizerComponent::SpectrumVisualizerComponent(PluginProcessor& p)
    : svProcessor(p) {
  for (int i = 0; i < 30; ++i)
    generateTestData();
}

// =========================================================================
// Timer
// =========================================================================
void SpectrumVisualizerComponent::tick() {
  cachedSampleRate = svProcessor.getSampleRateThreadSafe();
  if (cachedSampleRate <= 0.0) cachedSampleRate = 44100.0;

  const bool audioRunning = svProcessor.isAudioRunning();
  bool anyReal = false;
  for (int gi = 0; gi < kGroupCount && audioRunning; ++gi) {
    PluginProcessor::GroupSnapshot snap;
    if (svProcessor.readGroupSnapshot(gi, snap) && snap.enabled) {
      anyReal = true;
      auto& g  = groups[static_cast<size_t>(gi)];
      g.enabled  = true;
      g.colorId  = snap.colorId;
      g.lfeLevel = lfeRmsOf(snap.layout, snap.rms);
      for (int b = 0; b < kFftBinCount; ++b) {
        g.bins[b]        = snap.fft[b];
        // Attack fast (0.4f), decay slow (0.08f) — classic RTA ballistics.
        const float target = snap.fft[b];
        const float rate   = target > g.smoothBins[b] ? 0.10f : 0.02f;
        g.smoothBins[b]   += (target - g.smoothBins[b]) * rate;
      }
    } else {
      // Slot went stale — decay bins to zero so the curve fades out
      // rather than freezing at its last value.
      auto& grp = groups[static_cast<size_t>(gi)];
      bool anyNonZero = false;
      for (int b = 0; b < kFftBinCount; ++b) {
        grp.smoothBins[b] *= 0.96f;
        if (grp.smoothBins[b] > 0.0001f) anyNonZero = true;
      }
      grp.lfeLevel *= 0.85f;
      if (!anyNonZero) grp.enabled = false;
    }
    // Do NOT set enabled=false here — generateTestData() handles
    // that when no real slots are active.
  }

  // Compute summed master curve — average of all enabled groups
  std::fill(std::begin(masterBins), std::end(masterBins), 0.f);
  int enabledCount = 0;
  for (int gi = 0; gi < kGroupCount; ++gi) {
    if (!groups[static_cast<size_t>(gi)].enabled) continue;
    enabledCount++;
    for (int b = 0; b < kFftBinCount; ++b)
      masterBins[b] += groups[static_cast<size_t>(gi)].smoothBins[b];
  }
  if (enabledCount > 0) {
    const float inv = 1.f / static_cast<float>(enabledCount);
    for (int b = 0; b < kFftBinCount; ++b)
      masterBins[b] *= inv;
  }

  testPhase += 0.05f;

  if (!anyReal) {
    useTestData = true;
    generateTestData();
  } else {
    useTestData = false;
  }

}

// =========================================================================
// Test data
// =========================================================================
void SpectrumVisualizerComponent::generateTestData() {
  // Voice group frequency peaks: [fundamental, formant]
  // Based on real choral voice ranges:
  // Soprano  F4-C6  ~350-1050Hz fundamental, formants 2-4kHz
  // Mezzo    A3-A5  ~220-880Hz  fundamental, formants 1.5-3.5kHz
  // Alto     F3-F5  ~175-700Hz  fundamental, formants 1-3kHz
  // Tenor    C3-C5  ~130-520Hz  fundamental, formants 1-2.5kHz
  // Baritone A2-A4  ~110-440Hz  fundamental, formants 0.8-2kHz
  // Bass     E2-E4  ~82-330Hz   fundamental, formants 0.6-1.5kHz
  const float peaks[kGroupCount][2] = {
    {500.f,  3000.f},   // Soprano
    {350.f,  2500.f},   // Mezzo
    {260.f,  2000.f},   // Alto
    {200.f,  1500.f},   // Tenor
    {160.f,  1200.f},   // Baritone
    {100.f,   800.f},   // Bass
  };
  const float amps[kGroupCount] = {.70f,.65f,.60f,.55f,.50f,.60f};
  const float baseLfe[kGroupCount] = {.04f,.12f,.08f,.16f,.22f,.38f};

  for (int gi = 0; gi < kGroupCount; ++gi) {
    auto& g   = groups[static_cast<size_t>(gi)];
    g.enabled = true;
    g.colorId = gi;

    const float lw = 0.10f * std::sin(testPhase * 1.3f + static_cast<float>(gi) * 0.8f);
    g.lfeLevel = juce::jlimit(0.f, 1.f, baseLfe[gi] + lw);

    for (int b = 0; b < kFftBinCount; ++b) {
      // Map bin to frequency (log scale approximation)
      // Map bin to frequency using same log scale as the display
      const float binHz = static_cast<float>(cachedSampleRate) / (2.f * kFftBinCount);
      const float freq  = juce::jmax(20.f, static_cast<float>(b) * binHz);
      const float p1   = peaks[gi][0], p2 = peaks[gi][1];
      const float amp  = amps[gi];
      const float v1   = amp * std::exp(-std::pow((freq - p1) / (p1 * 0.6f), 2.f));
      const float v2   = amp * 0.45f * std::exp(-std::pow((freq - p2) / (p2 * 0.5f), 2.f));
      const float breath = 0.20f * std::sin(testPhase * 0.5f + static_cast<float>(gi) * 1.1f);
      const float wobble = 0.08f * std::sin(testPhase * 1.5f + static_cast<float>(gi) * 0.9f + static_cast<float>(b) * 0.05f);
      const float raw  = juce::jlimit(0.f, 1.f, (v1 + v2) * (1.f + breath) + wobble);
      g.bins[b] = raw;
      if (g.smoothBins[b] < 0.001f)
        g.smoothBins[b] = raw;
      else
        g.smoothBins[b] += (raw - g.smoothBins[b]) * 0.15f;
    }
  }
}

// =========================================================================
// Paint
// =========================================================================
void SpectrumVisualizerComponent::paint(juce::Graphics& g) {
  const auto clip = g.getClipBounds();
  const auto bounds = (clip.getWidth() > 0 && clip.getHeight() > 0)
      ? clip.toFloat()
      : getLocalBounds().toFloat();
  const float legendH = 20.f;
  const auto plotArea = bounds.withTrimmedBottom(legendH).reduced(40.f, 12.f);

  g.fillAll(juce::Colour(0xff0e0e12));

  updateDisplayCurves();
  drawGrid  (g, plotArea);
  drawCurves(g, plotArea);
  drawLegend(g, bounds.withTop(bounds.getBottom() - legendH));

  if (useTestData) {
    g.setColour(juce::Colour(0x44ffffff));
    g.setFont(juce::Font(juce::FontOptions().withHeight(10.f)));
    g.drawText("test mode — no audio", 8,
               getHeight() - 18, 200, 14,
               juce::Justification::left);
  }


}

// =========================================================================
// drawInto — called from editor paint() with explicit bounds
// =========================================================================
void SpectrumVisualizerComponent::drawInto(juce::Graphics& g,
                                            juce::Rectangle<int> bounds,
                                            uint8_t enabledMask) {
  if (bounds.getWidth() < 10 || bounds.getHeight() < 10) return;

  // Fill entire background using integer coords directly
  g.setColour(juce::Colour(0xff0e0e12));
  g.fillRect(bounds.getX(), bounds.getY(),
             bounds.getWidth(), bounds.getHeight());

  juce::Graphics::ScopedSaveState state(g);
  g.setOrigin(bounds.getTopLeft());

  const auto fb     = bounds.withZeroOrigin().toFloat();
  const float legendH = 20.f;
  const auto plotArea = fb.withTrimmedBottom(legendH).reduced(40.f, 12.f);

  // Wall-clock animation for test mode
  if (useTestData) {
    const float t = static_cast<float>(
        juce::Time::getMillisecondCounterHiRes() * 0.001);
    const float peaks[kGroupCount][2] = {
      {500.f,3000.f},{350.f,2500.f},{260.f,2000.f},
      {200.f,1500.f},{160.f,1200.f},{100.f,800.f}
    };
    const float amps[kGroupCount] = {.70f,.65f,.60f,.55f,.50f,.60f};
    for (int gi = 0; gi < kGroupCount; ++gi) {
      auto& grp = groups[static_cast<size_t>(gi)];
      const float breath = 0.20f * std::sin(t * 0.5f + static_cast<float>(gi) * 1.1f);
      for (int b = 0; b < kFftBinCount; ++b) {
        const float binHz = static_cast<float>(cachedSampleRate) / (2.f * kFftBinCount);
        const float freq  = juce::jmax(20.f, static_cast<float>(b) * binHz);
        const float p1 = peaks[gi][0], p2 = peaks[gi][1], amp = amps[gi];
        const float v1 = amp * std::exp(-std::pow((freq-p1)/(p1*.6f),2.f));
        const float v2 = amp*.45f*std::exp(-std::pow((freq-p2)/(p2*.5f),2.f));
        const float wobble = 0.08f * std::sin(t * 1.5f + static_cast<float>(gi) * 0.9f + static_cast<float>(b) * 0.05f);
        const float raw = juce::jlimit(0.f, 1.f, (v1+v2)*(1.f+breath)+wobble);
        grp.bins[b] = raw;
        if (grp.smoothBins[b] < 0.001f)
          grp.smoothBins[b] = raw;
        else
          grp.smoothBins[b] += (raw - grp.smoothBins[b]) * 0.10f;
      }
    }
  }

  // Apply visibility mask
  bool savedEnabled[kGroupCount];
  for (int gi = 0; gi < kGroupCount; ++gi) {
    savedEnabled[gi] = groups[static_cast<size_t>(gi)].enabled;
    if (!(enabledMask & (1u << gi)))
      groups[static_cast<size_t>(gi)].enabled = false;
  }

  updateMasking();
  updateDisplayCurves();

  drawGrid  (g, plotArea);
  drawCurves(g, plotArea);
  if (showMasking) {
    drawMaskingCurves(g, plotArea);
    drawMaskingLabel(g, plotArea);
  }
  drawLegend(g, fb.withTop(fb.getBottom() - legendH));

  for (int gi = 0; gi < kGroupCount; ++gi)
    groups[static_cast<size_t>(gi)].enabled = savedEnabled[gi];

  if (useTestData) {
    g.setColour(juce::Colour(0x44ffffff));
    g.setFont(juce::Font(juce::FontOptions().withHeight(10.f)));
    g.drawText("test mode — no audio", 8,
               bounds.getHeight() - 18, 200, 14,
               juce::Justification::left);
  }
}

// =========================================================================
// Drawing helpers
// =========================================================================
void SpectrumVisualizerComponent::drawGrid(juce::Graphics& g,
                                            juce::Rectangle<float> a) const {
  // Capped at 10kHz — covers full vocal range with useful harmonic detail
  const float freqMarkers[] = {40.f, 80.f, 160.f, 315.f, 630.f,
                                1250.f, 2500.f, 5000.f, 10000.f};
  const char* freqLabels[]  = {"40","80","160","315","630",
                                "1.2k","2.5k","5k","10k"};

  g.setColour(juce::Colour(0xff1e1e26));
  g.setFont(juce::Font(juce::FontOptions().withHeight(9.f)));

  // Horizontal amplitude grid lines
  for (float v : {0.25f, 0.5f, 0.75f, 1.0f}) {
    const float y = a.getY() + a.getHeight() * (1.f - v);
    g.drawHorizontalLine(static_cast<int>(y), a.getX(), a.getRight());
    g.setColour(juce::Colour(0xff444444));
    g.drawText(juce::String(static_cast<int>(v * 100)) + "%",
               0, static_cast<int>(y) - 6, 36, 12,
               juce::Justification::right);
    g.setColour(juce::Colour(0xff1e1e26));
  }

  // Vertical frequency grid lines (log spaced)
  const float minFreq = 20.f, maxFreq = 10000.f;
  for (int i = 0; i < 9; ++i) {
    const float freq = freqMarkers[i];
    const float logX = a.getX() + a.getWidth() *
        (std::log10(freq / minFreq) / std::log10(maxFreq / minFreq));
    g.drawVerticalLine(static_cast<int>(logX), a.getY(), a.getBottom());
    g.setColour(juce::Colour(0xff444444));
    g.drawText(freqLabels[i],
               static_cast<int>(logX) - 14,
               static_cast<int>(a.getBottom()) + 2,
               28, 12, juce::Justification::centred);
    g.setColour(juce::Colour(0xff1e1e26));
  }
}

// =========================================================================
// Display smoothing
// =========================================================================
float SpectrumVisualizerComponent::displayPointHz(int index) noexcept {
  const float t = static_cast<float>(index) / static_cast<float>(kDisplayPoints - 1);
  return 20.f * std::pow(10000.f / 20.f, t);
}

// Resamples FFT bins onto log-spaced display points with fractional-octave
// smoothing (power average over +/- half the smoothing width). At low
// frequencies, where a point falls between bins, it interpolates instead.
void SpectrumVisualizerComponent::smoothToDisplay(const float* bins,
                                                  DisplayCurve& out) const {
  const float binHz = static_cast<float>(cachedSampleRate) /
                      (2.f * static_cast<float>(kFftBinCount));
  const float halfWidth = std::pow(2.f, kSmoothingOctaves * 0.5f);
  for (int i = 0; i < kDisplayPoints; ++i) {
    const float f  = displayPointHz(i);
    const float lo = f / halfWidth / binHz;
    const float hi = f * halfWidth / binHz;
    const int bLo = juce::jlimit(1, kFftBinCount - 1, static_cast<int>(std::ceil(lo)));
    const int bHi = juce::jlimit(1, kFftBinCount - 1, static_cast<int>(std::floor(hi)));
    float value;
    if (bHi - bLo < 2) {
      const float pos  = juce::jlimit(1.f, static_cast<float>(kFftBinCount - 2), f / binHz);
      const int   b0   = static_cast<int>(pos);
      const float frac = pos - static_cast<float>(b0);
      value = bins[b0] + (bins[b0 + 1] - bins[b0]) * frac;
    } else {
      float power = 0.f;
      for (int b = bLo; b <= bHi; ++b) power += bins[b] * bins[b];
      value = std::sqrt(power / static_cast<float>(bHi - bLo + 1));
    }
    out[static_cast<size_t>(i)] = value;
  }
}

void SpectrumVisualizerComponent::updateDisplayCurves() {
  for (int gi = 0; gi < kGroupCount; ++gi)
    smoothToDisplay(groups[static_cast<size_t>(gi)].smoothBins,
                    displayCurves[static_cast<size_t>(gi)]);
  smoothToDisplay(masterBins, masterDisplay);
}

float SpectrumVisualizerComponent::magnitudeToY(float linear,
                                                juce::Rectangle<float> a) const {
  const float dB = juce::Decibels::gainToDecibels(juce::jlimit(0.00001f, 1.f, linear));
  const float v  = juce::jlimit(0.f, 1.f, (dB + 80.f) / 80.f);
  return a.getY() + a.getHeight() * (1.f - v);
}

// Smooth path through display points [first, last] using quadratic segments
// between midpoints.
juce::Path SpectrumVisualizerComponent::curvePath(const DisplayCurve& curve,
                                                  juce::Rectangle<float> a,
                                                  int first, int last) const {
  juce::Path p;
  auto pt = [&](int i) {
    return juce::Point<float>(freqToX(displayPointHz(i), a.getX(), a.getWidth()),
                              magnitudeToY(curve[static_cast<size_t>(i)], a));
  };
  if (last <= first) return p;
  p.startNewSubPath(pt(first));
  for (int i = first + 1; i < last; ++i) {
    const auto c = pt(i);
    const auto n = pt(i + 1);
    p.quadraticTo(c, (c + n) * 0.5f);
  }
  p.lineTo(pt(last));
  return p;
}

void SpectrumVisualizerComponent::drawCurves(juce::Graphics& g,
                                              juce::Rectangle<float> a) const {
  // Summed master curve first — behind group curves, subtle gray
  {
    const auto masterCurve = curvePath(masterDisplay, a, 0, kDisplayPoints - 1);
    juce::Path filled = masterCurve;
    filled.lineTo(a.getRight(), a.getBottom());
    filled.lineTo(a.getX(), a.getBottom());
    filled.closeSubPath();
    g.setColour(juce::Colour(0x22ffffff));
    g.fillPath(filled);
    g.setColour(juce::Colour(0x55ffffff));
    g.strokePath(masterCurve, juce::PathStrokeType(1.f));
  }

  // When masking is focused on some groups, the others step back.
  const uint8_t focus = masking.focusMask;

  for (int gi = 0; gi < kGroupCount; ++gi) {
    const auto& grp = groups[static_cast<size_t>(gi)];
    if (!grp.enabled) continue;

    const juce::Colour col = groupColour(grp.colorId);
    const float lfe        = grp.lfeLevel;
    const bool  dimmed     = showMasking && focus != 0 && !(focus & (1u << gi));
    const float dim        = dimmed ? 0.45f : 1.f;

    const auto curve = curvePath(displayCurves[static_cast<size_t>(gi)], a,
                                 0, kDisplayPoints - 1);

    // Filled area
    juce::Path filled = curve;
    filled.lineTo(a.getRight(), a.getBottom());
    filled.lineTo(a.getX(), a.getBottom());
    filled.closeSubPath();
    g.setColour(col.withAlpha((0.05f + lfe * 0.07f) * dim));
    g.fillPath(filled);

    // Curve stroke — brightens with LFE
    g.setColour(col.withAlpha((0.75f + lfe * 0.20f) * dim));
    g.strokePath(curve, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
  }
}

void SpectrumVisualizerComponent::drawLegend(juce::Graphics& g,
                                              juce::Rectangle<float> a) const {
  static const char* names[] = {"Soprano","Mezzo","Alto","Tenor","Baritone","Bass"};
  const float itemW = a.getWidth() / static_cast<float>(kGroupCount);
  g.setFont(juce::Font(juce::FontOptions().withHeight(10.f)));
  for (int gi = 0; gi < kGroupCount; ++gi) {
    if (!groups[static_cast<size_t>(gi)].enabled) continue;
    const float x = a.getX() + itemW * static_cast<float>(gi);
    const juce::Colour col = groupColour(gi);
    g.setColour(col);
    g.fillRect(x + 4.f, a.getCentreY() - 4.f, 10.f, 8.f);
    g.setColour(juce::Colour(0xff888888));
    g.drawText(names[gi],
               static_cast<int>(x + 18.f),
               static_cast<int>(a.getY()),
               static_cast<int>(itemW - 20.f),
               static_cast<int>(a.getHeight()),
               juce::Justification::centredLeft);
  }
}

// =========================================================================
// Masking detection
// =========================================================================
namespace {
const char* const kGroupNames[kGroupCount] = {
    "Soprano", "Mezzo", "Alto", "Tenor", "Baritone", "Bass"};

juce::Colour severityColour(float severity) {
  // Amber for mild overlap through to red for a strong collision.
  return juce::Colour(0xffE8A33D).interpolatedWith(juce::Colour(0xffE5484D),
                                                   juce::jlimit(0.f, 1.f, severity));
}

juce::String formatHz(float hz) {
  return hz >= 1000.f ? juce::String(hz / 1000.f, 1) + "k"
                      : juce::String(juce::roundToInt(hz));
}
}  // namespace

void SpectrumVisualizerComponent::updateMasking() {
  if (!showMasking) { masking.reset(); return; }
  std::array<const float*, kGroupCount> bins{};
  for (int gi = 0; gi < kGroupCount; ++gi) {
    const auto& grp = groups[static_cast<size_t>(gi)];
    if (grp.enabled)
      bins[static_cast<size_t>(gi)] = grp.smoothBins;
  }
  masking.update(bins, cachedSampleRate);
}

float SpectrumVisualizerComponent::freqToX(float hz, float areaX, float areaW) const {
  const float minFreq = 20.f, maxFreq = 10000.f;
  const float t = std::log10(juce::jmax(minFreq, hz) / minFreq) /
                  std::log10(maxFreq / minFreq);
  return areaX + areaW * juce::jlimit(0.f, 1.f, t);
}

// The colliding part of each involved group's curve glows in that group's
// colour, with a small amber-to-red marker on the frequency axis.
void SpectrumVisualizerComponent::drawMaskingCurves(juce::Graphics& g,
                                                     juce::Rectangle<float> a) const {
  for (int bi : visibleMaskingBands()) {
    const auto& band = masking.getBands()[static_cast<size_t>(bi)];
    // Display points covering this band (one extra each side so it joins up).
    int first = kDisplayPoints - 1, last = 0;
    for (int i = 0; i < kDisplayPoints; ++i) {
      const float f = displayPointHz(i);
      if (f >= band.lowHz && f <= band.highHz) {
        first = juce::jmin(first, i);
        last  = juce::jmax(last, i);
      }
    }
    first = juce::jmax(0, first - 1);
    last  = juce::jmin(kDisplayPoints - 1, last + 1);
    if (last <= first) continue;

    for (int gi = 0; gi < kGroupCount; ++gi) {
      if (!(band.groupMask & (1u << gi))) continue;
      if (!groups[static_cast<size_t>(gi)].enabled) continue;
      const auto seg = curvePath(displayCurves[static_cast<size_t>(gi)], a, first, last);
      const auto col = groupColour(gi);
      g.setColour(col.withAlpha(0.18f * band.severity));
      g.strokePath(seg, juce::PathStrokeType(9.f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
      g.setColour(col.brighter(0.4f).withAlpha(0.5f + 0.5f * band.severity));
      g.strokePath(seg, juce::PathStrokeType(3.f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
    }
    const float x1 = freqToX(band.lowHz,  a.getX(), a.getWidth());
    const float x2 = freqToX(band.highHz, a.getX(), a.getWidth());
    g.setColour(severityColour(band.severity).withAlpha(0.4f + 0.6f * band.severity));
    g.fillRect(juce::Rectangle<float>(x1 + 0.5f, a.getBottom() - 3.f, x2 - x1 - 1.f, 3.f));
  }
}

// With no focus, only the few worst bands are drawn so the view stays
// readable. With a focus, every collision involving the focused groups shows.
std::vector<int> SpectrumVisualizerComponent::visibleMaskingBands() const {
  const auto& bands = masking.getBands();
  std::vector<int> idx;
  for (int i = 0; i < MaskingDetector::kBandCount; ++i)
    if (bands[static_cast<size_t>(i)].severity >= 0.15f) idx.push_back(i);
  if (masking.focusMask == 0 && static_cast<int>(idx.size()) > kMaxUnfocusedHighlights) {
    std::sort(idx.begin(), idx.end(), [&](int x, int y) {
      return bands[static_cast<size_t>(x)].severity > bands[static_cast<size_t>(y)].severity;
    });
    idx.resize(static_cast<size_t>(kMaxUnfocusedHighlights));
  }
  return idx;
}

// Names the worst collision, e.g. "Tenor + Baritone  160-250 Hz".
void SpectrumVisualizerComponent::drawMaskingLabel(juce::Graphics& g,
                                                    juce::Rectangle<float> a) const {
  const auto& bands = masking.getBands();
  int worst = -1;
  for (int i = 0; i < MaskingDetector::kBandCount; ++i)
    if (bands[static_cast<size_t>(i)].severity > 0.3f &&
        (worst < 0 || bands[static_cast<size_t>(i)].severity > bands[static_cast<size_t>(worst)].severity))
      worst = i;
  if (worst < 0) return;

  // Widen to neighbouring bands with the same groups, so the range reads naturally.
  const uint8_t mask = bands[static_cast<size_t>(worst)].groupMask;
  int lo = worst, hi = worst;
  while (lo > 0 && bands[static_cast<size_t>(lo - 1)].groupMask == mask &&
         bands[static_cast<size_t>(lo - 1)].severity > 0.3f) --lo;
  while (hi < MaskingDetector::kBandCount - 1 && bands[static_cast<size_t>(hi + 1)].groupMask == mask &&
         bands[static_cast<size_t>(hi + 1)].severity > 0.3f) ++hi;

  // With a focus: "Alto masked by Tenor". Otherwise: "Alto + Tenor".
  juce::StringArray focused, others;
  for (int gi = 0; gi < kGroupCount; ++gi) {
    if (!(mask & (1u << gi))) continue;
    if (masking.focusMask & (1u << gi)) focused.add(kGroupNames[gi]);
    else                                others.add(kGroupNames[gi]);
  }
  const juce::String who = (masking.focusMask != 0 && focused.size() > 0 && others.size() > 0)
      ? focused.joinIntoString(" + ") + " masked by " + others.joinIntoString(" + ")
      : focused.joinIntoString(" + ") + (focused.isEmpty() ? "" : " + ") + others.joinIntoString(" + ");

  const juce::String text = who + "   " +
      formatHz(bands[static_cast<size_t>(lo)].lowHz) + "-" +
      formatHz(bands[static_cast<size_t>(hi)].highHz) + " Hz";

  const auto font = juce::Font(juce::FontOptions().withHeight(11.f));
  g.setFont(font);
  const float w = juce::GlyphArrangement::getStringWidth(font, text) + 22.f;
  const auto box = juce::Rectangle<float>(a.getRight() - w - 6.f, a.getY() + 8.f, w, 18.f);
  g.setColour(juce::Colour(0xdd16161c));
  g.fillRoundedRectangle(box, 4.f);
  const auto col = severityColour(bands[static_cast<size_t>(worst)].severity);
  g.setColour(col);
  g.fillEllipse(box.getX() + 7.f, box.getCentreY() - 3.f, 6.f, 6.f);
  g.setColour(juce::Colour(0xffcccccc));
  g.drawText(text, box.withTrimmedLeft(18.f).toNearestInt(), juce::Justification::centredLeft);
}

// =========================================================================
// Frequency mapping
// =========================================================================
float SpectrumVisualizerComponent::binToX(int bin, float areaX,
                                           float areaW,
                                           double sampleRate) const {
  // FFT bin frequency: bin * (sampleRate / fftSize)
  // fftSize = kFftBinCount * 2 = 2048
  const float binHz   = static_cast<float>(sampleRate) / (2.f * static_cast<float>(kFftBinCount));
  const float freq    = juce::jmax(20.f, static_cast<float>(juce::jmax(1, bin)) * binHz);
  const float minFreq = 20.f, maxFreq = 10000.f;
  const float logFreq = std::log10(freq / minFreq) / std::log10(maxFreq / minFreq);
  return areaX + areaW * juce::jlimit(0.f, 1.f, logFreq);
}

// =========================================================================
// Colour table
// =========================================================================
juce::Colour SpectrumVisualizerComponent::groupColour(int id) {
  static const juce::Colour colours[kGroupCount] = {
    juce::Colour(0xff7F77DD),
    juce::Colour(0xffD4537E),
    juce::Colour(0xff378ADD),
    juce::Colour(0xff1D9E75),
    juce::Colour(0xffBA7517),
    juce::Colour(0xffD85A30),
  };
  if (id >= 0 && id < kGroupCount) return colours[id];
  return juce::Colours::white;
}

}  // namespace surround_vis
