#include "providers/seventv/paints/RadialGradientPaint.hpp"

#include <QTransform>

#include <algorithm>

namespace chatterino {

RadialGradientPaint::RadialGradientPaint(
    QString name, QString id, QGradientStops stops, bool repeat,
    bool ellipse, std::vector<PaintDropShadow> dropShadows)
    : Paint(std::move(id))
    , name_(std::move(name))
    , stops_(std::move(stops))
    , repeat_(repeat)
    , ellipse_(ellipse)
    , dropShadows_(std::move(dropShadows))
{
}

QBrush RadialGradientPaint::asBrush(QColor userColor, QRectF drawingRect) const
{
    double x = drawingRect.x() + (drawingRect.width() / 2);
    double y = drawingRect.y() + (drawingRect.height() / 2);

    double radius = std::max(drawingRect.width(), drawingRect.height()) / 2;
    radius = this->repeat_ ? radius * this->stops_.back().first : radius;

    QRadialGradient gradient(x, y, radius);

    auto spread =
        this->repeat_ ? QGradient::RepeatSpread : QGradient::PadSpread;
    gradient.setSpread(spread);

    for (const auto &[position, color] : this->stops_)
    {
        auto combinedColor =
            RadialGradientPaint::overlayColors(userColor, color);
        auto offsetPosition =
            this->repeat_ ? RadialGradientPaint::offsetRepeatingStopPosition(
                                position, this->stops_)
                          : position;

        gradient.setColorAt(offsetPosition, combinedColor);
    }

    QBrush brush(gradient);
    const auto maxDimension =
        std::max(drawingRect.width(), drawingRect.height());
    if (this->ellipse_ && maxDimension > 0)
    {
        QTransform transform;
        transform.translate(x, y);
        transform.scale(drawingRect.width() / maxDimension,
                        drawingRect.height() / maxDimension);
        transform.translate(-x, -y);
        brush.setTransform(transform);
    }

    return brush;
}

bool RadialGradientPaint::animated() const
{
    return false;
}

const std::vector<PaintDropShadow> &RadialGradientPaint::getDropShadows() const
{
    return this->dropShadows_;
}

}  // namespace chatterino
