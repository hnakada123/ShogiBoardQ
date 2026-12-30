#ifndef KIFULIBRARYUICONTROLLER_H
#define KIFULIBRARYUICONTROLLER_H

/// @file kifulibraryuicontroller.h
/// @brief 棋譜ライブラリ・個人戦績ダイアログのモードレス管理とメイン画面連携コントローラ

#include <QObject>
#include <QPointer>
#include <QString>

class AppActivityState;
class KifuFileController;
class KifuLibraryDialog;
class KifuNavigationState;
class OperationPolicy;
class QWidget;

/**
 * @brief メニューからの「棋譜ライブラリ・個人戦績」起動、メイン盤面の現在局面同期、
 *        対局保存・手動保存された棋譜の自動索引更新を統括する UI コントローラ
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

public slots:
    /// 棋譜ライブラリ・個人戦績ウィンドウを開く（既に開いていれば前面に出す）
    void openLibraryDialog();
    /// カスタム定跡コース変更時に戦型判定カタログを再構築する
    void reloadOpeningCatalog();
    /// 保存・自動保存された棋譜が監視フォルダ配下にあればライブラリ DB に反映する
    void onKifuSaved(const QString& filePath);

private slots:
    void syncCurrentPosition();
    void syncOpenPermission();

private:
    bool canReplaceMainRecord() const;

    Deps m_deps;
    QPointer<KifuLibraryDialog> m_dialog;
};

#endif // KIFULIBRARYUICONTROLLER_H
