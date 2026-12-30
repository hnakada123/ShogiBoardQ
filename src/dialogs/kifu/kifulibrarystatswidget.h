#ifndef KIFULIBRARYSTATSWIDGET_H
#define KIFULIBRARYSTATSWIDGET_H

/// @file kifulibrarystatswidget.h
/// @brief 棋譜ライブラリの「個人戦績・戦型別勝率」タブウィジェット

#include <QHash>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "kifulibrarytypes.h"

class KifuLibraryRepository;
class QComboBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QTableWidget;
class QTabWidget;

/**
 * @brief 自分の対局者名に基づいて総合成績・先後別勝率・戦型/囲い別勝率を表示するパネル
 *
 * 戦型・囲いの行をダブルクリックすると openingFilterRequested を発行し、一覧タブで該当棋譜を絞り込める。
 */
class KifuLibraryStatsWidget : public QWidget
{
    Q_OBJECT

public:
    explicit KifuLibraryStatsWidget(KifuLibraryRepository* repository, QWidget* parent = nullptr);

    void setOpeningTitles(QHash<QString, QString> titles);
    void setPlayerNamesText(const QString& text);
    /// 欄が空のときに入れる自分の名前（対局開始ダイアログの名前）
    void setOwnName(const QString& name);
    /// 保存する名前（空か自分の名前のままなら空。対局開始ダイアログの名前を替えたら、それに従う）
    QString playerNamesText() const;
    QStringList parsedPlayerNames() const;

    /// 手合割選択肢・頻出プレイヤー候補・集計表示を更新する
    void refresh(const QStringList& handicaps, const QStringList& suggestedPlayers);

signals:
    /// 戦型または囲い ID での一覧絞り込みが要求された
    void openingFilterRequested(const QString& openingOrCastleId);

private slots:
    void recomputeStats();
    void onSuggestedPlayerTriggered();
    void onTableCellDoubleClicked(int row, int column);

private:
    void buildUi();
    void fillOwnName();
    QTableWidget* createBreakdownTable();
    void populateBreakdownTable(QTableWidget* table, const QList<KifuPlayerStats::BreakdownRow>& rows) const;
    static QString formatTallyCard(const KifuPlayerStats::Tally& tally);

    KifuLibraryRepository* m_repo = nullptr;
    QHash<QString, QString> m_openingTitles;
    QString m_ownName;

    QLineEdit* m_playerNamesEdit = nullptr;
    QPushButton* m_suggestBtn = nullptr;
    QMenu* m_suggestMenu = nullptr;
    QComboBox* m_handicapCombo = nullptr;
    QPushButton* m_refreshBtn = nullptr;

    QLabel* m_totalValueLabel = nullptr;
    QLabel* m_blackValueLabel = nullptr;
    QLabel* m_whiteValueLabel = nullptr;

    QTabWidget* m_breakdownTabs = nullptr;
    QTableWidget* m_myOpeningTable = nullptr;
    QTableWidget* m_myCastleTable = nullptr;
    QTableWidget* m_oppOpeningTable = nullptr;
};

#endif // KIFULIBRARYSTATSWIDGET_H
