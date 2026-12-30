#ifndef JOSEKISTUDYDIALOG_H
#define JOSEKISTUDYDIALOG_H

/// @file josekistudydialog.h
/// @brief 定跡学習（解説モード・ドリルモード・復習・定跡ファイル暗記）の画面

#include "appdialog.h"
#include "josekistudycoordinator.h"

#include <QList>
#include <QString>
#include <functional>
#include <memory>

class JosekiStudyBoard;
class JosekiStudyProgressRepository;
class JosekiStudySidePanel;
class JosekiStudyTopBar;
class QPushButton;
class QShortcut;
class QShowEvent;
class QVBoxLayout;

/**
 * @brief 定跡コースや手持ち定跡ファイルを解説・ドリルで学ぶ画面
 *
 * 上段の帯（JosekiStudyTopBar）・盤（JosekiStudyBoard）・右側（JosekiStudySidePanel）を並べ、教材とモードの
 * 切り替え・手順を送るキー・設定の保存・メイン画面との連携を受け持つ。学習の進行（教材・復習・反撃の再生・
 * 解析）と操作できるものは JosekiStudyCoordinator が持つ。
 * 盤はメイン画面と別で、メイン画面の棋譜を変えない。
 */
class JosekiStudyDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit JosekiStudyDialog(QWidget* parent = nullptr);
    ~JosekiStudyDialog() override;

    /// コースと初期レッスンを設定して学習を開始する
    void setCourse(const JosekiCourse& course, const QString& lessonId,
                   JosekiStudyProgressRepository* progressRepo, const QString& localeCode);

    /// 手持ち定跡（JosekiBookStudySource）などのカスタム教材ソースで学習を開始する
    void setCustomSource(std::unique_ptr<JosekiStudySource> source,
                         JosekiStudyProgressRepository* progressRepo,
                         JosekiStudySession::Mode initialMode = JosekiStudySession::Mode::Drill,
                         int replyMode = -1);

    /// 復習を始める。1 局面 1 問で出題し、間違えた問題は最後にもう一度出す
    void setReview(const QList<JosekiReview::Item>& items, JosekiStudyProgressRepository* progressRepo);

    /// 実戦の悪手のやり直しドリルを始める（1 局面 1 問で出題し、間違えた問題は最後にもう一度出す。
    /// 解いた記録は progressRepo があるときだけ付ける）
    void setPracticalDrill(const QList<JosekiReview::Item>& items, const QString& title,
                           JosekiStudyProgressRepository* progressRepo = nullptr);

    /// メイン画面連携（「この局面から対局…」「メイン画面で検討」）のハンドラ
    struct MainWindowHandoff {
        /// 現在局面をメイン画面へ移して対局開始へ進む（成立したら true を返し、学習画面を閉じる）
        std::function<bool(const QString& sfen, Turn learnerSide)> playFromPosition;
        /// 現在局面をメイン画面へ移して検討タブを開く（成立したら true を返し、学習画面を閉じる）
        std::function<bool(const QString& sfen)> considerPosition;
    };

    /// メイン画面連携ハンドラを設定する（対応コールバックが有効なボタンのみ表示）
    void setMainWindowHandoff(MainWindowHandoff handoff);

    /// テスト用: 登録外手解析に使うエンジンパスを差し替える
    void setDeviationEngineOverrideForTesting(const QString& enginePath, int thinkMs = 300);

signals:
    /// 盤上で指し手が進んだ（駒音を鳴らすため）
    void movePlayed();
    /// メイン画面連携が成立して学習画面を閉じた（親のコース一覧も閉じる合図）
    void mainWindowHandoffCompleted();

protected:
    void showEvent(QShowEvent* event) override;
    void done(int result) override;

private slots:
    // 進行の知らせ
    void onSourceChanged();
    void onLessonCompleted();
    /// 操作できるもの・部品の表示を、今の状態に合わせる
    void updateControls();

    // 操作
    void onGuidedModeRequested();
    void onDrillModeRequested();
    void onReplyModeSelected(int mode);
    void onNextLessonRequested();
    void onPlayFromHereClicked();
    void onConsiderFromHereClicked();
    void onFontSizeChanged();
    void savePreferences();

private:
    void buildUi();
    void buildFooter(QVBoxLayout* root);
    void buildShortcuts();
    void connectStudy();
    void connectParts();

    void switchMode(JosekiStudySession::Mode mode);
    void showCourseTitle(const QString& title);

    JosekiStudyCoordinator* m_study = nullptr;
    MainWindowHandoff m_handoff;
    bool m_prefsSaved = false;

    JosekiStudyTopBar* m_topBar = nullptr;
    JosekiStudyBoard* m_board = nullptr;
    JosekiStudySidePanel* m_sidePanel = nullptr;

    // 手順を送るキー（解説モードの手順と、反撃手順の再生）
    QShortcut* m_firstKey = nullptr;
    QShortcut* m_prevKey = nullptr;
    QShortcut* m_nextKey = nullptr;
    QShortcut* m_lastKey = nullptr;

    // フッター連携ボタン
    QPushButton* m_playFromHereBtn = nullptr;
    QPushButton* m_considerFromHereBtn = nullptr;
};

#endif // JOSEKISTUDYDIALOG_H
