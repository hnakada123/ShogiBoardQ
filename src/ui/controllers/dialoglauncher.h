#ifndef DIALOGLAUNCHER_H
#define DIALOGLAUNCHER_H

/// @file dialoglauncher.h
/// @brief メニューから開くダイアログの起動

#include <QObject>
#include <QPointer>
#include <utility>


class QWidget;
class ShogiView;
class BoardAppearanceDialog;
class PieceSoundPlayer;
class ByoyomiSoundPlayer;
class EvaluationChartWidget;

/**
 * @brief メニューから開くダイアログを、必要な部品を渡して開く
 *
 * 責務:
 * - バージョン情報、エンジン設定、成り確認、持将棋判定、
 *   詰将棋の対局・生成、駒音・盤の外観・文字の大きさ・評価値グラフの表示の設定の各ダイアログ起動
 *
 * 結果を使う部品があるダイアログは、その部品が自分で開く（対局開始は LocalGameUiController、通信対局は CsaGameUiController、
 * 棋譜の貼り付けと局面集は KifuFileController）。ここで開くのは、結果を受ける部品のないダイアログ
 * （設定・情報・詰将棋）。
 */
class DialogLauncher : public QObject
{
    Q_OBJECT

public:
    /// 依存（すべて非所有。MainWindowComposer が起動時に作って渡す）
    struct Deps {
        QWidget* parentWidget = nullptr;
        ShogiView* shogiView = nullptr;
        PieceSoundPlayer* pieceSoundPlayer = nullptr;
        ByoyomiSoundPlayer* byoyomiSoundPlayer = nullptr;
        EvaluationChartWidget* evalChart = nullptr;        ///< 表示設定を変える評価値グラフ
    };

    explicit DialogLauncher(const Deps& deps, QObject* parent = nullptr);
    ~DialogLauncher() override = default;

public slots:
    void displayVersionInformation();
    /// ホームページを表示言語のページで開く
    void openProjectWebsite();
    /// 使い方のガイドの目次を表示言語のページで開く
    void openGuide();
    /// 主画面のショートカットの一覧（メニューの項目と、主画面に足した操作から作る）
    void displayShortcutList();
    void displayEngineSettingsDialog();
    void displayJishogiScoreDialog();
    void displayTsumeshogiGeneratorDialog();
    void displayTsumePlayDialog();
    void displayPieceSoundSettingsDialog();
    void displayByoyomiSoundSettingsDialog();
    void displayBoardAppearanceDialog();
    void displayFontSettingsDialog();
    /// 評価値グラフの「表示設定…」（決めた設定をグラフに渡す）
    void displayEvaluationChartSettings();

signals:
    /// エンジン登録ダイアログを閉じた（登録エンジンの一覧が変わったかもしれない）
    void engineListChanged();
    /// 詰将棋の画面で棋譜をファイルに保存した
    void kifuSaved(const QString& filePath);

private:
    Deps m_deps;
    // 盤の外観の設定は開いたまま盤を見比べられるようにモードレスで1つだけ開く（閉じたら破棄）
    QPointer<BoardAppearanceDialog> m_appearanceDialog;
};

#endif // DIALOGLAUNCHER_H
