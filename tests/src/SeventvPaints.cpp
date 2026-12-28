// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "providers/seventv/SeventvPaints.hpp"

#include <gtest/gtest.h>
#include <QFont>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>

using namespace chatterino;

namespace {

QJsonObject solidLayer(const int color, const double opacity)
{
    return {
        {"opacity", opacity},
        {"function", "linear-gradient"},
        {"stops", QJsonArray{QJsonObject{{"at", 0}, {"color", color}},
                             QJsonObject{{"at", 1}, {"color", color}}}},
    };
}

QJsonObject layeredPaint(const int firstColor, const double firstOpacity,
                         const int secondColor, const double secondOpacity)
{
    return {
        {"id", "test-paint"},
        {"name", "Test paint"},
        {"layers", QJsonArray{solidLayer(firstColor, firstOpacity),
                              solidLayer(secondColor, secondOpacity)}},
        {"shadows", QJsonArray{}},
    };
}

}  // namespace

TEST(SeventvPaints, RendersEveryLayer)
{
    SeventvPaints paints;
    paints.addPaint(layeredPaint(-16776961, 0, 65535, 1));
    const auto paint = paints.getKnownPaint("test-paint");
    ASSERT_NE(paint, nullptr);

    const auto pixmap = paint->getPixmap("Layer", QFont("Sans Serif", 14),
                                         Qt::white, QSizeF(60, 24), 1, 1);
    const auto image = pixmap.toImage();
    bool foundPaintedPixel = false;
    for (int y = 0; y < image.height() && !foundPaintedPixel; ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            const auto pixel = image.pixelColor(x, y);
            if (pixel.alpha() > 0)
            {
                EXPECT_GT(pixel.blue(), pixel.red());
                foundPaintedPixel = true;
                break;
            }
        }
    }
    EXPECT_TRUE(foundPaintedPixel);
}

TEST(SeventvPaints, FirstLayerIsOnTop)
{
    SeventvPaints paints;
    // The first CSS background layer is on top of later layers.
    paints.addPaint(layeredPaint(-16776961, 1, 65535, 1));
    const auto paint = paints.getKnownPaint("test-paint");
    ASSERT_NE(paint, nullptr);

    const auto image = paint
                           ->getPixmap("Layer", QFont("Sans Serif", 14),
                                       Qt::white, QSizeF(60, 24), 1, 1)
                           .toImage();
    bool foundRedPixel = false;
    for (int y = 0; y < image.height() && !foundRedPixel; ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            const auto pixel = image.pixelColor(x, y);
            if (pixel.alpha() > 0)
            {
                EXPECT_GT(pixel.red(), pixel.blue());
                foundRedPixel = true;
                break;
            }
        }
    }
    EXPECT_TRUE(foundRedPixel);
}

TEST(SeventvPaints, ReplacesPaintWhenCatalogRefreshes)
{
    SeventvPaints paints;
    paints.addPaint(layeredPaint(-16776961, 1, 65535, 0));
    const auto previous = paints.getKnownPaint("test-paint");

    paints.addPaint(layeredPaint(16711935, 1, 65535, 0));

    EXPECT_NE(paints.getKnownPaint("test-paint"), previous);
}

TEST(SeventvPaints, RetainsPaintsWithNoLayers)
{
    SeventvPaints paints;
    paints.addPaint(QJsonObject{
        {"id", "empty-paint"},
        {"name", "Empty paint"},
        {"layers", QJsonArray{}},
        {"shadows", QJsonArray{}},
    });

    EXPECT_NE(paints.getKnownPaint("empty-paint"), nullptr);
}
