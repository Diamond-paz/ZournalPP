/*
 * Zournal++ (Xournal++ fork)
 *
 * This file is part of the Xournal UnitTests
 *
 * @license GNU GPLv2 or later
 */

#include <gtest/gtest.h>

#include "util/HsvColor.h"

using zournal::HsvColor;
using zournal::parseHexString;
using zournal::toHexString;

TEST(UtilHsvColor, testKnownColors) {
    const auto hsv = HsvColor::from(Color(0xff3333cc));
    EXPECT_NEAR(hsv.hue, 240, 1e-9);
    EXPECT_NEAR(hsv.saturation, 0.75, 1e-9);
    EXPECT_NEAR(hsv.value, 0.8, 1e-9);
    EXPECT_EQ((HsvColor{0, 1, 1}.toColor()), Color(0xffff0000));
    EXPECT_EQ((HsvColor{360, 1, 1}.toColor()), Color(0xffff0000));
    EXPECT_EQ((HsvColor{120, 1, 1}.toColor()), Color(0xff00ff00));
    EXPECT_EQ((HsvColor{60, 1, 0.5}.toColor()), Color(0xff808000));
    EXPECT_EQ((HsvColor{200, 0, 1}.toColor()), Color(0xffffffff));
}

TEST(UtilHsvColor, testRoundTrip) {
    for (uint32_t rgb = 0; rgb <= 0xffffff; rgb += 97) {
        const Color c(0xff000000 | rgb);
        ASSERT_EQ(HsvColor::from(c).toColor(), c);
    }
}

TEST(UtilHsvColor, testGrayKeepsHue) {
    const HsvColor before{210, 0.5, 0.5};
    const auto gray = HsvColor::from(Color(0xff808080), before);
    EXPECT_EQ(gray.hue, 210);
    EXPECT_EQ(gray.saturation, 0);
    const auto black = HsvColor::from(Color(0xff000000), before);
    EXPECT_EQ(black.hue, 210);
    EXPECT_EQ(black.saturation, 0.5);
    EXPECT_EQ(black.value, 0);
}

TEST(UtilHsvColor, testHexStrings) {
    EXPECT_EQ(toHexString(Color(0xff0a1bff)), "#0A1BFF");
    EXPECT_EQ(parseHexString("#0a1bff"), Color(0xff0a1bff));
    EXPECT_EQ(parseHexString(" 0A1BFF\n"), Color(0xff0a1bff));
    EXPECT_EQ(parseHexString("#1bf"), Color(0xff11bbff));
    for (const char* text: {"", " ", "#", "#12", "#12345", "#1234567", "#12345g", "red", "##123456"}) {
        EXPECT_FALSE(parseHexString(text).has_value()) << text;
    }
}
