#pragma once

namespace surround_vis {

class PluginProcessor : public juce::AudioProcessor {
public:
  PluginProcessor();
  ~PluginProcessor() override;

  void prepareToPlay(double sampleRate, int maxBlockSize) override;
  void releaseResources() override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  using AudioProcessor::processBlock;

  bool isBusesLayoutSupported(const BusesLayout&) const override;
  void numChannelsChanged() override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override;

  const juce::String getName() const override;
  bool acceptsMidi()  const override { return false; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 0.0; }

  int getNumPrograms()    override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return {}; }
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock&) override;
  void setStateInformation(const void*, int) override;

  [[nodiscard]] Parameters& getParameterRefs() noexcept { return parameters; }

  using GroupSnapshot = SlotData;

  bool readGroupSnapshot(int groupIndex, GroupSnapshot& out);

  double getSampleRateThreadSafe() const noexcept {
    return currentSampleRate.load(std::memory_order_relaxed);
  }

  bool isAudioRunning() const noexcept {
    return audioRunning.load(std::memory_order_relaxed);
  }

  bool sharedMemoryIsOpen() const noexcept {
    return sharedMemory.isOpen();
  }

  // This instance's channel layout (the main bus), safe from any thread.
  ChannelLayout getChannelLayout() const noexcept {
    const juce::SpinLock::ScopedLockType lock(layoutLock);
    return channelLayout;
  }

  // True once setStateInformation has been called at least once.
  // Prevents prepareToPlay from writing slot 0 before state is restored.
  bool stateRestored{false};

  // Debug info readable by the editor
  std::atomic<int>  dbgLastGroupId{-1};
  std::atomic<bool> dbgLastEnabled{false};
  std::atomic<int>  dbgWriteCount{0};

  mutable std::atomic<int>  dbgReadSlot{-1};
  mutable std::atomic<bool> dbgReadValid{false};
  mutable std::atomic<bool> dbgReadEnabled{false};

  void reinitSlot(int groupId) {
    if (!sharedMemory.isOpen()) return;
    SlotData zero;
    zero.colorId = groupId;
    zero.enabled = true;
    zero.layout  = getChannelLayout();
    sharedMemory.writeSlot(groupId, zero);
  }

private:
  Parameters parameters{*this};
  std::array<SampleFifo<float>, kMaxChannels> channelFifos;

  // Updated on the message thread when the host changes the bus layout,
  // read by the analyzer thread. Copied under a spin lock (tiny struct).
  void updateChannelLayout();
  mutable juce::SpinLock layoutLock;
  ChannelLayout channelLayout;

  class FftAnalyzer;
  std::unique_ptr<FftAnalyzer> fftAnalyzer;

  SharedMemoryBridge sharedMemory;
  std::atomic<double> currentSampleRate{0.0};
  std::atomic<bool>   audioRunning{false};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

}  // namespace surround_vis
