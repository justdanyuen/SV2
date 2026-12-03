#include <gtest/gtest.h>
#include "TestProcessor.h"

namespace surround_vis::test {

TEST(AnalysisWindow, StartsEmpty) {
  AnalysisWindow<8> w;
  EXPECT_FALSE(w.hasAnyData());
  for (float v : w.samples()) EXPECT_EQ(v, 0.f);
}

TEST(AnalysisWindow, KeepsTheMostRecentSamplesInOrder) {
  AnalysisWindow<8> w;
  const float a[] = {1, 2, 3, 4, 5};
  const float b[] = {6, 7, 8, 9, 10};
  w.push(a, 5);
  w.push(b, 5);
  ASSERT_TRUE(w.hasAnyData());
  const float expected[] = {3, 4, 5, 6, 7, 8, 9, 10};
  for (size_t i = 0; i < 8; ++i) EXPECT_EQ(w.samples()[i], expected[i]);
}

TEST(AnalysisWindow, LargePushKeepsOnlyTheTail) {
  AnalysisWindow<4> w;
  const float a[] = {1, 2, 3, 4, 5, 6, 7};
  w.push(a, 7);
  const float expected[] = {4, 5, 6, 7};
  for (size_t i = 0; i < 4; ++i) EXPECT_EQ(w.samples()[i], expected[i]);
}

TEST(AnalysisWindow, ResetClears) {
  AnalysisWindow<4> w;
  const float a[] = {1, 2};
  w.push(a, 2);
  w.reset();
  EXPECT_FALSE(w.hasAnyData());
  EXPECT_EQ(w.samples()[3], 0.f);
}

}  // namespace surround_vis::test
