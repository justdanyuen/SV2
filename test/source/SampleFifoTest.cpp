#include <gtest/gtest.h>
#include "TestProcessor.h"

namespace surround_vis::test {

TEST(SampleFifo, PopAllReturnsPushedSamplesInOrder) {
  SampleFifo<float> fifo;
  fifo.prepare(100.0);  // capacity: 100 samples
  for (int i = 0; i < 10; ++i)
    fifo.push(static_cast<float>(i));

  juce::AudioBuffer<float> out;
  fifo.popAll(out);
  ASSERT_EQ(out.getNumSamples(), 10);
  for (int i = 0; i < 10; ++i)
    EXPECT_FLOAT_EQ(out.getSample(0, i), static_cast<float>(i));

  fifo.popAll(out);
  EXPECT_EQ(out.getNumSamples(), 0);
}

TEST(SampleFifo, KeepsOrderAcrossWrapAround) {
  SampleFifo<float> fifo;
  fifo.prepare(16.0);
  juce::AudioBuffer<float> out;
  for (int i = 0; i < 10; ++i) fifo.push(0.f);
  fifo.popAll(out);

  for (int i = 0; i < 12; ++i)
    fifo.push(static_cast<float>(i + 1));
  fifo.popAll(out);
  ASSERT_EQ(out.getNumSamples(), 12);
  for (int i = 0; i < 12; ++i)
    EXPECT_FLOAT_EQ(out.getSample(0, i), static_cast<float>(i + 1));
}

TEST(SampleFifo, DropsSamplesWhenFull) {
  SampleFifo<float> fifo;
  fifo.prepare(8.0);
  for (int i = 0; i < 20; ++i)
    fifo.push(static_cast<float>(i));

  juce::AudioBuffer<float> out;
  fifo.popAll(out);
  // AbstractFifo keeps one slot free, so 7 of the first samples survive.
  ASSERT_EQ(out.getNumSamples(), 7);
  EXPECT_FLOAT_EQ(out.getSample(0, 0), 0.f);
}

}  // namespace surround_vis::test
