#include "surround_plugin.h"

namespace surround_vis {

SurroundVisualizerComponent::SurroundVisualizerComponent(PluginProcessor& p)
    : svProcessor(p) {
  for (int i = 0; i < 30; ++i)
    generateTestData();
}



// =========================================================================
// Timer — pull snapshots from shared memory, fall back to test data
// =========================================================================
void SurroundVisualizerComponent::tick() {
  // Only use real data if the processor is actually running audio.
  // This prevents stale shared memory from blocking test mode.
  const bool audioRunning = svProcessor.isAudioRunning();
  bool anyReal = false;

  if (audioRunning) {
    for (int gi = 0; gi < kGroupCount; ++gi) {
      PluginProcessor::GroupSnapshot snap;
      if (svProcessor.readGroupSnapshot(gi, snap) && snap.enabled) {
        anyReal = true;
        auto& g = groups[static_cast<size_t>(gi)];
        g.enabled = true;
        g.colorId = snap.colorId;
        // Smooth raw RMS values to avoid choppy polar curve movement.
        // Asymmetric smoothing: fast attack (0.45f) slow decay (0.10f)
        // gives snappy transient response with smooth falloff.
        const auto rmsLerp = [](float cur, float tgt) {
          const float rate = tgt > cur ? 0.45f : 0.10f;
          return cur + (tgt - cur) * rate;
        };
        if (!(g.layout == snap.layout)) {  // format changed: start fresh
          g.layout = snap.layout;
          g.chRms.fill(0.f);
        }
        for (int ch = 0; ch < g.layout.numChannels; ++ch)
          g.chRms[static_cast<size_t>(ch)] =
              rmsLerp(g.chRms[static_cast<size_t>(ch)], snap.rms[ch]);
        g.lfeRms     = lfeRmsOf(snap.layout, snap.rms);
        g.lfeSmooth += (g.lfeRms - g.lfeSmooth) * 0.25f;
        // Peak hold — hold for 60 ticks (~1s at 60fps), then decay
        if (g.lfeSmooth >= g.lfePeak) {
          g.lfePeak          = g.lfeSmooth;
          g.lfePeakHoldTicks = 60;
        } else if (g.lfePeakHoldTicks > 0) {
          --g.lfePeakHoldTicks;
        } else {
          g.lfePeak *= 0.94f;  // slow decay after hold
        }
      } else {
        // Slot stale — decay RMS toward zero so curve fades out cleanly.
        auto& g = groups[static_cast<size_t>(gi)];
        bool anyNonZero = false;
        for (auto& v : g.chRms) {
          v *= 0.92f;
          if (v > 0.0001f) anyNonZero = true;
        }
        g.lfeRms    *= 0.92f;
        g.lfeSmooth *= 0.92f;
        if (!anyNonZero) g.enabled = false;
      }
    }
  }

  // Always use test data when no real audio slots are active.
  // generateTestData() sets enabled=true for all groups, so it
  // must run AFTER the real-data loop to avoid being overwritten.
  // Increment testPhase every tick — wrap to avoid float precision loss.
  testPhase += 0.05f;
  if (testPhase > juce::MathConstants<float>::twoPi * 100.f)
    testPhase -= juce::MathConstants<float>::twoPi * 100.f;

  if (!anyReal) {
    useTestData = true;
    generateTestData();
  } else {
    useTestData = false;
  }

}

// =========================================================================
// Test data generator
// =========================================================================
void SurroundVisualizerComponent::generateTestData() {
  // Base levels per group per directional channel: L, R, C, Ls, Rs
  const float baseRms[kGroupCount][5] = {
    {.82f,.72f,.08f,.28f,.38f},  // Soprano
    {.52f,.62f,.12f,.48f,.44f},  // Mezzo
    {.38f,.32f,.18f,.62f,.58f},  // Alto
    {.28f,.33f,.22f,.52f,.42f},  // Tenor
    {.22f,.18f,.28f,.32f,.28f},  // Baritone
    {.14f,.14f,.32f,.18f,.22f},  // Bass
  };
  const float baseLfe[kGroupCount] = {.08f,.18f,.12f,.22f,.28f,.45f};

  for (int gi = 0; gi < kGroupCount; ++gi) {
    auto& g   = groups[static_cast<size_t>(gi)];
    g.enabled = true;
    g.colorId = gi;
    g.layout  = ChannelLayout::fivePointOne();

    // Primary slow breath — each group breathes at a slightly different rate
    const float breath = 0.30f * std::sin(testPhase * 0.6f + static_cast<float>(gi) * 1.1f);

    // Secondary faster shimmer per channel for spatial movement
    for (int ch = 0; ch < 5; ++ch) {
      const float shimmer = 0.15f * std::sin(testPhase * 1.8f + static_cast<float>(gi) * 1.3f + static_cast<float>(ch) * 0.9f);
      setTestDirection(g, ch, juce::jlimit(0.05f, 1.f, baseRms[gi][ch] + breath + shimmer));
    }

    // LFE pulses slower and more dramatically
    const float lfePulse = 0.20f * std::sin(testPhase * 0.4f + static_cast<float>(gi) * 0.7f);
    g.lfeRms = juce::jlimit(0.05f, 1.f, baseLfe[gi] + lfePulse);
    if (g.lfeSmooth < 0.001f)
      g.lfeSmooth = g.lfeRms;
    else
      g.lfeSmooth += (g.lfeRms - g.lfeSmooth) * 0.25f;
  }
}

// =========================================================================
// Paint
// =========================================================================
void SurroundVisualizerComponent::paint(juce::Graphics& g) {
  // When called directly from editor paint(), getWidth/getHeight may
  // return 0 if the component is hidden. Use clip bounds instead.
  const auto clip = g.getClipBounds();
  const float W = clip.getWidth()  > 0 ? static_cast<float>(clip.getWidth())
                                       : static_cast<float>(getWidth());
  const float H = clip.getHeight() > 0 ? static_cast<float>(clip.getHeight())
                                       : static_cast<float>(getHeight());

  g.fillAll(juce::Colour(0xff0e0e12));

  if (W < 10.f || H < 10.f) return;

  // In test mode, compute animation values directly from wall clock.
  // This guarantees smooth animation regardless of timer state.
  if (useTestData) {
    const float t = static_cast<float>(
        juce::Time::getMillisecondCounterHiRes() * 0.001);

    const float baseLfe[6] = {.08f,.18f,.12f,.22f,.28f,.45f};
    const float baseDir[6][5] = {
      {.82f,.72f,.08f,.28f,.38f},
      {.52f,.62f,.12f,.48f,.44f},
      {.38f,.32f,.18f,.62f,.58f},
      {.28f,.33f,.22f,.52f,.42f},
      {.22f,.18f,.28f,.32f,.28f},
      {.14f,.14f,.32f,.18f,.22f},
    };

    for (int gi = 0; gi < kGroupCount; ++gi) {
      auto& grp = groups[static_cast<size_t>(gi)];
      const float breath = 0.28f * std::sin(t * 0.7f + static_cast<float>(gi) * 1.1f);
      for (int ch = 0; ch < 5; ++ch) {
        const float sh = 0.12f * std::sin(t * 2.1f + static_cast<float>(gi) * 1.3f + static_cast<float>(ch) * 0.9f);
        setTestDirection(grp, ch, juce::jlimit(0.05f, 1.f, baseDir[gi][ch] + breath + sh));
      }
      const float lp = 0.18f * std::sin(t * 0.4f + static_cast<float>(gi) * 0.7f);
      grp.lfeRms    = juce::jlimit(0.05f, 1.f, baseLfe[gi] + lp);
      grp.lfeSmooth = grp.lfeSmooth * 0.75f + grp.lfeRms * 0.25f;
    }

  }

  const float cx = W * 0.5f;
  const float cy = H * 0.5f - 10.f;
  const float maxR = std::min(W, H) * 0.36f;

  drawGrid          (g, cx, cy, maxR);
  drawSpeakers      (g, cx, cy, maxR);
  drawLfeZone       (g, cx, cy, maxR);
  drawLfeArcs       (g, cx, cy, maxR);
  drawPolarCurves   (g, cx, cy, maxR);
  drawListener      (g, cx, cy);
  drawLfeMeterStrip (g, W, H);

  if (useTestData) {
    g.setColour(juce::Colour(0x88ffffff));
    g.setFont(juce::Font(juce::FontOptions().withHeight(12.f)));
    g.drawText("test mode — no audio", 8, static_cast<int>(H) - 18,
               200, 14, juce::Justification::left);
  }

  // Schedule next repaint via async message to keep animation running.
  // This is the only reliable way to self-animate a child component
  // inside a plugin editor on macOS.

}

// =========================================================================
// drawInto — called from editor paint() with explicit bounds
// =========================================================================
void SurroundVisualizerComponent::drawInto(juce::Graphics& g,
                                            juce::Rectangle<int> bounds,
                                            uint8_t enabledMask) {
  const float W = static_cast<float>(bounds.getWidth());
  const float H = static_cast<float>(bounds.getHeight());

  if (W < 10.f || H < 10.f) return;

  // Fill entire background using integer coords directly
  g.setColour(juce::Colour(0xff0e0e12));
  g.fillRect(bounds.getX(), bounds.getY(),
             bounds.getWidth(), bounds.getHeight());

  juce::Graphics::ScopedSaveState state(g);
  g.setOrigin(bounds.getTopLeft());

  // Wall-clock animation for test mode
  if (useTestData) {
    const float t = static_cast<float>(
        juce::Time::getMillisecondCounterHiRes() * 0.001);
    const float baseLfe[6] = {.08f,.18f,.12f,.22f,.28f,.45f};
    const float baseDir[6][5] = {
      {.82f,.72f,.08f,.28f,.38f},
      {.52f,.62f,.12f,.48f,.44f},
      {.38f,.32f,.18f,.62f,.58f},
      {.28f,.33f,.22f,.52f,.42f},
      {.22f,.18f,.28f,.32f,.28f},
      {.14f,.14f,.32f,.18f,.22f},
    };
    for (int gi = 0; gi < kGroupCount; ++gi) {
      auto& grp = groups[static_cast<size_t>(gi)];
      const float breath = 0.28f * std::sin(t * 0.7f + static_cast<float>(gi) * 1.1f);
      for (int ch = 0; ch < 5; ++ch) {
        const float sh = 0.12f * std::sin(t * 2.1f + static_cast<float>(gi) * 1.3f + static_cast<float>(ch) * 0.9f);
        setTestDirection(grp, ch, juce::jlimit(0.05f, 1.f, baseDir[gi][ch] + breath + sh));
      }
      const float lp = 0.18f * std::sin(t * 0.4f + static_cast<float>(gi) * 0.7f);
      grp.lfeRms    = juce::jlimit(0.05f, 1.f, baseLfe[gi] + lp);
      grp.lfeSmooth = grp.lfeSmooth * 0.75f + grp.lfeRms * 0.25f;
    }
  }

  const float cx   = W * 0.5f;
  const float cy   = H * 0.5f - 10.f;
  const float maxR = std::min(W, H) * 0.36f;

  // Apply visibility mask — temporarily disable hidden groups.
  bool savedEnabled[kGroupCount];
  for (int gi = 0; gi < kGroupCount; ++gi) {
    savedEnabled[gi]  = groups[static_cast<size_t>(gi)].enabled;
    if (!(enabledMask & (1u << gi)))
      groups[static_cast<size_t>(gi)].enabled = false;
  }

  // Formats with height speakers (7.1.2, 7.1.4): the main curve shows the
  // bed only and a small Height view, top right, shows the height layer
  // (Justin chose this over folding heights into the main curve).
  const bool heights = anyHeights();

  drawGrid          (g, cx, cy, maxR);
  drawSpeakers      (g, cx, cy, maxR);
  drawLfeZone       (g, cx, cy, maxR);
  drawLfeArcs       (g, cx, cy, maxR);
  drawPolarCurves   (g, cx, cy, maxR, heights ? Speakers::Bed : Speakers::All);
  drawListener      (g, cx, cy);
  if (heights)
    drawHeightMiniView(g, W);
  drawLfeMeterStrip (g, W, H);

  // Restore enabled flags
  for (int gi = 0; gi < kGroupCount; ++gi)
    groups[static_cast<size_t>(gi)].enabled = savedEnabled[gi];

  // This instance's track format, top left (e.g. "Format: 7.1.4").
  g.setColour(juce::Colour(0xff666677));
  g.setFont(juce::Font(juce::FontOptions().withHeight(11.f)));
  g.drawText("Format: " + layoutShortName(svProcessor.getChannelLayoutOfBus(true, 0)),
             8, 6, 160, 14, juce::Justification::centredLeft);

  if (useTestData) {
    g.setColour(juce::Colour(0x88ffffff));
    g.setFont(juce::Font(juce::FontOptions().withHeight(12.f)));
    g.drawText("test mode — no audio", 8, static_cast<int>(H) - 18,
               200, 14, juce::Justification::left);
  }
}

// =========================================================================
// Drawing helpers
// =========================================================================
void SurroundVisualizerComponent::drawGrid(juce::Graphics& g,
                                            float cx, float cy,
                                            float maxR) const {
  g.setColour(juce::Colour(0xff1c1c24));
  for (float f : {0.33f, 0.66f, 1.0f}) {
    g.drawEllipse(cx - maxR * f, cy - maxR * f,
                  maxR * f * 2.f, maxR * f * 2.f, 0.5f);
  }
  // crosshair already colored above
  g.drawLine(cx, cy - maxR - 12.f, cx, cy + maxR + 12.f, 0.5f);
  g.drawLine(cx - maxR - 12.f, cy, cx + maxR + 12.f, cy, 0.5f);
}

void SurroundVisualizerComponent::drawSpeakers(juce::Graphics& g,
                                                float cx, float cy,
                                                float maxR) const {
  for (const auto type : speakersToDraw()) {
    const auto info = speakerInfoFor(type);
    if (!info.known || info.isLfe || info.isHeight) continue;

    const float a    = canvasAngle(info.azimuthDeg);
    const float dist = maxR + 22.f;
    const float sx   = cx + std::cos(a) * dist;
    const float sy   = cy + std::sin(a) * dist;

    {
      g.setColour(juce::Colour(0xff2e2e3a));
      g.fillEllipse(sx - 5.f, sy - 5.f, 10.f, 10.f);
      g.setColour(juce::Colour(0xff444444));
      g.drawEllipse(sx - 5.f, sy - 5.f, 10.f, 10.f, 0.5f);
    }

    g.setColour(juce::Colour(0xff666666));
    g.setFont(juce::Font(juce::FontOptions().withHeight(12.f)));
    const bool above = std::sin(a) < -0.2f;
    g.drawText(info.label,
               static_cast<int>(sx) - 14,
               static_cast<int>(above ? sy - 18 : sy + 6),
               28, 14, juce::Justification::centred);
  }
}

void SurroundVisualizerComponent::drawHeightSpeakers(juce::Graphics& g,
                                                      float cx, float cy,
                                                      float ringR) const {
  // Faint dotted ring where the height speakers sit.
  juce::Path ring;
  ring.addEllipse(cx - ringR, cy - ringR, ringR * 2.f, ringR * 2.f);
  const float dashLen[] = {1.5f, 4.f};
  juce::Path dotted;
  juce::PathStrokeType(0.6f).createDashedStroke(dotted, ring, dashLen, 2);
  g.setColour(juce::Colour(0xff2a2a38));
  g.fillPath(dotted);

  for (const auto type : speakersToDraw()) {
    const auto info = speakerInfoFor(type);
    if (!info.known || !info.isHeight) continue;
    const float a  = canvasAngle(info.azimuthDeg);
    const float sx = cx + std::cos(a) * ringR;
    const float sy = cy + std::sin(a) * ringR;

    // Height speakers are small hollow diamonds.
    juce::Path d;
    d.startNewSubPath(sx, sy - 5.f);
    d.lineTo(sx + 5.f, sy);
    d.lineTo(sx, sy + 5.f);
    d.lineTo(sx - 5.f, sy);
    d.closeSubPath();
    g.setColour(juce::Colour(0xff14141c));
    g.fillPath(d);
    g.setColour(juce::Colour(0xff555566));
    g.strokePath(d, juce::PathStrokeType(0.8f));

    g.setColour(juce::Colour(0xff555566));
    g.setFont(juce::Font(juce::FontOptions().withHeight(10.f)));
    const bool above = std::sin(a) < -0.2f;
    g.drawText(info.label,
               static_cast<int>(sx) - 14,
               static_cast<int>(above ? sy - 16 : sy + 5),
               28, 12, juce::Justification::centred);
  }
}

void SurroundVisualizerComponent::drawHeightMiniView(juce::Graphics& g, float W) const {
  const float r  = 58.f;
  const float cx = W - r - 34.f;
  const float cy = r + 34.f;

  g.setColour(juce::Colour(0xcc0a0a12));
  g.fillRoundedRectangle(cx - r - 26.f, cy - r - 28.f, (r + 26.f) * 2.f, (r + 26.f) * 2.f + 4.f, 6.f);
  g.setColour(juce::Colour(0xff2a2a38));
  g.drawRoundedRectangle(cx - r - 26.f, cy - r - 28.f, (r + 26.f) * 2.f, (r + 26.f) * 2.f + 4.f, 6.f, 0.8f);
  g.setColour(juce::Colour(0xff888899));
  g.setFont(juce::Font(juce::FontOptions().withHeight(11.f)));
  g.drawText("Height", static_cast<int>(cx) - 30, static_cast<int>(cy - r - 26.f),
             60, 12, juce::Justification::centred);

  g.setColour(juce::Colour(0xff1c1c24));
  g.drawEllipse(cx - r, cy - r, r * 2.f, r * 2.f, 0.5f);
  drawPolarCurves(g, cx, cy, r, Speakers::Heights, false);
  drawHeightSpeakers(g, cx, cy, r + 6.f);
  g.setColour(juce::Colour(0xffe0e0e0));
  g.fillEllipse(cx - 3.f, cy - 3.f, 6.f, 6.f);
}

bool SurroundVisualizerComponent::anyHeights() const {
  for (const auto type : speakersToDraw())
    if (speakerInfoFor(type).isHeight) return true;
  return false;
}

void SurroundVisualizerComponent::setGroupForPreview(int gi, const ChannelLayout& layout,
                                                     const float* rms, float lfe) {
  auto& grp     = groups[static_cast<size_t>(gi)];
  grp.enabled   = layout.numChannels > 0;
  grp.colorId   = gi;
  grp.layout    = layout;
  grp.chRms.fill(0.f);
  for (int ch = 0; ch < layout.numChannels; ++ch)
    grp.chRms[static_cast<size_t>(ch)] = rms[ch];
  grp.lfeRms = grp.lfeSmooth = grp.lfePeak = lfe;
  useTestData = false;
}

std::vector<juce::AudioChannelSet::ChannelType>
SurroundVisualizerComponent::speakersToDraw() const {
  std::vector<juce::AudioChannelSet::ChannelType> out;
  const auto addLayout = [&out](const ChannelLayout& layout) {
    for (int ch = 0; ch < layout.numChannels; ++ch) {
      const auto t = layout.typeOf(ch);
      if (std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
    }
  };
  for (const auto& grp : groups)
    if (grp.enabled) addLayout(grp.layout);
  // Always show this instance's own speakers, even before any audio.
  addLayout(svProcessor.getChannelLayout());
  if (out.empty()) addLayout(ChannelLayout::fivePointOne());
  return out;
}

void SurroundVisualizerComponent::setTestDirection(GroupData& grp, int dir, float value) {
  // 5.1 buffer order is L, R, C, LFE, Ls, Rs; test data comes as L, R, C, Ls, Rs.
  static constexpr int kIndex[5] = {0, 1, 2, 4, 5};
  grp.chRms[static_cast<size_t>(kIndex[dir])] = value;
}

void SurroundVisualizerComponent::drawLfeZone(juce::Graphics& g,
                                               float cx, float cy,
                                               float maxR) const {
  // Draw a subtle reference ring showing the LFE radius range
  // Inner ring = minimum LFE radius, outer = maximum
  const float minR = 8.f;
  const float maxLfeR = maxR * 0.55f;

  // Dashed reference circle
  juce::Path ref;
  ref.addEllipse(cx - maxLfeR, cy - maxLfeR, maxLfeR * 2.f, maxLfeR * 2.f);
  float dashLen[] = {2.f, 5.f};
  juce::Path dashed;
  juce::PathStrokeType(0.5f).createDashedStroke(dashed, ref, dashLen, 2);
  g.setColour(juce::Colour(0xff222230));
  g.strokePath(dashed, juce::PathStrokeType(0.5f));

  // LFE label below listener
  g.setColour(juce::Colour(0xff444455));
  g.setFont(juce::Font(juce::FontOptions().withHeight(11.f)));
  g.drawText("LFE", static_cast<int>(cx) - 14,
             static_cast<int>(cy) + 14, 28, 12,
             juce::Justification::centred);

  juce::ignoreUnused(minR, maxR);
}

void SurroundVisualizerComponent::drawLfeArcs(juce::Graphics& g,
                                               float cx, float cy,
                                               float maxR) const {
  // Each enabled group gets a full concentric ring centered on the listener.
  // Ring radius = LFE level mapped to dB scale.
  // Rings are drawn largest-first so smaller rings appear on top.
  const float maxLfeR = maxR * 0.55f;

  int order[kGroupCount];
  int count = 0;
  for (int i = 0; i < kGroupCount; ++i)
    if (groups[static_cast<size_t>(i)].enabled) order[count++] = i;

  // Sort largest radius first (draw behind)
  std::sort(order, order + count, [this](int a, int b) {
    return groups[static_cast<size_t>(a)].lfeSmooth
         > groups[static_cast<size_t>(b)].lfeSmooth;
  });

  for (int oi = 0; oi < count; ++oi) {
    const int   gi  = order[oi];
    const float lv  = groups[static_cast<size_t>(gi)].lfeSmooth;

    // Use -80dB floor so rings are always faintly visible,
    // showing users the feature exists even with no LFE signal.
    const float lvDb   = lv > 0.00001f
        ? juce::Decibels::gainToDecibels(juce::jlimit(0.00001f, 1.f, lv))
        : -80.f;
    const float lvNorm = juce::jlimit(0.f, 1.f, (lvDb + 80.f) / 80.f);
    const float ringR  = 4.f + lvNorm * maxLfeR;

    const juce::Colour col = groupColour(
        groups[static_cast<size_t>(gi)].colorId);

    // Outer glow — subtle at low levels, bright with signal
    g.setColour(col.withAlpha(0.04f + lvNorm * 0.18f));
    g.drawEllipse(cx - ringR, cy - ringR, ringR * 2.f, ringR * 2.f,
                  6.f + lvNorm * 10.f);

    // Main ring — always faintly visible, brightens with LFE signal
    g.setColour(col.withAlpha(0.12f + lvNorm * 0.65f));
    g.drawEllipse(cx - ringR, cy - ringR, ringR * 2.f, ringR * 2.f,
                  1.f + lvNorm * 2.5f);
  }
}

void SurroundVisualizerComponent::drawPolarCurves(juce::Graphics& g,
                                                   float cx, float cy,
                                                   float maxR,
                                                   Speakers which,
                                                   bool labels) const {
  for (int gi = 0; gi < kGroupCount; ++gi) {
    const auto& grp = groups[static_cast<size_t>(gi)];
    if (!grp.enabled) continue;
    if (which == Speakers::Heights && !grp.layout.hasHeights()) continue;

    const juce::Colour col = groupColour(grp.colorId);
    const float lfe        = grp.lfeSmooth;

    // Build raw level array around the circle
    float levels[POLAR_STEPS];
    for (int deg = 0; deg < POLAR_STEPS; ++deg)
      levels[deg] = polarLevel(gi, static_cast<float>(deg) * DEG, which);

    // Smooth with a rolling average
    float smoothed[POLAR_STEPS];
    for (int i = 0; i < POLAR_STEPS; ++i) {
      float s = 0.f;
      for (int k = -SMOOTH_HALF; k <= SMOOTH_HALF; ++k)
        s += levels[(i + k + POLAR_STEPS) % POLAR_STEPS];
      smoothed[i] = s / static_cast<float>(2 * SMOOTH_HALF + 1);
    }

    // Build path
    juce::Path curve;
    for (int deg = 0; deg < POLAR_STEPS; ++deg) {
      const float ang = static_cast<float>(deg) * DEG;
      // Map linear RMS to dB scale (-60dB to 0dB) then to radius.
      // This makes -40dBFS signals use ~33% of the radius,
      // -20dBFS use ~67%, matching how ears perceive loudness.
      const float lin  = juce::jlimit(0.0001f, 1.f, smoothed[deg]);
      const float dB   = juce::Decibels::gainToDecibels(lin);
      const float norm = juce::jlimit(0.f, 1.f, (dB + 60.f) / 60.f);
      const float rad  = 4.f + norm * maxR * 0.92f;
      const float px  = cx + std::cos(ang) * rad;
      const float py  = cy + std::sin(ang) * rad;
      if (deg == 0) curve.startNewSubPath(px, py);
      else          curve.lineTo(px, py);
    }
    curve.closeSubPath();

    // Fill with LFE glow boost
    g.setColour(col.withAlpha(0.06f + lfe * 0.08f));
    g.fillPath(curve);

    // Stroke
    g.setColour(col.withAlpha(0.80f + lfe * 0.18f));
    g.strokePath(curve, juce::PathStrokeType(1.5f));

    if (!labels) continue;

    // Group label at dominant direction
    int domDeg = 0;
    float domLv = 0.f;
    for (int d = 0; d < POLAR_STEPS; ++d) {
      if (smoothed[d] > domLv) { domLv = smoothed[d]; domDeg = d; }
    }
    if (domLv > 0.05f) {
      const float dang   = static_cast<float>(domDeg) * DEG;
      const float domDb   = juce::Decibels::gainToDecibels(juce::jlimit(0.0001f,1.f,domLv));
      const float domNorm = juce::jlimit(0.f, 1.f, (domDb + 60.f) / 60.f);
      const float labelR  = 4.f + domNorm * maxR * 0.92f + 14.f;
      const float lx     = cx + std::cos(dang) * labelR;
      const float ly     = cy + std::sin(dang) * labelR;
      g.setColour(col.withAlpha(0.85f));
      g.setFont(juce::Font(juce::FontOptions().withHeight(12.f).withStyle("Bold")));
      g.drawText(juce::StringArray{"Soprano","Mezzo","Alto","Tenor","Baritone","Bass"}[gi],
                 static_cast<int>(lx) - 28, static_cast<int>(ly) - 7,
                 56, 14, juce::Justification::centred);
    }
  }
}

void SurroundVisualizerComponent::drawListener(juce::Graphics& g,
                                                float cx, float cy) const {
  g.setColour(juce::Colour(0xffe0e0e0));
  g.fillEllipse(cx - 6.f, cy - 6.f, 12.f, 12.f);
  g.setColour(juce::Colour(0xff666666));
  g.setFont(juce::Font(juce::FontOptions().withHeight(12.f)));
  g.drawText("listener", static_cast<int>(cx) - 28,
             static_cast<int>(cy) + 10, 56, 14,
             juce::Justification::centred);
}

// =========================================================================
// LFE Meter Strip
// Thin horizontal strip at the bottom of the surround field.
// One smooth filled bar per group + peak hold dot.
// =========================================================================
void SurroundVisualizerComponent::drawLfeMeterStrip(juce::Graphics& g,
                                                      float W,
                                                      float H) const {
  // Strip geometry
  const float padX     = 6.f;
  const float headerH  = 13.f;
  const float stripH   = 14.f;
  const float totalH   = headerH + stripH + 2.f;
  const float headerY  = H - totalH;
  const float stripY   = headerY + headerH + 1.f;
  const float barAreaW = W - padX * 2.f;
  const float barW     = (barAreaW - (kGroupCount - 1) * 3.f)
                         / static_cast<float>(kGroupCount);

  // Header row background
  g.setColour(juce::Colour(0xbb0a0a12));
  g.fillRoundedRectangle(padX, headerY,
                         W - padX * 2.f, headerH + stripH + 2.f, 3.f);

  // Separator line between header and meters
  g.setColour(juce::Colour(0xff2a2a38));
  g.drawHorizontalLine(static_cast<int>(stripY - 1.f), padX, W - padX);

  // "LFE Level" header text
  g.setColour(juce::Colour(0xff888899));
  g.setFont(juce::Font(juce::FontOptions().withHeight(11.f)));
  bool anyLfe = false;
  for (const auto type : speakersToDraw())
    anyLfe = anyLfe || speakerInfoFor(type).isLfe;
  g.drawText(anyLfe ? "LFE Level" : "LFE Level (no LFE channel in this format)",
             static_cast<int>(padX),
             static_cast<int>(headerY),
             static_cast<int>(W - padX * 2.f),
             static_cast<int>(headerH),
             juce::Justification::centred);

  // One bar per group
  for (int gi = 0; gi < kGroupCount; ++gi) {
    const auto& grp = groups[static_cast<size_t>(gi)];
    if (!grp.enabled) continue;

    const float x = padX + static_cast<float>(gi) * (barW + 3.f);
    const float barInnerH = stripH - 4.f;
    const float barY      = stripY + 2.f;

    // Track background
    g.setColour(juce::Colour(0xff1a1a22));
    g.fillRoundedRectangle(x, barY, barW, barInnerH, 2.f);

    // Level — dB mapped
    const juce::Colour col = groupColour(grp.colorId);
    const float lvDb   = grp.lfeSmooth > 0.00001f
        ? juce::Decibels::gainToDecibels(
              juce::jlimit(0.00001f, 1.f, grp.lfeSmooth))
        : -80.f;
    const float lvNorm = juce::jlimit(0.f, 1.f, (lvDb + 80.f) / 80.f);
    const float fillW  = lvNorm * barW;

    if (fillW > 1.f) {
      g.setColour(col.withAlpha(0.75f + lvNorm * 0.25f));
      g.fillRoundedRectangle(x, barY, fillW, barInnerH, 2.f);
    }

    // Peak hold dot
    const float peakDb   = grp.lfePeak > 0.00001f
        ? juce::Decibels::gainToDecibels(
              juce::jlimit(0.00001f, 1.f, grp.lfePeak))
        : -80.f;
    const float peakNorm = juce::jlimit(0.f, 1.f, (peakDb + 80.f) / 80.f);
    const float peakX    = x + peakNorm * barW - 1.5f;

    if (peakNorm > 0.02f) {
      g.setColour(col.brighter(0.3f));
      g.fillRect(peakX, barY + 1.f, 2.f, barInnerH - 2.f);
    }
  }
}

// =========================================================================
// Colour table
// =========================================================================
juce::Colour SurroundVisualizerComponent::groupColour(int id) {
  static const juce::Colour colours[kGroupCount] = {
    juce::Colour(0xff7F77DD),  // Soprano  — purple
    juce::Colour(0xffD4537E),  // Mezzo    — pink
    juce::Colour(0xff378ADD),  // Alto     — blue
    juce::Colour(0xff1D9E75),  // Tenor    — teal
    juce::Colour(0xffBA7517),  // Baritone — amber
    juce::Colour(0xffD85A30),  // Bass     — coral
  };
  if (id >= 0 && id < kGroupCount) return colours[id];
  return juce::Colours::white;
}

float SurroundVisualizerComponent::polarLevel(int gi, float ang, Speakers which) const {
  // Weighted average of the speakers within 80 degrees of this direction.
  // Height speakers count at their azimuth, as seen from above.
  const auto& grp = groups[static_cast<size_t>(gi)];
  float tw = 0.f, tl = 0.f;
  for (int ch = 0; ch < grp.layout.numChannels; ++ch) {
    const auto info = grp.layout.speaker(ch);
    if (!info.known || info.isLfe) continue;
    if (which == Speakers::Bed     &&  info.isHeight) continue;
    if (which == Speakers::Heights && !info.isHeight) continue;
    float diff = ang - canvasAngle(info.azimuthDeg);
    while (diff >  juce::MathConstants<float>::pi) diff -= juce::MathConstants<float>::twoPi;
    while (diff < -juce::MathConstants<float>::pi) diff += juce::MathConstants<float>::twoPi;
    const float w = juce::jmax(0.f, 1.f - std::abs(diff) / 1.4f);
    tw += w; tl += w * grp.chRms[static_cast<size_t>(ch)];
  }
  // Dividing by at least 0.5 lets the level fade out smoothly where speakers
  // are sparse (mono, stereo) instead of cutting off hard at the edge of the
  // 80-degree window. 0.5 is the lowest total weight anywhere in 5.1 and quad,
  // so their curves are exactly as before.
  return tl / juce::jmax(tw, 0.5f);
}

}  // namespace surround_vis
