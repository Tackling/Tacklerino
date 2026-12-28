#include "providers/seventv/SeventvLocalCosmetics.hpp"

#include "Application.hpp"
#include "common/network/NetworkRequest.hpp"
#include "common/network/NetworkResult.hpp"
#include "common/QLogging.hpp"
#include "providers/seventv/SeventvBadges.hpp"
#include "providers/seventv/SeventvPaints.hpp"
#include "singletons/Settings.hpp"

#include <QColor>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <mutex>

namespace chatterino {
namespace {

std::mutex catalogMutex;
QJsonObject currentCatalog;
quint64 catalogRevision = 0;

const QString COSMETICS_QUERY = QStringLiteral(R"graphql(
query Cosmetics {
  badges {
    badges {
      id
      name
      description
      images {
        frameCount
        height
        mime
        scale
        size
        url
        width
      }
    }
  }
  paints {
    paints {
      id
      name
      description
      data {
        layers {
          id
          opacity
          ty {
            __typename
            ... on PaintLayerTypeImage {
              images {
                frameCount
                height
                mime
                scale
                size
                url
                width
              }
            }
            ... on PaintLayerTypeSingleColor {
              color {
                a
                b
                g
                hex
                r
              }
            }
            ... on PaintLayerTypeLinearGradient {
              angle
              repeating
              stops {
                at
                color {
                  a
                  b
                  g
                  hex
                  r
                }
              }
            }
            ... on PaintLayerTypeRadialGradient {
              shape
              repeating
              stops {
                at
                color {
                  a
                  b
                  g
                  hex
                  r
                }
              }
            }
          }
        }
        shadows {
          blur
          color {
            a
            b
            g
            hex
            r
          }
          offsetX
          offsetY
        }
      }
    }
  }
}
)graphql");

uint32_t colorValue(const QString &hex)
{
    QColor color;
    if (hex.size() == 9 && hex.startsWith('#'))
    {
        color = QColor(hex.mid(1, 6));
        bool ok = false;
        const auto alpha = hex.mid(7, 2).toUInt(&ok, 16);
        if (ok)
        {
            color.setAlpha(static_cast<int>(alpha));
        }
    }
    else
    {
        color = QColor(hex);
    }
    if (!color.isValid())
    {
        return 0;
    }
    return (uint32_t(color.red()) << 24) | (uint32_t(color.green()) << 16) |
           (uint32_t(color.blue()) << 8) | uint32_t(color.alpha());
}

uint32_t colorValue(const QJsonObject &color)
{
    if (color.contains("r") && color.contains("g") &&
        color.contains("b") && color.contains("a"))
    {
        return (uint32_t(color["r"].toInt()) << 24) |
               (uint32_t(color["g"].toInt()) << 16) |
               (uint32_t(color["b"].toInt()) << 8) |
               uint32_t(color["a"].toInt());
    }
    return colorValue(color["hex"].toString());
}

QJsonObject normalizePaint(const QJsonObject &input)
{
    const auto data = input["data"].toObject();
    QJsonArray normalizedLayers;
    for (const auto &layerValue : data["layers"].toArray())
    {
        const auto layer = layerValue.toObject();
        const auto type = layer["ty"].toObject();
        const auto typeName = type["__typename"].toString();
        QJsonObject normalizedLayer{{"opacity", layer["opacity"]}};

        if (typeName == "PaintLayerTypeSingleColor")
        {
            normalizedLayer["function"] = "linear-gradient";
            const auto color =
                int(colorValue(type["color"].toObject()));
            normalizedLayer["stops"] = QJsonArray{
                QJsonObject{{"at", 0}, {"color", color}},
                QJsonObject{{"at", 1}, {"color", color}},
            };
        }
        else if (typeName == "PaintLayerTypeLinearGradient" ||
                 typeName == "PaintLayerTypeRadialGradient")
        {
            const auto sourceStops = type["stops"].toArray();
            if (sourceStops.isEmpty())
            {
                continue;
            }
            normalizedLayer["function"] =
                typeName == "PaintLayerTypeLinearGradient" ? "linear-gradient"
                                                           : "radial-gradient";
            normalizedLayer["angle"] = type["angle"];
            normalizedLayer["repeat"] = type["repeating"];
            normalizedLayer["ellipse"] = type["shape"].toString() == "ELLIPSE";
            QJsonArray stops;
            for (const auto &value : sourceStops)
            {
                const auto stop = value.toObject();
                stops.append(QJsonObject{
                    {"at", stop["at"]},
                    {"color", int(colorValue(
                                  stop["color"].toObject()))},
                });
            }
            normalizedLayer["stops"] = stops;
        }
        else if (typeName == "PaintLayerTypeImage")
        {
            const auto images = type["images"].toArray();
            const bool animated = std::any_of(
                images.begin(), images.end(), [](const QJsonValue &image) {
                    return image.toObject()["frameCount"].toInt() > 1;
                });
            QString imageUrl;
            int bestScaleDistance = std::numeric_limits<int>::max();
            int bestFormatRank = std::numeric_limits<int>::max();
            for (const auto &value : images)
            {
                const auto image = value.toObject();
                const auto url = image["url"].toString();
                if (url.isEmpty() ||
                    (image["frameCount"].toInt() > 1) != animated)
                {
                    continue;
                }

                const auto scale = image["scale"].toInt();
                const auto mime = image["mime"].toString().toLower();
                const auto path = url.section('?', 0, 0).toLower();
                const auto formatRank =
                    animated
                        ? (mime == "image/gif" || path.endsWith(".gif")     ? 0
                           : mime == "image/webp" || path.endsWith(".webp") ? 1
                           : mime == "image/png" || path.endsWith(".png")   ? 2
                                                                            : 3)
                        : (mime == "image/webp" || path.endsWith(".webp") ? 0
                           : mime == "image/png" || path.endsWith(".png") ? 1
                           : mime == "image/avif" || path.endsWith(".avif")
                               ? 2
                               : 3);
                const auto scaleDistance = std::abs(scale - 1);
                if (scale > 0 && (scaleDistance < bestScaleDistance ||
                                  (scaleDistance == bestScaleDistance &&
                                   formatRank < bestFormatRank)))
                {
                    imageUrl = url;
                    bestScaleDistance = scaleDistance;
                    bestFormatRank = formatRank;
                }
            }
            if (imageUrl.isEmpty())
            {
                continue;
            }
            normalizedLayer["function"] = "url";
            normalizedLayer["image_url"] = imageUrl;
        }
        else
        {
            continue;
        }

        normalizedLayers.append(normalizedLayer);
    }

    QJsonArray shadows;
    for (const auto &value : data["shadows"].toArray())
    {
        const auto shadow = value.toObject();
        shadows.append(QJsonObject{
            {"x_offset", shadow["offsetX"]},
            {"y_offset", shadow["offsetY"]},
            {"radius", shadow["blur"]},
            {"color",
             int(colorValue(shadow["color"].toObject()))},
        });
    }
    return {{"id", input["id"]},
            {"name", input["name"]},
            {"layers", normalizedLayers},
            {"shadows", shadows}};
}

QJsonObject normalizeBadge(const QJsonObject &input)
{
    const auto id = input["id"].toString();
    const auto images = input["images"].toArray();
    QJsonArray files;
    QString hostUrl;
    for (const auto &value : images)
    {
        const auto image = value.toObject();
        const auto url = QUrl(image["url"].toString());
        if (!url.isValid() || url.path().isEmpty())
        {
            continue;
        }
        const auto path = url.path();
        const auto fileName = path.section('/', -1);
        if (fileName.isEmpty())
        {
            continue;
        }
        if (hostUrl.isEmpty())
        {
            auto baseUrl = url;
            baseUrl.setScheme({});
            baseUrl.setPath(path.left(path.size() - fileName.size() - 1));
            baseUrl.setQuery({});
            baseUrl.setFragment({});
            hostUrl = baseUrl.toString();
        }
        const auto mime = image["mime"].toString().toLower();
        const auto format = mime == "image/webp" ? "WEBP"
                            : mime == "image/avif" ? "AVIF"
                            : mime == "image/gif"  ? "GIF"
                            : mime == "image/png"  ? "PNG"
                            : mime == "image/jpeg" ? "JPEG"
                                                   : "";
        if (format[0] == '\0')
        {
            continue;
        }
        files.append(QJsonObject{
            {"format", format},
            {"name", fileName},
            {"width", image["width"]},
            {"height", image["height"]},
        });
    }
    if (files.isEmpty() || hostUrl.isEmpty())
    {
        return {};
    }
    return {
        {"id", id},
        {"name", input["name"]},
        {"tooltip", input["description"]},
        {"host", QJsonObject{{"url", hostUrl}, {"files", files}}}};
}

void registerCatalog(const QJsonObject &catalog)
{
    const auto data = catalog["data"].toObject();
    const auto badges = data["badges"].toObject()["badges"].toArray();
    const auto paints = data["paints"].toObject()["paints"].toArray();
    if (badges.isEmpty() || paints.isEmpty())
    {
        return;
    }

    {
        const std::lock_guard lock(catalogMutex);
        currentCatalog = catalog;
        ++catalogRevision;
    }
    for (const auto &value : badges)
    {
        const auto badge = normalizeBadge(value.toObject());
        if (!badge.isEmpty())
        {
            getApp()->getSeventvBadges()->registerBadge(badge);
        }
    }
    for (const auto &value : paints)
    {
        const auto paint = normalizePaint(value.toObject());
        if (!paint.isEmpty())
        {
            getApp()->getSeventvPaints()->addPaint(paint);
        }
    }
}

void scheduleNextCosmeticRefresh()
{
    QTimer::singleShot(24 * 60 * 60 * 1000, [] {
        refreshSeventvCosmetics();
        scheduleNextCosmeticRefresh();
    });
}

void applySavedSelections()
{
    const auto parsed = QJsonDocument::fromJson(
        getSettings()->localSevenTVCosmetics.getValue().toUtf8());
    for (const auto &value : parsed.array())
    {
        const auto row = value.toObject();
        const auto name = row["user"].toString().toLower();
        if (name.isEmpty())
        {
            continue;
        }
        getApp()->getSeventvPaints()->assignLocalPaint(name,
                                                       row["paint"].toString());
        getApp()->getSeventvBadges()->assignLocalBadgeToUsername(
            name, row["badge"].toString());
    }
}

}  // namespace

void initializeSeventvLocalCosmetics()
{
    QFile file(QStringLiteral(":/seventv_cosmetics.json"));
    if (file.open(QIODevice::ReadOnly))
    {
        registerCatalog(QJsonDocument::fromJson(file.readAll()).object());
    }
    applySavedSelections();
}

void refreshSeventvCosmetics(std::function<void(bool)> onFinished)
{
    const auto requestBody = QJsonObject{{"query", COSMETICS_QUERY}};
    NetworkRequest("https://7tv.io/v4/gql", NetworkRequestType::Post)
        .json(requestBody)
        .timeout(30000)
        .onSuccess([onFinished](const auto &result) {
            const auto catalog = result.parseJson();
            const auto data = catalog["data"].toObject();
            const bool valid =
                catalog["errors"].toArray().isEmpty() &&
                !data["badges"].toObject()["badges"].toArray().isEmpty() &&
                !data["paints"].toObject()["paints"].toArray().isEmpty();
            if (!valid)
            {
                qCWarning(chatterinoSeventv)
                    << "Rejected incomplete 7TV cosmetics response; GraphQL errors:"
                    << catalog["errors"].toArray();
            }
            if (valid)
            {
                registerCatalog(catalog);
                applySavedSelections();
            }
            if (onFinished)
            {
                onFinished(valid);
            }
        })
        .onError([onFinished](const auto &result) {
            qCWarning(chatterinoSeventv)
                << "Failed to refresh 7TV cosmetics:" << result.formatError();
            if (onFinished)
            {
                onFinished(false);
            }
        })
        .execute();
}

QJsonArray getSeventvLocalPaintCatalog()
{
    const std::lock_guard lock(catalogMutex);
    return currentCatalog["data"]
        .toObject()["paints"]
        .toObject()["paints"]
        .toArray();
}

QJsonArray getSeventvLocalBadgeCatalog()
{
    const std::lock_guard lock(catalogMutex);
    return currentCatalog["data"]
        .toObject()["badges"]
        .toObject()["badges"]
        .toArray();
}

quint64 getSeventvLocalCatalogRevision()
{
    const std::lock_guard lock(catalogMutex);
    return catalogRevision;
}

void startSeventvCosmeticRefresh()
{
    refreshSeventvCosmetics();
    scheduleNextCosmeticRefresh();
}

}  // namespace chatterino
