#include "providers/seventv/paints/RadialGradientPaint.hpp"

#include <QTransform>

#include <algorithm>
#include <cmath>

namespace chatterino {

RadialGradientPaint::RadialGradientPaint(
    QString name, QString id, QGradientStops stops, bool repeat, bool ellipse,
    std::vector<PaintDropShadow> dropShadows)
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

    const auto maxDimension =
        std::max(drawingRect.width(), drawingRect.height());
    double radius = this->ellipse_
                        ? maxDimension / std::sqrt(2.0)
                        : std::hypot(drawingRect.width() / 2,
                                     drawingRect.height() / 2);
    if (this->repeat_ && this->stops_.size() > 1)
    {
        radius *= this->stops_.last().first - this->stops_.first().first;
    }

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
