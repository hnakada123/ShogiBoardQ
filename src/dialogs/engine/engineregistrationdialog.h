#ifndef ENGINEREGISTRATIONDIALOG_H
#define ENGINEREGISTRATIONDIALOG_H

/// @file engineregistrationdialog.h
/// @brief エンジン登録ダイアログクラスの定義

#include "appdialog.h"
#include <memory>

class QDragEnterEvent;
class QDropEvent;
class QMimeData;

namespace Ui {
class EngineRegistrationDialog;
}

class EngineRegistrationHandler;

// エンジン登録ダイアログ
class EngineRegistrationDialog : public AppDialog
{
    Q_OBJECT

public:
    // コンストラクタ
    explicit EngineRegistrationDialog(QWidget *parent = nullptr);

    // デストラクタ
    ~EngineRegistrationDialog() override;

private slots:
    // 追加ボタンが押されたときに呼び出されるスロット
    void addEngineFromFileSelection();

    // 削除ボタンが押されたときに呼び出されるスロット
    void removeEngine();

    // 設定ボタンが押されたときに呼び出されるスロット
    void configureEngine();

    /// 画面の一覧をハンドラの一覧（正本）から作り直す（選んでいたエンジンは名前で選び直す）
    void rebuildEngineList();

    // エンジン登録完了時のスロット
    void onEngineRegistered(const QString& engineName);

    // ハンドラエラー時のスロット
    void onHandlerError(const QString& errorMessage);

    // 登録処理の進行状態変化時のスロット
    void onRegistrationInProgressChanged(bool inProgress);
    /// 選んだエンジンに合わせて、右の詳細・ボタン・下の案内を作り直す
    void updateSelectionState();

    /// 選んだエンジンを一覧の1つ上・1つ下へ動かす（各画面のエンジンの一覧の順）
    void moveSelectedUp();
    void moveSelectedDown();

    /// 選んだエンジンの実行ファイルの場所をクリップボードに入れる
    void copyEnginePath();

    /// 見つからない実行ファイルの場所を、ファイルの選択で指定し直す
    void relocateSelectedEngine();

protected:
    /// 実行ファイルを1つだけドロップされたら、「追加…」と同じく登録する
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    std::unique_ptr<Ui::EngineRegistrationDialog> ui;
    EngineRegistrationHandler* m_handler = nullptr;   ///< 登録の処理（親はこのダイアログ）

    /// 役割・アイコン・見出しの大きさを付ける（文字の大きさの設定より前に呼ぶ）
    void applyAppearance();
    // シグナル・スロットの接続を行う。
    void initializeSignals() const;
    /// 1つだけ選んだ行（選んでいなければ -1）
    int selectedRow() const;
    /// 行 row の詳細を右に出す（-1 なら、登録が無い・選んでいないことの案内）
    void showDetail(int row);
    /// 一覧の行を offset だけ動かす
    void moveSelected(int offset);
    /// ドロップされたものが、登録を始められる1つのファイルか（そのパス。違えば空）
    QString droppedEnginePath(const QMimeData* mimeData) const;
};

#endif // ENGINEREGISTRATIONDIALOG_H
