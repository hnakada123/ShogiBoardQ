#ifndef ENGINEOPTIONROW_H
#define ENGINEOPTIONROW_H

/// @file engineoptionrow.h
/// @brief エンジン設定ダイアログのオプション1行（説明・入力欄・変更の印・注意）

#include <QFrame>
#include <QString>

#include "engineresourceadvisor.h"

class ElideLabel;
class QLabel;
class QPushButton;
class QVBoxLayout;
class QWidget;

/**
 * @brief エンジンのオプション1つを出す行
 *
 * 左の列に名前・説明・入力できる範囲、右の列に入力欄を置く。画面を開いてから値が変わった行は、
 * 左の青い帯と淡い青の背景・変わった理由の札・変更前の値と「元に戻す」で示す（色だけに頼らない）。
 * PC の上限に関わる注意・危険は行の下に出す。値の読み書きは持たず、受け手（EngineSettingsOptionHandler）が決める
 */
class EngineOptionRow : public QFrame
{
    Q_OBJECT

public:
    /// 画面を開いてから値が変わった理由
    enum class ChangeOrigin {
        None,         ///< 変わっていない
        Recommended,  ///< おすすめ設定を適用して変わった
        Defaults,     ///< 既定値に戻して変わった
        Manual        ///< 利用者が入力して変わった
    };

    EngineOptionRow(const QString& optionName, QWidget* parent);

    const QString& optionName() const { return m_optionName; }

    /// 見出し（太字）を入れ、そのラベルを返す（入力欄の buddy にする）
    QLabel* setTitle(const QString& text);
    /// 説明の文（空なら出さない）
    void setDescription(const QString& text);
    /// 入力できる範囲と既定値の文（空なら出さない）
    void setHint(const QString& text);
    /// 右の列に入力欄を足す（足した順に縦に並ぶ）
    void addEditor(QWidget* editor);
    /// 右の列の最初の入力欄にフォーカスを移す
    void focusEditor();

    /// 変わった印を付ける・外す（origin が None なら外す）。表示が変わったら true
    bool setChange(ChangeOrigin origin, const QString& previousText);
    bool isChanged() const { return m_origin != ChangeOrigin::None; }

    /// 行の下の注意・危険（Ok か空の文で消す）。表示が変わったら true
    bool setWarning(ResourceSeverity severity, const QString& message);

    /// 自動化 API からの読み書き・操作をこの行全体（変更前表示・元に戻す含む）で禁止する
    void setAutomationForbidden();

signals:
    /// 「元に戻す」が押された
    void revertRequested(const QString& optionName);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void onRevertClicked();

private:
    /// 「変更前: …」の短い値は省略せずに見せる（長い値だけを省く）
    void fitPreviousWidth();

    QString m_optionName;
    QLabel* m_title = nullptr;
    QLabel* m_badge = nullptr;
    QLabel* m_description = nullptr;
    QLabel* m_hint = nullptr;
    QVBoxLayout* m_editorColumn = nullptr;
    QWidget* m_firstEditor = nullptr;
    QWidget* m_changeLine = nullptr;
    ElideLabel* m_previous = nullptr;
    QPushButton* m_revert = nullptr;
    QLabel* m_warning = nullptr;
    ChangeOrigin m_origin = ChangeOrigin::None;
    QString m_previousText;
};

#endif // ENGINEOPTIONROW_H
