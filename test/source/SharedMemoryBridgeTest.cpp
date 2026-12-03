#include <gtest/gtest.h>
#include "TestProcessor.h"

namespace surround_vis::test {
namespace {

// Each test gets its own file, so tests never touch the real shared file
// that running plugin instances use.
class SharedMemoryBridgeTest : public ::testing::Test {
protected:
  void SetUp() override {
    file = juce::File::createTempFile(".bin");
    ASSERT_TRUE(bridge.open(file));
  }

  void TearDown() override {
    bridge.close();
    rawMap.reset();
    file.deleteFile();
  }

  // Maps the same file a second time, the way another plugin instance would.
  SharedMemoryLayout& rawLayout() {
    if (!rawMap)
      rawMap = std::make_unique<juce::MemoryMappedFile>(
          file, juce::MemoryMappedFile::AccessMode::readWrite, false);
    return *static_cast<SharedMemoryLayout*>(rawMap->getData());
  }

  juce::File file;
  SharedMemoryBridge bridge;
  std::unique_ptr<juce::MemoryMappedFile> rawMap;
  // Written with colorId = slot index unless a test sets it otherwise.
  SlotData slotFor(int groupId, bool isEnabled = true) const {
    SlotData d;
    d.colorId = groupId;
    d.enabled = isEnabled;
    d.layout  = ChannelLayout::fivePointOne();
    return d;
  }

  SlotData out;
};

}  // namespace

TEST_F(SharedMemoryBridgeTest, NewFileIsInitialised) {
  EXPECT_TRUE(bridge.isOpen());
  EXPECT_EQ(file.getSize(), SharedMemoryBridge::kFileSize);
  EXPECT_EQ(rawLayout().magic, kSharedMagic);
  EXPECT_EQ(rawLayout().version, kSharedVersion);
}

TEST_F(SharedMemoryBridgeTest, NeverWrittenSlotIsNotValid) {
  for (int g = 0; g < kGroupCount; ++g)
    EXPECT_FALSE(bridge.readSlot(g, out)) << "slot " << g;
}

TEST_F(SharedMemoryBridgeTest, WriteThenReadRoundTrips) {
  SlotData in = slotFor(2);
  in.layout = ChannelLayout::fromChannelSet(juce::AudioChannelSet::create7point1point4());
  for (int ch = 0; ch < kMaxChannels; ++ch)
    in.rms[ch] = 0.05f * static_cast<float>(ch + 1);
  for (int i = 0; i < kFftBinCount; ++i)
    in.fft[i] = static_cast<float>(i) * 0.001f;

  bridge.writeSlot(2, in);

  ASSERT_TRUE(bridge.readSlot(2, out));
  EXPECT_EQ(out.colorId, 2);
  EXPECT_TRUE(out.enabled);
  EXPECT_TRUE(out.layout == in.layout);
  EXPECT_EQ(out.layout.numChannels, 12);
  for (int ch = 0; ch < kMaxChannels; ++ch)
    EXPECT_FLOAT_EQ(out.rms[ch], in.rms[ch]);
  EXPECT_FLOAT_EQ(out.fft[0], in.fft[0]);
  EXPECT_FLOAT_EQ(out.fft[kFftBinCount - 1], in.fft[kFftBinCount - 1]);

  // Other slots stay untouched.
  EXPECT_FALSE(bridge.readSlot(1, out));
}

TEST_F(SharedMemoryBridgeTest, SecondInstanceSeesWrites) {
  SharedMemoryBridge other;
  ASSERT_TRUE(other.open(file));
  bridge.writeSlot(5, slotFor(5, false));
  ASSERT_TRUE(other.readSlot(5, out));
  EXPECT_EQ(out.colorId, 5);
  EXPECT_FALSE(out.enabled);
}

TEST_F(SharedMemoryBridgeTest, SequenceCounterIsEvenAfterWrite) {
  bridge.writeSlot(0, slotFor(0));
  EXPECT_EQ(rawLayout().slots[0].seqLock.load() % 2u, 0u);
}

TEST_F(SharedMemoryBridgeTest, ReaderGivesUpWhileWriteLooksInProgress) {
  bridge.writeSlot(0, slotFor(0));
  rawLayout().slots[0].seqLock.store(7);  // odd = writer mid-update
  EXPECT_FALSE(bridge.readSlot(0, out));
}

TEST_F(SharedMemoryBridgeTest, WriterRecoversFromStuckOddCounter) {
  // An interrupted write (e.g. a crashed instance) can leave the counter odd.
  rawLayout().slots[1].seqLock.store(9);
  bridge.writeSlot(1, slotFor(1));
  EXPECT_EQ(rawLayout().slots[1].seqLock.load() % 2u, 0u);
  EXPECT_TRUE(bridge.readSlot(1, out));
}

TEST_F(SharedMemoryBridgeTest, StaleSlotIsNotValid) {
  bridge.writeSlot(3, slotFor(3));
  rawLayout().slots[3].lastWriteMs = juce::Time::getMillisecondCounter() - 6000u;
  EXPECT_FALSE(bridge.readSlot(3, out));
}

TEST_F(SharedMemoryBridgeTest, OldLayoutIsResetOnOpen) {
  bridge.writeSlot(4, slotFor(4));
  bridge.close();
  rawLayout().magic = 0x535654;  // the fixed-5.1 layout from older builds
  rawMap.reset();

  ASSERT_TRUE(bridge.open(file));
  EXPECT_EQ(rawLayout().magic, kSharedMagic);
  EXPECT_FALSE(bridge.readSlot(4, out));
}

TEST_F(SharedMemoryBridgeTest, CorruptChannelCountIsClamped) {
  bridge.writeSlot(0, slotFor(0));
  auto& slot = rawLayout().slots[0];
  const auto seq = slot.seqLock.load();
  slot.layout.numChannels = 999;
  slot.seqLock.store(seq);
  ASSERT_TRUE(bridge.readSlot(0, out));
  EXPECT_EQ(out.layout.numChannels, kMaxChannels);
}

}  // namespace surround_vis::test
