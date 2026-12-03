#pragma once

#include "surround_plugin.h"

namespace surround_vis::test {

// Minimal AudioProcessor that owns a real SV2 Parameters set, so tests can
// exercise parameters and serialization without the FFT thread or the
// shared-memory file that PluginProcessor opens.
class TestProcessor : public juce::AudioProcessor {
public:
  TestProcessor() = default;

  const juce::String getName() const override { return "SV2Test"; }
  void prepareToPlay(double, int) override {}
  void releaseResources() override {}
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
  using AudioProcessor::processBlock;
  double getTailLengthSeconds() const override { return 0.0; }
  bool acceptsMidi() const override { return false; }
  bool producesMidi() const override { return false; }
  juce::AudioProcessorEditor* createEditor() override { return nullptr; }
  bool hasEditor() const override { return false; }
  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return {}; }
  void changeProgramName(int, const juce::String&) override {}
  void getStateInformation(juce::MemoryBlock&) override {}
  void setStateInformation(const void*, int) override {}

  Parameters parameters{*this};
};

}  // namespace surround_vis::test
