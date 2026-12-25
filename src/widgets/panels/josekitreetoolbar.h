#ifndef JOSEKITREETOOLBAR_H
#define JOSEKITREETOOLBAR_H

/// @file josekitreetoolbar.h
/// @brief 定跡ツリーの上の操作列（起点・絞り込み・表示・検索・プレビュー・元に戻す）

#include <QString>
#include <QWidget>

#include "josekitree.h"

class JosekiTreeView;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLayout;
class QLineEdit;
class QPushButton;
class QSpinBox;

/**
 * @brief 定跡ツリーの上の操作列
 *
 * 絞り込みの条件の欄と、その保存・復元を受け持つ。図だけに関わる操作（2行目の表示・検索・横幅に合わせる深さ）は
 * attachTreeView() で結んだ図へ直接伝え、定跡から作り直すことになる操作はシグナルで知らせる。
 * 横幅に合わせて深さを決めているか（自動の深さ）の正本は図（JosekiTreeView::isAutoDepthEnabled）にある。
 */
class JosekiTreeToolBar : public QWidget
{
    Q_OBJECT

public:
    enum class RootMode {
        FollowCurrent = 0,  ///< 現在の局面に追従
        StartPosition = 1,  ///< 棋譜の開始局面（または平手初期局面）から表示
    };

    /// 操作列で決めた、ツリーを作る条件
    struct FilterSettings {
        RootMode rootMode = RootMode::FollowCurrent;
        int maxDepth = JosekiTree::Options::kDefaultMaxDepth;
        int maxMovesPerPosition = JosekiTree::Options::kDefaultMovesPerPosition;
        double minRatioPercent = 0.0;
        int minFrequency = 0;
        int maxNodes = JosekiTree::Options::kDefaultMaxNodes;
        JosekiTree::SortOrder sortOrder = JosekiTree::SortOrder::BookOrder;
    };

    explicit JosekiTreeToolBar(QWidget *parent = nullptr);

    /// 操作する図を結び、保存した設定を欄に入れる。深さは図の横幅で決まるので、図を画面に置いた後に1度だけ呼ぶ
    void attachTreeView(JosekiTreeView *view);

    FilterSettings filterSettings() const;

    /// 起点を固定しているかを表示へ反映する
    void setPinned(bool pinned, const QString &pinDescription);

    /// 「元に戻す」の有効状態と説明を更新する
    void setUndoState(bool canUndo, const QString &undoText);

    /// 自動の深さのとき、今の図の横幅から深さの欄を合わせる（値が変わったら true）
    bool syncAutoDepth();

    /// 検索に当たった手の数を、図の今の内容に合わせる
    void updateSearchCount();

    /// ミニ盤面プレビューを出す設定か
    bool isPreviewChecked() const;

signals:
    void filterSettingsChanged();
    void pinToggled(bool pinned);
    void resetExpansionsRequested();
    void undoRequested();
    void previewToggled(bool visible);

private slots:
    void onFilterChanged();
    void onDepthEdited();
    void onFittingMaxDepthChanged(int maxDepth);
    void onAutoDepthToggled(bool enabled);
    void onResetClicked();
    void onSubLabelModeChanged();
    void onSearchTextChanged(const QString &text);
    void onPreviewToggled(bool checked);

private:
    void addFilterControls(QLayout *flow);
    void addDisplayControls(QLayout *flow);
    void loadSettings();
    void saveFilterSettings() const;
    bool isAutoDepth() const;
    bool showDepth(int depth);
    void updateDepthToolTip();

    JosekiTreeView *m_view = nullptr; ///< 操作する図（所有しない。同じパネルの子）

    QComboBox *m_rootModeCombo = nullptr;
    QPushButton *m_pinButton = nullptr;
    QSpinBox *m_depthSpin = nullptr;
    QSpinBox *m_movesSpin = nullptr;
    QDoubleSpinBox *m_minRatioSpin = nullptr;
    QSpinBox *m_minFreqSpin = nullptr;
    QSpinBox *m_maxNodesSpin = nullptr;
    QComboBox *m_sortCombo = nullptr;
    QComboBox *m_subLabelCombo = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QLabel *m_searchCountLabel = nullptr;
    QPushButton *m_previewButton = nullptr;
    QPushButton *m_resetButton = nullptr;
    QPushButton *m_undoButton = nullptr;
};

#endif // JOSEKITREETOOLBAR_H
