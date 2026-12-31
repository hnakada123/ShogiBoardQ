#ifndef KIFULIBRARYUICONTROLLER_H
#define KIFULIBRARYUICONTROLLER_H

/// @file kifulibraryuicontroller.h
/// @brief 棋譜ライブラリ・個人戦績ダイアログのモードレス管理とメイン画面連携コントローラ

#include <QObject>
#include <QPointer>

#include "kifulibrarysession.h"

class AppActivityState;
class KifuFileController;
class KifuLibraryDialog;
class KifuNavigationState;
class OperationPolicy;
class QWidget;

/**
 * @brief メニューの「棋譜ライブラリ・個人戦績」の画面を開き、表示中の局面と「開いてよいか」を渡す
 *
 * 棋譜ライブラリ（索引・スキャン。KifuLibrarySession）を持ち、保存・自動保存した棋譜を知らせる
 * （画面が開いていなくても索引に入る）。
 */
class KifuLibraryUiController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;
        KifuFileController* kifuFileController = nullptr;
        const KifuNavigationState* navState = nullptr;
        const OperationPolicy* operationPolicy = nullptr;
        const AppActivityState* activity = nullptr;
    };

    explicit KifuLibraryUiController(const Deps& deps, QObject* parent = nullptr);

    KifuLibrarySession* library() { return &m_library; }

public slots:
    /// 棋譜ライブラリ・個人戦績ウィンドウを開く（既に開いていれば前面に出す）
    void openLibraryDialog();

private slots:
    void syncCurrentPosition();
    void syncOpenPermission();

private:
    bool canReplaceMainRecord() const;

    Deps m_deps;
    KifuLibrarySession m_library;
    QPointer<KifuLibraryDialog> m_dialog;
};

#endif // KIFULIBRARYUICONTROLLER_H
