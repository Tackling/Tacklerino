#include "providers/seventv/SeventvPaints.hpp"

#include "Application.hpp"
#include "messages/Image.hpp"
#include "providers/seventv/eventapi/Dispatch.hpp"
#include "providers/seventv/paints/LinearGradientPaint.hpp"
#include "providers/seventv/paints/PaintDropShadow.hpp"
#include "providers/seventv/paints/RadialGradientPaint.hpp"
#include "providers/seventv/paints/UrlPaint.hpp"
#include "singletons/WindowManager.hpp"
#include "util/DebugCount.hpp"
#include "util/PostToThread.hpp"
#include "util/Variant.hpp"

#include <QPainter>
#include <QPixmap>
#include <QUrlQuery>

#include <algorithm>

namespace {
using namespace chatterino;
using namespace Qt::Literals;

QColor rgbaToQColor(const uint32_t color)
{
    auto red = (int)((color >> 24) & 0xFF);
    auto green = (int)((color >> 16) & 0xFF);
    auto blue = (int)((color >> 8) & 0xFF);
    auto alpha = (int)(color & 0xFF);

    return {red, green, blue, alpha};
}

std::optional<QColor> parsePaintColor(const QJsonValue &color)
{
    if (color.isNull())
    {
        return std::nullopt;
    }

    return rgbaToQColor(color.toInt());
}

QGradientStops parsePaintStops(const QJsonArray &stops, qreal opacity)
{
    QGradientStops parsedStops;
    double lastStop = -1;

    for (const auto &stop : stops)
    {
        const auto stopObject = stop.toObject();

        const auto rgbaColor = stopObject["color"].toInt();
        auto position = stopObject["at"].toDouble();

        // HACK: qt does not support hard edges in gradients like css does
        // Setting a different color at the same position twice just overwrites
        // the previous color. So we have to shift the second point slightly
        // ahead, simulating an actual hard edge
        if (position <= lastStop)
        {
            position = lastStop + 0.0000001;
        }

        lastStop = position;
        auto color = rgbaToQColor(rgbaColor);
        color.setAlphaF(color.alphaF() * opacity);
        parsedStops.append(QGradientStop(position, color));
    }

    return parsedStops;
}

std::vector<PaintDropShadow> parseDropShadows(const QJsonArray &dropShadows)
{
    std::vector<PaintDropShadow> parsedDropShadows;

    for (const auto &shadow : dropShadows)
    {
        const auto shadowObject = shadow.toObject();

        const auto xOffset = shadowObject["x_offset"].toDouble();
        const auto yOffset = shadowObject["y_offset"].toDouble();
        const auto radius = shadowObject["radius"].toDouble();
        const auto rgbaColor = shadowObject["color"].toInt();

        parsedDropShadows.emplace_back(xOffset, yOffset, radius,
                                       rgbaToQColor(rgbaColor));
    }

    return parsedDropShadows;
}

std::optional<std::shared_ptr<Paint>> parsePaintLayer(
    const QJsonObject &paintJson, const QString &name, const QString &id,
    const std::vector<PaintDropShadow> &shadows, qreal opacity)
{
    const auto color = parsePaintColor(paintJson["color"]);
    const bool repeat = paintJson["repeat"].toBool();
    const float angle = (float)paintJson["angle"].toDouble();

    const QGradientStops stops =
        parsePaintStops(paintJson["stops"].toArray(), opacity);

    const QString function = paintJson["function"].toString();
    if (function == "LINEAR_GRADIENT" || function == "linear-gradient")
    {
        return std::make_shared<LinearGradientPaint>(name, id, color, stops,
                                                     repeat, angle, shadows);
    }

    if (function == "RADIAL_GRADIENT" || function == "radial-gradient")
    {
        return std::make_shared<RadialGradientPaint>(
            name, id, stops, repeat, paintJson["ellipse"].toBool(), shadows);
    }

    if (function == "URL" || function == "url")
    {
        const QString url = paintJson["image_url"].toString();
        const ImagePtr image = Image::fromUrl({url}, 1);
        if (image == nullptr)
        {
            return std::nullopt;
        }

        return std::make_shared<UrlPaint>(name, id, image, shadows,
                                          static_cast<float>(opacity));
    }

    return std::nullopt;
}

class LayeredPaint final : public Paint
{
public:
    struct Layer {
        std::shared_ptr<Paint> paint;
        qreal opacity;
    };

    LayeredPaint(QString id, std::vector<Layer> layers,
                 std::vector<PaintDropShadow> dropShadows)
        : Paint(std::move(id))
        , layers_(std::move(layers))
        , dropShadows_(std::move(dropShadows))
    {
    }

    QBrush asBrush(QColor userColor, QRectF drawingRect) const override
    {
        if (this->layers_.empty())
        {
            return QBrush(userColor);
        }
        return this->layers_.front().paint->asBrush(userColor, drawingRect);
    }

    const std::vector<PaintDropShadow> &getDropShadows() const override
    {
        static const std::vector<PaintDropShadow> noShadows;
        return noShadows;
    }

    bool animated() const override
    {
        return std::any_of(this->layers_.begin(), this->layers_.end(),
                           [](const Layer &layer) {
                               return layer.paint->animated();
                           });
    }

protected:
    void drawText(QPainter &painter, const QString &text, const QFont &font,
                  QColor userColor, const QRectF &drawingRect, float scale,
                  float dpr) const override
    {
        const QRectF layerRect(QPointF{}, drawingRect.size());
        auto drawLayer = [&](QPainter &target, const Layer &layer) {
            QPen pen;
            pen.setBrush(layer.paint->asBrush(userColor, layerRect));
            target.setPen(pen);
            target.setFont(font);
            target.drawText(layerRect, text,
                            QTextOption(Qt::AlignLeft | Qt::AlignTop));
        };

        if (this->layers_.empty())
        {
            QPixmap layerPixmap((drawingRect.size() * dpr).toSize());
            layerPixmap.setDevicePixelRatio(dpr);
            layerPixmap.fill(Qt::transparent);
            {
                QPainter layerPainter(&layerPixmap);
                Paint::drawText(layerPainter, text, font, userColor, layerRect,
                                scale, dpr);
            }
            Paint::applyDropShadows(layerPixmap, this->dropShadows_, scale,
                                    dpr);
            painter.drawPixmap(drawingRect.topLeft(), layerPixmap);
            return;
        }

        QPixmap composite((drawingRect.size() * dpr).toSize());
        composite.setDevicePixelRatio(dpr);
        composite.fill(Qt::transparent);
        {
            QPainter layerPainter(&composite);
            // CSS paints the first background layer on top. QPainter draws
            // later operations on top, so compose the layer list backwards.
            for (auto layer = this->layers_.rbegin();
                 layer != this->layers_.rend(); ++layer)
            {
                layerPainter.save();
                layerPainter.setOpacity(layer->opacity);
                drawLayer(layerPainter, *layer);
                layerPainter.restore();
            }
        }
        Paint::applyDropShadows(composite, this->dropShadows_, scale, dpr);
        painter.drawPixmap(drawingRect.topLeft(), composite);
    }

private:
    const std::vector<Layer> layers_;
    const std::vector<PaintDropShadow> dropShadows_;
};

std::optional<std::shared_ptr<Paint>> parsePaint(const QJsonObject &paintJson)
{
    const QString name = paintJson["name"].toString();
    const QString id = paintJson["id"].toString();
    const auto shadows = parseDropShadows(paintJson["shadows"].toArray());

    if (paintJson["layers"].isArray())
    {
        std::vector<LayeredPaint::Layer> layers;
        for (const auto &value : paintJson["layers"].toArray())
        {
            const auto layer = value.toObject();
            const auto opacity =
                std::clamp(layer["opacity"].toDouble(1), 0.0, 1.0);
            auto paint = parsePaintLayer(layer, name, id, {}, 1);
            if (paint)
            {
                layers.push_back({*paint, opacity});
            }
        }
        return std::make_shared<LayeredPaint>(id, std::move(layers), shadows);
    }

    const auto opacity = std::clamp(paintJson["opacity"].toDouble(1), 0.0, 1.0);
    return parsePaintLayer(paintJson, name, id, shadows, opacity);
}

}  // namespace

namespace chatterino {

SeventvPaints::SeventvPaints() = default;

std::shared_ptr<Paint> SeventvPaints::getPaint(const QString &userName,
                                               bool kick) const
{
    std::shared_lock lock(this->mutex_);

    if (!kick)
    {
        const auto localIt = this->localTwitchPaintMap_.find(userName);
        if (localIt != this->localTwitchPaintMap_.end())
        {
            return localIt->second;
        }
        const auto sharedIt = this->sharedTwitchPaintMap_.find(userName);
        if (sharedIt != this->sharedTwitchPaintMap_.end())
        {
            return sharedIt->second;
        }
    }

    if (kick)
    {
        const auto it = this->kickPaintMap_.find(userName);
        if (it != this->kickPaintMap_.end())
        {
            return it->second;
        }
    }
    else
    {
        const auto it = this->twitchPaintMap_.find(userName);
        if (it != this->twitchPaintMap_.end())
        {
            return it->second;
        }
    }
    return nullptr;
}

void SeventvPaints::assignSharedPaint(const QString &userName,
                                      const QString &paintID)
{
    std::unique_lock lock(this->mutex_);
    const auto key = userName.toLower();
    if (paintID.isEmpty())
    {
        this->sharedTwitchPaintMap_.erase(key);
    }
    else if (const auto it = this->knownPaints_.find(paintID);
             it != this->knownPaints_.end())
    {
        this->sharedTwitchPaintMap_[key] = it->second;
    }
    postToThread([] {
        getApp()->getWindows()->invalidateChannelViewBuffers();
    });
}

void SeventvPaints::assignLocalPaint(const QString &userName,
                                     const QString &paintID)
{
    std::unique_lock lock(this->mutex_);
    if (paintID.isEmpty())
    {
        this->localTwitchPaintMap_.erase(userName.toLower());
    }
    else if (const auto it = this->knownPaints_.find(paintID);
             it != this->knownPaints_.end())
    {
        this->localTwitchPaintMap_[userName.toLower()] = it->second;
    }
    postToThread([] {
        getApp()->getWindows()->invalidateChannelViewBuffers();
    });
}

std::shared_ptr<Paint> SeventvPaints::getKnownPaint(
    const QString &paintID) const
{
    std::shared_lock lock(this->mutex_);
    const auto it = this->knownPaints_.find(paintID);
    return it == this->knownPaints_.end() ? nullptr : it->second;
}

void SeventvPaints::addPaint(const QJsonObject &paintJson)
{
    const auto paintID = paintJson["id"].toString();
    if (paintID.isEmpty())
    {
        return;
    }

    std::optional<std::shared_ptr<Paint>> paint = parsePaint(paintJson);
    if (!paint)
    {
        return;
    }

    bool updated = false;
    {
        std::unique_lock lock(this->mutex_);
        const bool inserted =
            this->knownPaints_.insert_or_assign(paintID, *paint).second;
        if (inserted)
        {
            DebugCount::increase(DebugObject::SeventvPaints);
            return;
        }

        const auto updateAssignments = [&](auto &assignments) {
            for (auto &[userName, assignedPaint] : assignments)
            {
                if (assignedPaint->id == paintID)
                {
                    assignedPaint = *paint;
                    updated = true;
                }
            }
        };
        updateAssignments(this->localTwitchPaintMap_);
        updateAssignments(this->sharedTwitchPaintMap_);
        updateAssignments(this->twitchPaintMap_);
        updateAssignments(this->kickPaintMap_);
    }

    if (updated)
    {
        postToThread([] {
            getApp()->getWindows()->invalidateChannelViewBuffers();
        });
    }
}

void SeventvPaints::assignPaintToUsers(
    const QString &paintID, std::span<const seventv::eventapi::User> users)
{
    std::unique_lock lock(this->mutex_);

    const auto paintIt = this->knownPaints_.find(paintID);
    if (paintIt == this->knownPaints_.end())
    {
        return;
    }

    bool changed = false;
    int64_t nAdded = 0;
    auto addToMap = [&](auto &map, const QString &username) {
        auto it = map.find(username);
        if (it == map.end())
        {
            map.emplace(username, paintIt->second);
            changed = true;
            nAdded++;
        }
        else if (it->second != paintIt->second)
        {
            it->second = paintIt->second;
            changed = true;
        }
    };
    for (const auto &user : users)
    {
        std::visit(variant::Overloaded{
                       [&](const seventv::eventapi::TwitchUser &u) {
                           addToMap(this->twitchPaintMap_, u.userName);
                       },
                       [&](const seventv::eventapi::KickUser &u) {
                           addToMap(this->kickPaintMap_, u.userName);
                       },
                   },
                   user);
    }

    if (nAdded > 0)
    {
        DebugCount::increase(DebugObject::SeventvPaintAssignments, nAdded);
    }

    if (changed)
    {
        postToThread([] {
            getApp()->getWindows()->invalidateChannelViewBuffers();
        });
    }
}

void SeventvPaints::clearPaintFromUsers(
    const QString &paintID, std::span<const seventv::eventapi::User> users)
{
    std::unique_lock lock(this->mutex_);

    int64_t nRemoved = 0;
    auto removeFromMap = [&](auto &map, const QString &username) {
        const auto it = map.find(username);
        if (it != map.end() && it->second->id == paintID)
        {
            map.erase(it);
            nRemoved++;
        }
    };
    for (const auto &user : users)
    {
        std::visit(variant::Overloaded{
                       [&](const seventv::eventapi::TwitchUser &u) {
                           removeFromMap(this->twitchPaintMap_, u.userName);
                       },
                       [&](const seventv::eventapi::KickUser &u) {
                           removeFromMap(this->kickPaintMap_, u.userName);
                       },
                   },
                   user);
    }

    if (nRemoved > 0)
    {
        DebugCount::decrease(DebugObject::SeventvPaintAssignments, nRemoved);
        postToThread([] {
            getApp()->getWindows()->invalidateChannelViewBuffers();
        });
    }
}

}  // namespace chatterino
