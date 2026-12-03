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
  float rms[kChannelCount]{};
  float fft[kFftBinCount]{};
  int colorId{-2};
  bool enabled{false};
};

}  // namespace

TEST_F(SharedMemoryBridgeTest, NewFileIsInitialised) {
  EXPECT_TRUE(bridge.isOpen());
  EXPECT_EQ(file.getSize(), SharedMemoryBridge::kFileSize);
  EXPECT_EQ(rawLayout().magic, 0x535654u);
  EXPECT_EQ(rawLayout().version, 2u);
}

TEST_F(SharedMemoryBridgeTest, NeverWrittenSlotIsNotValid) {
  for (int g = 0; g < kGroupCount; ++g)
    EXPECT_FALSE(bridge.readSlot(g, colorId, enabled, rms, fft)) << "slot " << g;
}

TEST_F(SharedMemoryBridgeTest, WriteThenReadRoundTrips) {
  float inRms[kChannelCount]{0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f};
  float inFft[kFftBinCount]{};
  for (int i = 0; i < kFftBinCount; ++i)
    inFft[i] = static_cast<float>(i) * 0.001f;

  bridge.writeSlot(2, 2, true, inRms, inFft);

  ASSERT_TRUE(bridge.readSlot(2, colorId, enabled, rms, fft));
  EXPECT_EQ(colorId, 2);
  EXPECT_TRUE(enabled);
  for (int ch = 0; ch < kChannelCount; ++ch)
    EXPECT_FLOAT_EQ(rms[ch], inRms[ch]);
  EXPECT_FLOAT_EQ(fft[0], inFft[0]);
  EXPECT_FLOAT_EQ(fft[kFftBinCount - 1], inFft[kFftBinCount - 1]);

  // Other slots stay untouched.
  EXPECT_FALSE(bridge.readSlot(1, colorId, enabled, rms, fft));
}

TEST_F(SharedMemoryBridgeTest, SecondInstanceSeesWrites) {
  SharedMemoryBridge other;
  ASSERT_TRUE(other.open(file));
  bridge.writeSlot(5, 5, false, rms, fft);
  ASSERT_TRUE(other.readSlot(5, colorId, enabled, rms, fft));
  EXPECT_EQ(colorId, 5);
  EXPECT_FALSE(enabled);
}

TEST_F(SharedMemoryBridgeTest, SequenceCounterIsEvenAfterWrite) {
  bridge.writeSlot(0, 0, true, rms, fft);
  EXPECT_EQ(rawLayout().slots[0].seqLock.load() % 2u, 0u);
}

TEST_F(SharedMemoryBridgeTest, ReaderGivesUpWhileWriteLooksInProgress) {
  bridge.writeSlot(0, 0, true, rms, fft);
  rawLayout().slots[0].seqLock.store(7);  // odd = writer mid-update
  EXPECT_FALSE(bridge.readSlot(0, colorId, enabled, rms, fft));
}

TEST_F(SharedMemoryBridgeTest, WriterRecoversFromStuckOddCounter) {
  // An interrupted write (e.g. a crashed instance) can leave the counter odd.
  rawLayout().slots[1].seqLock.store(9);
  bridge.writeSlot(1, 1, true, rms, fft);
  EXPECT_EQ(rawLayout().slots[1].seqLock.load() % 2u, 0u);
  EXPECT_TRUE(bridge.readSlot(1, colorId, enabled, rms, fft));
}

TEST_F(SharedMemoryBridgeTest, StaleSlotIsNotValid) {
  bridge.writeSlot(3, 3, true, rms, fft);
  rawLayout().slots[3].lastWriteMs = juce::Time::getMillisecondCounter() - 6000u;
  EXPECT_FALSE(bridge.readSlot(3, colorId, enabled, rms, fft));
}

TEST_F(SharedMemoryBridgeTest, OldLayoutIsResetOnOpen) {
  bridge.writeSlot(4, 4, true, rms, fft);
  bridge.close();
  rawLayout().magic = 0x535653;  // the pre-index-change layout
  rawMap.reset();

  ASSERT_TRUE(bridge.open(file));
  EXPECT_EQ(rawLayout().magic, 0x535654u);
  EXPECT_FALSE(bridge.readSlot(4, colorId, enabled, rms, fft));
}

}  // namespace surround_vis::test
