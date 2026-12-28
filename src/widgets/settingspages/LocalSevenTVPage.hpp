// SPDX-FileCopyrightText: 2025 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/settingspages/SettingsPage.hpp"

#include <QJsonArray>

class QLineEdit;
class QListView;
class QLabel;
class QHideEvent;
class QSortFilterProxyModel;
class QShowEvent;
class QStandardItemModel;
class QTabWidget;
class QTimer;

namespace chatterino {

class LocalSevenTVPage : public SettingsPage
{
    Q_OBJECT

public:
    LocalSevenTVPage();

    bool filterElements(const QString &query) override;

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void refreshCatalog();
    void loadUserSelection(const QString &userName);
    void refreshCurrentAccount();
    void selectPaint(const QString &id);
    void selectBadge(const QString &id);
    void updateListSelection(QListView *view, QSortFilterProxyModel *proxy,
                             const QString &id);

    QLabel *accountLabel_{};
    QLineEdit *search_{};
    QTabWidget *cosmeticTabs_{};
    QListView *paintList_{};
    QListView *badgeList_{};
    QStandardItemModel *paintModel_{};
    QStandardItemModel *badgeModel_{};
    QSortFilterProxyModel *paintFilter_{};
    QSortFilterProxyModel *badgeFilter_{};
    QLabel *status_{};
    QPushButton *applyButton_{};
    QPushButton *removeButton_{};
    QPushButton *refreshButton_{};
    QTimer *catalogWatcher_{};
    QTimer *previewTimer_{};
    QString selectedPaintID_;
    QString selectedBadgeID_;
    QString currentAccountUserID_;
    bool sharedSelectionLoaded_{};
    quint64 catalogRevision_{};
    bool catalogInitialized_{};
};

}  // namespace chatterino
