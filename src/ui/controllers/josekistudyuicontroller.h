#ifndef JOSEKISTUDYUICONTROLLER_H
#define JOSEKISTUDYUICONTROLLER_H

/// @file josekistudyuicontroller.h
/// @brief 定跡学習（コース一覧・定跡ファイル暗記・戦型自動判定表示・メイン画面連携・操作可否ガード）

#include <QObject>
#include <QPointer>
#include <QString>
#include <functional>

#include "josekiopeningdetector.h"
#include "josekistudydialog.h"
#include "shogitypes.h"

class AppActivityState;
class JosekiBookSession;
class KifuFileController;
class KifuNavigationState;
class OperationPolicy;
class PieceSoundPlayer;
class QAction;
class QStatusBar;
class QToolButton;
class QWidget;

/**
 * @brief メニュー・定跡ウィンドウ・定跡ツリー・ステータスバー戦型表示からの「定跡学習」起動と
 *        メイン画面連携を統括する UI コントローラ
 */
class JosekiStudyUiController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;                      ///< ダイアログの親（必須）
        PieceSoundPlayer* pieceSoundPlayer = nullptr;         ///< 学習画面の駒音再生先（任意）
        const OperationPolicy* operationPolicy = nullptr;     ///< 動作状態に基づく起動可否判定（任意）
        const AppActivityState* activity = nullptr;           ///< 動作状態変更の購読先（任意）
        const JosekiBookSession* josekiBook = nullptr;        ///< 開いている定跡ファイル（任意）
        const KifuNavigationState* navState = nullptr;        ///< メイン画面の現在局面・手順取得（任意）
        KifuFileController* kifuFileController = nullptr;     ///< 未保存確認・SFEN 局面反映（任意）
        QStatusBar* statusBar = nullptr;                      ///< 戦型・囲い自動判定表示先（任意・非所有）
    };

    explicit JosekiStudyUiController(const Deps& deps, QObject* parent = nullptr);

    /// メイン画面側（対局開始・検討ドック前面化）の連携フックを設定する
    void setMainWindowHandoffs(std::function<void(Turn)> openShidareMatchFromCurrent,
                               std::function<void()> showConsiderationDock);

    /// ステータスバーに表示中の戦型・囲い判定ボタン（テスト検証・参照用）
    QToolButton* openingIndicatorButton() const;

public slots:
    /// 定跡学習コース一覧ダイアログを開く（待機中のみ許可）
    void openCourseDialog();
    /// 指定コースを選択した状態でコース一覧ダイアログを開く（待機中のみ許可）
    void openCourseDialogForCourse(const QString& storageId);
    /// 開いている定跡ファイルから指定局面（空なら現在局面／平手）起点の暗記練習を直接開く
    void openBookDrillFromPosition(const QString& startSfen = {});
    /// 戦型自動判定用のコース索引を再読み込みして表示を更新する
    void reloadOpeningDetector();

private slots:
    void dispatchPendingHandoff();
    void updateOpeningIndicator();
    void onOpeningIndicatorClicked();
    void onOpeningMenuActionTriggered(QAction* action);

private:
    enum class PendingHandoff { None, PlayShidare, Consider };

    void setupOpeningIndicator();
    void ensureDetectorBuilt();
    bool canOpenStudy() const;
    bool allowsOpeningHint() const;
    /// 判定した戦型・囲いの表示（先手は ▲、後手は △ を付ける。両者が同じなら印を付けずに 1 つ）
    QString openingIndicatorText() const;
    /// 判定した戦型・囲いのコース（同じコースは 1 つ。先手の戦法・囲い、後手の戦法・囲いの順）
    QList<JosekiOpeningDetector::Match> detectedCourses() const;
    QString currentMainSfen() const;
    QString currentLocaleCode() const;
    JosekiStudyDialog::MainWindowHandoff buildHandoff();
    bool applyPositionToMainWindow(const QString& sfen);
    bool requestPlayFromPosition(const QString& sfen, Turn learnerSide);
    bool requestConsiderPosition(const QString& sfen);

    Deps m_deps;
    std::function<void(Turn)> m_openShidareMatch;
    std::function<void()> m_showConsiderationDock;
    PendingHandoff m_pendingHandoff = PendingHandoff::None;
    Turn m_pendingHumanSide = Turn::Black;

    JosekiOpeningDetector m_detector;
    bool m_detectorBuilt = false;
    JosekiOpeningDetector::Result m_lastDetection;
    QPointer<QToolButton> m_openingButton;
};

#endif // JOSEKISTUDYUICONTROLLER_H
