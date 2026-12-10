#ifndef ENGINESETTINGSOPTIONHANDLER_H
#define ENGINESETTINGSOPTIONHANDLER_H

/// @file enginesettingsoptionhandler.h
/// @brief エンジン設定オプションのウィジェット生成・データ管理ハンドラ

#include <QObject>
#include <QHash>
#include <QList>
#include <functional>

#include "longlongspinbox.h"
#include "engineoption.h"
#include "engineoptionrow.h"
#include "engineresourceadvisor.h"
#include "collapsiblegroupbox.h"

class QTimer;
class QVBoxLayout;

namespace EngineSettings {
// ファイルまたはディレクトリ選択のためのEnum型の定義
enum class FileType {
    File = 0,
    Directory = 1
};
}

/// エンジン設定オプションのウィジェット生成・データ管理を担当するハンドラ。
/// オプションごとに行（EngineOptionRow）と状態（OptionEntry）を 1 箇所で持ち、
/// 名前→番号のハッシュ引き（O(1)）と単一行の差分更新を行う。
class EngineSettingsOptionHandler : public QObject
{
    Q_OBJECT

public:
    using ChangeOrigin = EngineOptionRow::ChangeOrigin;

    /// 画面を開いてから変わったオプション1つ
    struct OptionChange {
        QString optionName;
        QString previousText;   ///< 画面を開いたときの値（画面の表記）
        QString currentText;    ///< 今の値（画面の表記）
        ChangeOrigin origin = ChangeOrigin::None;
    };

    explicit EngineSettingsOptionHandler(QWidget* parentWidget, QObject* parent = nullptr);

    void setEngineName(const QString& engineName) { m_engineName = engineName; }
    void setEngineAuthor(const QString& engineAuthor) { m_engineAuthor = engineAuthor; }
    const QString& engineName() const { return m_engineName; }
    const QString& engineAuthor() const { return m_engineAuthor; }

    /// パス・ファイル・ログ等のオプションか（自動化 API から読み書き禁止にする対象）
    static bool isPathOption(const EngineOption& option);

    // 設定ファイルからエンジンオプションを読み込む
    void readEngineOptions();

    /// 読み込んだエンジンオプション一覧を返す
    const QList<EngineOption>& options() const { return m_optionList; }

    // オプションウィジェットを生成してレイアウトに追加する
    void buildOptionWidgets(QVBoxLayout* layout);

    /// 現在の spin 型オプションの入力値を取得する
    QHash<QString, qint64> currentSpinValues() const;

    /// 指定したオプション名→値のマップを対応するウィジェットへ反映する（保存はしない）。
    /// 値が変わった項目には origin を変わった理由として付ける
    void applyOptionValues(const QHash<QString, QString>& values, ChangeOrigin origin);

    /// 未確定の数値入力・遅延中の変更通知をすべて確定する
    void commitPendingEdits();

    /// オプションごとの注意・危険を行の下に出す（表示が変わったら true）
    bool setOptionWarnings(const QHash<QString, ResourceFinding>& warnings);

    // エンジンオプションを既定値に戻す
    void restoreDefaultOptions();

    /// 1つの項目を、画面を開いたときの値に戻す
    void revertOption(const QString& optionName);
    /// すべての項目を、画面を開いたときの値に戻す
    void revertAllOptions();

    /// 画面を開いてから変わった項目（オプションの並び）
    QList<OptionChange> changes() const;

    /// 変わった項目だけを出す（false ですべてを出す）
    void setOnlyChangedVisible(bool onlyChanged);

    /// 項目の行が見えるように区分を開いて、その行を返す（無ければ nullptr）
    EngineOptionRow* revealOption(const QString& optionName);

    // ウィジェットの現在値を読み取り設定ファイルに保存する
    void writeEngineOptions();

signals:
    /// 入力欄の値が変わったときに通知する（変わった印は付け直してある）
    void optionValuesChanged();

private slots:
    void onEditorChanged();
    void onTextEditorChanged();
    void onPendingTextChangeTimeout();
    void onRevertRequested(const QString& optionName);

private:
    /// オプション1つの入力欄。型ごとの値の読み書きを持つ（型で分けるのは作るときだけ）
    struct OptionEditor {
        std::function<void(const QString&)> setValue;  ///< 値を入力欄に出す
        std::function<QString()> value;                ///< 入力欄の値（設定ファイルに書く形）
    };

    /// オプション1つ分のウィジェット・元値・変更元・所属区分をまとめたレコード
    struct OptionEntry {
        OptionEditor editor;
        EngineOptionRow* row = nullptr;
        QString originalValue;
        ChangeOrigin origin = ChangeOrigin::None;
        qsizetype groupIndex = -1;
    };

    /// 区分（基本設定など）の囲みと、その中のオプションの番号
    struct CategoryGroup {
        CollapsibleGroupBox* box = nullptr;
        QList<qsizetype> indexes;
    };

    QWidget* m_parentWidget;
    QString m_engineName;
    QString m_engineAuthor;
    QList<EngineOption> m_optionList;
    QList<OptionEntry> m_entries;              ///< m_optionList と同じ並び（USI_Ponder は row == nullptr）
    QHash<QString, qsizetype> m_nameToIndex;   ///< オプション名 → m_optionList / m_entries の番号（O(1)）

    QList<CategoryGroup> m_groups;
    QHash<const QObject*, qsizetype> m_editorIndexes;
    QHash<QString, LongLongSpinBox*> m_spinBoxes;
    QTimer* m_textChangeTimer = nullptr;
    bool m_suppressChangeSignal = false;
    bool m_onlyChanged = false;

    /// オプションの型に合った入力欄を作って行に足す
    OptionEditor createEditor(qsizetype index, const EngineOption& option, EngineOptionRow* row);
    OptionEditor createTextBox(qsizetype index, const EngineOption& option, EngineOptionRow* row);
    OptionEditor createSpinBox(qsizetype index, const EngineOption& option, EngineOptionRow* row);
    OptionEditor createCheckBox(qsizetype index, const EngineOption& option, EngineOptionRow* row);
    OptionEditor createButton(qsizetype index, const EngineOption& option, EngineOptionRow* row);
    OptionEditor createComboBox(qsizetype index, const EngineOption& option, EngineOptionRow* row);

    /// 入力欄の変更を受けるようにする（どの項目かは index で覚える）
    void watchEditor(QObject* editor, qsizetype index);

    /// 値を画面の表記にする（チェックはオン・オフ、ハッシュは MB を付ける）
    QString displayValue(qsizetype index, const QString& value) const;

    /// 名前の項目の番号（無ければ -1。O(1)）
    qsizetype indexOf(const QString& optionName) const;

    /// 単一行と所属区分の変更印だけを更新する（O(1)）
    void refreshEntryMark(qsizetype index);
    void refreshGroupBadge(qsizetype groupIndex);
    void applyGroupVisibility(const CategoryGroup& group);

    /// 変わった印（全行と全区分の見出しの札）を今の値に合わせ、変わった項目だけの表示を付け直す
    void refreshChangeMarks();
    void applyRowVisibility();

    /// 値を入れ替えてから印を付け直して知らせる（入れる間の変更の知らせは止める）
    void setValues(const QHash<qsizetype, QString>& values, ChangeOrigin origin);

    // イベントフィルター（スピンボックス・コンボボックスのホイール操作抑止）
    bool eventFilter(QObject* obj, QEvent* e) override;
};

#endif // ENGINESETTINGSOPTIONHANDLER_H
