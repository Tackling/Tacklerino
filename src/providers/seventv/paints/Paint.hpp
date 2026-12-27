#pragma once

#include "providers/seventv/paints/PaintDropShadow.hpp"

#include <QBrush>
#include <QFont>

#include <vector>

class QPainter;
class QPixmap;

namespace chatterino {

class Paint
{
public:
    virtual QBrush asBrush(QColor userColor, QRectF drawingRect) const = 0;
    virtual const std::vector<PaintDropShadow> &getDropShadows() const = 0;
    virtual bool animated() const = 0;

    QPixmap getPixmap(const QString &text, const QFont &font, QColor userColor,
                      QSizeF size, float scale, float dpr) const;

    Paint(QString id)
        : id(std::move(id)) {};
    virtual ~Paint() = default;

    Paint(const Paint &) = default;
    Paint(Paint &&) = delete;
    Paint &operator=(const Paint &) = default;
    Paint &operator=(Paint &&) = delete;

    QString id;

protected:
    virtual void drawText(QPainter &painter, const QString &text,
                          const QFont &font, QColor userColor,
                          const QRectF &drawingRect, float scale,
                          float dpr) const;
    static void applyDropShadows(
        QPixmap &pixmap, const std::vector<PaintDropShadow> &dropShadows,
        float scale, float dpr);

    static QColor overlayColors(QColor background, QColor foreground);
    static qreal offsetRepeatingStopPosition(qreal position,
                                             const QGradientStops &stops);
};

}  // namespace chatterino
