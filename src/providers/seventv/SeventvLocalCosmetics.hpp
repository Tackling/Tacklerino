#pragma once

#include <QJsonArray>
#include <QtGlobal>

#include <functional>

namespace chatterino {

/// Loads the bundled 7TV cosmetics catalog and reapplies local display choices.
void initializeSeventvLocalCosmetics();
void startSeventvCosmeticRefresh();
void refreshSeventvCosmetics(std::function<void(bool)> onFinished = {});
void requestSeventvSharedCosmetics(const QString &twitchUserID,
                                   const QString &userName);
void loadSeventvSharedCosmetics(
    const QString &twitchUserID,
    std::function<void(bool, bool, QString, QString)> onFinished);
void publishSeventvSharedCosmetics(
    const QString &twitchUserID, const QString &userName,
    const QString &oauthToken, const QString &paintID, const QString &badgeID,
    std::function<void(bool, QString)> onFinished = {});
QJsonArray getSeventvLocalPaintCatalog();
QJsonArray getSeventvLocalBadgeCatalog();
quint64 getSeventvLocalCatalogRevision();

}  // namespace chatterino
