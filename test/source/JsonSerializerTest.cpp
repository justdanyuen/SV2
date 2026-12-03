#include <gtest/gtest.h>
#include "TestProcessor.h"

namespace surround_vis::test {
namespace {

void setChoice(juce::AudioParameterChoice& p, int index) {
  p.setValueNotifyingHost(p.convertTo0to1(static_cast<float>(index)));
}

juce::Result deserializeString(const juce::String& json, Parameters& params) {
  juce::MemoryInputStream in{json.toRawUTF8(), json.getNumBytesAsUTF8(), false};
  return JsonSerializer::deserialize(in, params);
}

}  // namespace

TEST(JsonSerializer, RoundTripRestoresEveryParameter) {
  TestProcessor source;
  setChoice(source.parameters.voiceGroup, 3);  // Alto
  source.parameters.enabled.setValueNotifyingHost(0.f);
  setChoice(source.parameters.role, 1);  // Master
  source.parameters.analysisTrim.setValueNotifyingHost(
      source.parameters.analysisTrim.convertTo0to1(-6.f));

  juce::MemoryOutputStream out;
  JsonSerializer::serialize(source.parameters, out);

  TestProcessor restored;
  juce::MemoryInputStream in{out.getData(), out.getDataSize(), false};
  ASSERT_TRUE(JsonSerializer::deserialize(in, restored.parameters).wasOk());

  EXPECT_EQ(restored.parameters.voiceGroup.getIndex(), 3);
  EXPECT_FALSE(restored.parameters.enabled.get());
  EXPECT_EQ(restored.parameters.role.getIndex(), 1);
  EXPECT_NEAR(restored.parameters.analysisTrim.get(), -6.f, 1e-4f);
}

TEST(JsonSerializer, PlaceholderSurvivesRoundTrip) {
  TestProcessor source;
  juce::MemoryOutputStream out;
  JsonSerializer::serialize(source.parameters, out);

  TestProcessor restored;
  setChoice(restored.parameters.voiceGroup, 5);
  juce::MemoryInputStream in{out.getData(), out.getDataSize(), false};
  ASSERT_TRUE(JsonSerializer::deserialize(in, restored.parameters).wasOk());
  EXPECT_EQ(restored.parameters.voiceGroup.getIndex(), 0);
}

TEST(JsonSerializer, MissingKeysKeepCurrentValues) {
  TestProcessor processor;
  setChoice(processor.parameters.voiceGroup, 2);
  ASSERT_TRUE(deserializeString(R"({"analysisTrim": 3.0})", processor.parameters).wasOk());
  EXPECT_EQ(processor.parameters.voiceGroup.getIndex(), 2);
  EXPECT_TRUE(processor.parameters.enabled.get());
  EXPECT_NEAR(processor.parameters.analysisTrim.get(), 3.f, 1e-4f);
}

TEST(JsonSerializer, MalformedJsonFailsWithoutChangingState) {
  TestProcessor processor;
  setChoice(processor.parameters.voiceGroup, 4);
  EXPECT_TRUE(deserializeString("{not json", processor.parameters).failed());
  EXPECT_EQ(processor.parameters.voiceGroup.getIndex(), 4);
}

TEST(JsonSerializer, NonObjectRootFails) {
  TestProcessor processor;
  EXPECT_TRUE(deserializeString("[1, 2, 3]", processor.parameters).failed());
}

}  // namespace surround_vis::test
