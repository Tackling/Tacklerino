// SPDX-FileCopyrightText: 2025 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/settingspages/LocalSevenTVPage.hpp"

#include "Application.hpp"
#include "messages/Emote.hpp"
#include "messages/Image.hpp"
#include "providers/seventv/SeventvBadges.hpp"
#include "providers/seventv/SeventvLocalCosmetics.hpp"
#include "providers/seventv/SeventvPaints.hpp"
#include "singletons/Settings.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QColor>
#include <QFontMetrics>
#include <QHash>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMetaObject>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QShowEvent>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionButton>
#include <QStyleOptionViewItem>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace {

using namespace chatterino;

constexpr int CosmeticIdRole = Qt::UserRole + 1;
constexpr int LivePreviewRole = Qt::UserRole + 2;

class CosmeticDelegate final : public QStyledItemDelegate
{
public:
    explicit CosmeticDelegate(bool paints, QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
        , paints_(paints)
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        auto panel = option;
        this->initStyleOption(&panel, index);
        panel.text.clear();
        const auto *style =
            panel.widget ? panel.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &panel, painter,
                           panel.widget);

        const QRect row = option.rect.adjusted(4, 3, -4, -3);
        QStyleOptionButton radio;
        radio.rect = QRect(row.left(), row.center().y() - 7, 14, 14);
        radio.state =
            QStyle::State_Enabled | (option.state & QStyle::State_MouseOver);
        if (option.state & QStyle::State_Selected)
        {
            radio.state |= QStyle::State_On;
        }
        else
        {
            radio.state |= QStyle::State_Off;
        }
        style->drawPrimitive(QStyle::PE_IndicatorRadioButton, &radio, painter,
                             panel.widget);

        const auto id = index.data(CosmeticIdRole).toString();
        const auto name = index.data(Qt::DisplayRole).toString();
        const QRect previewRect(row.left() + 22, row.top() + 4, 56,
                                row.height() - 8);
        const QRect nameRect(
            this->paints_ ? row.left() + 22 : previewRect.right() + 6,
            row.top(),
            row.right() -
                (this->paints_ ? row.left() + 22 : previewRect.right() + 6) + 1,
            row.height());
        if (id.isEmpty())
        {
            painter->save();
            painter->setPen(option.palette.color(QPalette::Text));
            painter->drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft, name);
            painter->restore();
            return;
        }

        if (this->paints_)
        {
            const auto paint = getApp()->getSeventvPaints()->getKnownPaint(id);
            if (paint)
            {
                const auto previewHeight = std::min(
                    nameRect.height(), QFontMetrics(option.font).height() + 12);
                const QRect previewTextRect(
                    nameRect.left(), nameRect.center().y() - previewHeight / 2,
                    nameRect.width(), previewHeight);
                auto pixmap = this->paintPreviewCache_.value(id);
                if (pixmap.isNull() || index.data(LivePreviewRole).toBool())
                {
                    const auto previewName =
                        QFontMetrics(option.font)
                            .elidedText(name, Qt::ElideRight, nameRect.width());
                    pixmap = paint->getPixmap(previewName, option.font,
                                              QColor("#d8d8d8"),
                                              previewTextRect.size(), 1, 1);
                    if (!index.data(LivePreviewRole).toBool())
                    {
                        this->paintPreviewCache_.insert(id, pixmap);
                    }
                }
                painter->drawPixmap(previewTextRect.topLeft(), pixmap);
                return;
            }
        }
        else
        {
            const auto badge = getApp()->getSeventvBadges()->getKnownBadge(id);
            if (badge)
            {
                const auto pixmap =
                    (*badge)->images.getImage1()->pixmapOrLoad();
                if (pixmap)
                {
                    const auto imageRect =
                        QRect(previewRect.left(), previewRect.center().y() - 14,
                              28, 28);
                    painter->drawPixmap(
                        imageRect,
                        pixmap->scaled(imageRect.size(), Qt::KeepAspectRatio,
                                       Qt::SmoothTransformation));
                }
            }
        }
        painter->save();
        painter->setPen(option.palette.color(QPalette::Text));
        painter->drawText(
            nameRect, Qt::AlignVCenter | Qt::AlignLeft,
            QFontMetrics(option.font)
                .elidedText(name, Qt::ElideRight, nameRect.width()));
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &,
                   const QModelIndex &) const override
    {
        return {230, 46};
    }

    void clearPreviewCache() const
    {
        this->paintPreviewCache_.clear();
    }

private:
    bool paints_;
    mutable QHash<QString, QPixmap> paintPreviewCache_;
};

void addCatalogItems(QStandardItemModel *model, const QJsonArray &catalog,
                     bool paints)
{
    QList<QStandardItem *> items;
    auto *none = new QStandardItem("None");
    none->setData(QString{}, CosmeticIdRole);
    items.append(none);

    for (const auto &value : catalog)
    {
        const auto cosmetic = value.toObject();
        const auto id = cosmetic["id"].toString();
        if (!paints &&
            !getApp()->getSeventvBadges()->getKnownBadge(id).has_value())
        {
            continue;
        }
        auto *item = new QStandardItem(cosmetic["name"].toString());
        item->setData(id, CosmeticIdRole);
        item->setToolTip(cosmetic["name"].toString());
        if (paints)
        {
            const auto layers = cosmetic["data"].toObject()["layers"].toArray();
            const bool livePreview = std::any_of(
                layers.begin(), layers.end(), [](const QJsonValue &layer) {
                    return layer.toObject()["ty"]
                               .toObject()["__typename"]
                               .toString() == "PaintLayerTypeImage";
                });
            item->setData(livePreview, LivePreviewRole);
        }
        items.append(item);
    }
    model->appendColumn(items);
}

}  // namespace

namespace chatterino {

LocalSevenTVPage::LocalSevenTVPage()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);

    auto *title = new QLabel("Local 7TV paints and badges", this);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    titleFont.setPointSize(titleFont.pointSize() + 2);
    title->setFont(titleFont);
    layout->addWidget(title);

    auto *description = new QLabel(
        "Choose a paint and badge to display for a Twitch username on this "
        "device. Other 7TV cosmetics remain visible when no local choice is "
        "set. Select a cosmetic to preview it; badge changes apply to new "
        "messages.",
        this);
    description->setWordWrap(true);
    layout->addWidget(description);

    this->targetUser_ = new QLineEdit(this);
    this->targetUser_->setPlaceholderText("Twitch username");
    layout->addWidget(this->targetUser_);

    auto *searchRow = new QHBoxLayout;
    searchRow->addWidget(new QLabel("Search", this));
    this->search_ = new QLineEdit(this);
    this->search_->setPlaceholderText("Search paints or badges by name");
    this->search_->setClearButtonEnabled(true);
    searchRow->addWidget(this->search_, 1);
    layout->addLayout(searchRow);

    this->paintModel_ = new QStandardItemModel(this);
    this->badgeModel_ = new QStandardItemModel(this);
    this->paintFilter_ = new QSortFilterProxyModel(this);
    this->badgeFilter_ = new QSortFilterProxyModel(this);
    for (auto *filter : {this->paintFilter_, this->badgeFilter_})
    {
        filter->setFilterCaseSensitivity(Qt::CaseInsensitive);
        filter->setFilterKeyColumn(0);
    }
    this->paintFilter_->setSourceModel(this->paintModel_);
    this->badgeFilter_->setSourceModel(this->badgeModel_);

    this->cosmeticTabs_ = new QTabWidget(this);
    this->paintList_ = new QListView(this->cosmeticTabs_);
    this->badgeList_ = new QListView(this->cosmeticTabs_);
    for (auto *list : {this->paintList_, this->badgeList_})
    {
        list->setViewMode(QListView::IconMode);
        list->setFlow(QListView::LeftToRight);
        list->setWrapping(true);
        list->setResizeMode(QListView::Adjust);
        list->setMovement(QListView::Static);
        list->setGridSize({230, 46});
        list->setSelectionMode(QAbstractItemView::SingleSelection);
        list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    }
    this->paintList_->setItemDelegate(new CosmeticDelegate(true, this));
    this->badgeList_->setItemDelegate(new CosmeticDelegate(false, this));
    this->paintList_->setModel(this->paintFilter_);
    this->badgeList_->setModel(this->badgeFilter_);
    this->cosmeticTabs_->addTab(this->paintList_, "Paints");
    this->cosmeticTabs_->addTab(this->badgeList_, "Badges");
    layout->addWidget(this->cosmeticTabs_, 1);

    auto *actions = new QHBoxLayout;
    auto *apply = new QPushButton("Apply local cosmetics", this);
    auto *remove = new QPushButton("Remove for username", this);
    this->refreshButton_ = new QPushButton("Refresh 7TV catalog", this);
    actions->addWidget(apply);
    actions->addWidget(remove);
    actions->addStretch();
    actions->addWidget(this->refreshButton_);
    layout->addLayout(actions);

    this->status_ = new QLabel(this);
    layout->addWidget(this->status_);

    QObject::connect(
        this->search_, &QLineEdit::textChanged, this,
        [this](const QString &text) {
            this->paintFilter_->setFilterFixedString(text);
            this->badgeFilter_->setFilterFixedString(text);
            this->updateListSelection(this->paintList_, this->paintFilter_,
                                      this->selectedPaintID_);
            this->updateListSelection(this->badgeList_, this->badgeFilter_,
                                      this->selectedBadgeID_);
        });
    QObject::connect(
        this->cosmeticTabs_, &QTabWidget::currentChanged, this,
        [this](int index) {
            this->search_->setPlaceholderText(
                index == 0 ? "Search paints by name" : "Search badges by name");
        });
    QObject::connect(this->paintList_->selectionModel(),
                     &QItemSelectionModel::currentChanged, this,
                     [this](const QModelIndex &current, const QModelIndex &) {
                         if (current.isValid())
                         {
                             this->selectedPaintID_ =
                                 current.data(CosmeticIdRole).toString();
                         }
                     });
    QObject::connect(this->badgeList_->selectionModel(),
                     &QItemSelectionModel::currentChanged, this,
                     [this](const QModelIndex &current, const QModelIndex &) {
                         if (current.isValid())
                         {
                             this->selectedBadgeID_ =
                                 current.data(CosmeticIdRole).toString();
                         }
                     });
    QObject::connect(this->targetUser_, &QLineEdit::textChanged, this,
                     [this](const QString &name) {
                         this->loadUserSelection(name);
                     });
    QObject::connect(apply, &QPushButton::clicked, this, [this] {
        const auto user = this->targetUser_->text().trimmed().toLower();
        if (user.isEmpty())
        {
            this->status_->setText("Enter a Twitch username first.");
            return;
        }

        auto rows =
            QJsonDocument::fromJson(
                getSettings()->localSevenTVCosmetics.getValue().toUtf8())
                .array();
        QJsonArray updated;
        for (const auto &value : rows)
        {
            if (value.toObject()["user"].toString().compare(
                    user, Qt::CaseInsensitive) != 0)
            {
                updated.append(value);
            }
        }
        updated.append(QJsonObject{{"user", user},
                                   {"paint", this->selectedPaintID_},
                                   {"badge", this->selectedBadgeID_}});
        getSettings()->localSevenTVCosmetics = QString::fromUtf8(
            QJsonDocument(updated).toJson(QJsonDocument::Compact));
        getApp()->getSeventvPaints()->assignLocalPaint(user,
                                                       this->selectedPaintID_);
        getApp()->getSeventvBadges()->assignLocalBadgeToUsername(
            user, this->selectedBadgeID_);
        this->status_->setText("Local cosmetics applied for " + user + ".");
    });
    QObject::connect(remove, &QPushButton::clicked, this, [this] {
        const auto user = this->targetUser_->text().trimmed().toLower();
        if (user.isEmpty())
        {
            this->status_->setText("Enter a Twitch username first.");
            return;
        }

        auto rows =
            QJsonDocument::fromJson(
                getSettings()->localSevenTVCosmetics.getValue().toUtf8())
                .array();
        QJsonArray updated;
        for (const auto &value : rows)
        {
            if (value.toObject()["user"].toString().compare(
                    user, Qt::CaseInsensitive) != 0)
            {
                updated.append(value);
            }
        }
        getSettings()->localSevenTVCosmetics = QString::fromUtf8(
            QJsonDocument(updated).toJson(QJsonDocument::Compact));
        getApp()->getSeventvPaints()->assignLocalPaint(user, {});
        getApp()->getSeventvBadges()->assignLocalBadgeToUsername(user, {});
        this->selectPaint({});
        this->selectBadge({});
        this->status_->setText("Local cosmetics removed for " + user + ".");
    });
    QObject::connect(this->refreshButton_, &QPushButton::clicked, this, [this] {
        this->refreshButton_->setEnabled(false);
        this->status_->setText("Refreshing from 7TV…");
        QPointer<LocalSevenTVPage> page(this);
        refreshSeventvCosmetics([page](bool success) {
            if (!page)
            {
                return;
            }
            QMetaObject::invokeMethod(
                page.data(),
                [page, success] {
                    if (!page)
                    {
                        return;
                    }
                    page->refreshButton_->setEnabled(true);
                    page->status_->setText(
                        success
                            ? "Cosmetics refreshed from 7TV."
                            : "Refresh failed; keeping the current catalog.");
                    page->refreshCatalog();
                },
                Qt::QueuedConnection);
        });
    });

    this->catalogWatcher_ = new QTimer(this);
    this->catalogWatcher_->setInterval(30000);
    QObject::connect(this->catalogWatcher_, &QTimer::timeout, this, [this] {
        if (this->catalogRevision_ != getSeventvLocalCatalogRevision())
        {
            this->refreshCatalog();
        }
    });
    this->previewTimer_ = new QTimer(this);
    this->previewTimer_->setInterval(100);
    QObject::connect(this->previewTimer_, &QTimer::timeout, this, [this] {
        this->paintList_->viewport()->update();
        this->badgeList_->viewport()->update();
    });
}

void LocalSevenTVPage::showEvent(QShowEvent *event)
{
    SettingsPage::showEvent(event);
    if (!this->catalogInitialized_ ||
        this->catalogRevision_ != getSeventvLocalCatalogRevision())
    {
        this->refreshCatalog();
    }
    this->catalogWatcher_->start();
    this->previewTimer_->start();
}

void LocalSevenTVPage::hideEvent(QHideEvent *event)
{
    this->catalogWatcher_->stop();
    this->previewTimer_->stop();
    SettingsPage::hideEvent(event);
}

bool LocalSevenTVPage::filterElements(const QString &query)
{
    if (query.isEmpty() ||
        QStringLiteral("local 7tv paints and badges")
            .contains(query, Qt::CaseInsensitive) ||
        query.contains("paint", Qt::CaseInsensitive) ||
        query.contains("badge", Qt::CaseInsensitive))
    {
        return true;
    }

    const auto matchesModel = [&query](QStandardItemModel *model) {
        for (int row = 0; row < model->rowCount(); ++row)
        {
            if (model->item(row)->text().contains(query, Qt::CaseInsensitive))
            {
                return true;
            }
        }
        return false;
    };
    const auto matchesCatalog = [&query](const QJsonArray &catalog) {
        for (const auto &value : catalog)
        {
            if (value.toObject()["name"].toString().contains(
                    query, Qt::CaseInsensitive))
            {
                return true;
            }
        }
        return false;
    };
    const bool paintMatch = matchesModel(this->paintModel_) ||
                            matchesCatalog(getSeventvLocalPaintCatalog());
    const bool badgeMatch = matchesModel(this->badgeModel_) ||
                            matchesCatalog(getSeventvLocalBadgeCatalog());
    if (paintMatch || badgeMatch)
    {
        this->cosmeticTabs_->setCurrentIndex(paintMatch ? 0 : 1);
        this->search_->setText(query);
        return true;
    }
    return false;
}

void LocalSevenTVPage::refreshCatalog()
{
    this->catalogRevision_ = getSeventvLocalCatalogRevision();
    this->catalogInitialized_ = true;
    static_cast<CosmeticDelegate *>(this->paintList_->itemDelegate())
        ->clearPreviewCache();
    this->paintModel_->clear();
    this->badgeModel_->clear();
    addCatalogItems(this->paintModel_, getSeventvLocalPaintCatalog(), true);
    addCatalogItems(this->badgeModel_, getSeventvLocalBadgeCatalog(), false);
    this->paintFilter_->setFilterFixedString(this->search_->text());
    this->badgeFilter_->setFilterFixedString(this->search_->text());
    this->updateListSelection(this->paintList_, this->paintFilter_,
                              this->selectedPaintID_);
    this->updateListSelection(this->badgeList_, this->badgeFilter_,
                              this->selectedBadgeID_);
    this->cosmeticTabs_->setTabText(
        0, QString("Paints (%1)").arg(this->paintModel_->rowCount() - 1));
    this->cosmeticTabs_->setTabText(
        1, QString("Badges (%1)").arg(this->badgeModel_->rowCount() - 1));
}

void LocalSevenTVPage::loadUserSelection(const QString &userName)
{
    this->selectedPaintID_.clear();
    this->selectedBadgeID_.clear();
    const auto wanted = userName.trimmed();
    const auto rows =
        QJsonDocument::fromJson(
            getSettings()->localSevenTVCosmetics.getValue().toUtf8())
            .array();
    for (const auto &value : rows)
    {
        const auto row = value.toObject();
        if (row["user"].toString().compare(wanted, Qt::CaseInsensitive) == 0)
        {
            this->selectedPaintID_ = row["paint"].toString();
            this->selectedBadgeID_ = row["badge"].toString();
            break;
        }
    }
    this->updateListSelection(this->paintList_, this->paintFilter_,
                              this->selectedPaintID_);
    this->updateListSelection(this->badgeList_, this->badgeFilter_,
                              this->selectedBadgeID_);
}

void LocalSevenTVPage::selectPaint(const QString &id)
{
    this->selectedPaintID_ = id;
    this->updateListSelection(this->paintList_, this->paintFilter_, id);
}

void LocalSevenTVPage::selectBadge(const QString &id)
{
    this->selectedBadgeID_ = id;
    this->updateListSelection(this->badgeList_, this->badgeFilter_, id);
}

void LocalSevenTVPage::updateListSelection(QListView *view,
                                           QSortFilterProxyModel *proxy,
                                           const QString &id)
{
    for (int row = 0; row < proxy->rowCount(); ++row)
    {
        const auto index = proxy->index(row, 0);
        if (index.data(CosmeticIdRole).toString() == id)
        {
            view->setCurrentIndex(index);
            return;
        }
    }
    view->clearSelection();
}

}  // namespace chatterino
