#ifndef FLOATINGDOCKWIDGET_H
#define FLOATINGDOCKWIDGET_H

/// @file floatingdockwidget.h
/// @brief 浮動時に独立ウィンドウ化・個別固定チェック付きタイトルバーを提供する QDockWidget

#include <QDockWidget>
#include <QPoint>

class QCheckBox;
class QEvent;
class QLabel;
class QToolButton;
class QWidget;

/**
 * @brief 浮動時も本体と同じ通常の独立ウィンドウとして前後を切り替えられ、
 *        浮動時専用のタイトルバーに個別の「ドックを固定」チェックボックスを表示するドック
 *
 * タイトルバーは実際に浮動化されたときに遅延生成する（起動時にドッキング中のドックへ
 * 不要な子ウィジェットを作らない）。
 */
class FloatingDockWidget : public QDockWidget
{
    Q_OBJECT

public:
    explicit FloatingDockWidget(const QString& title, QWidget* parent = nullptr);

    /// 指定ドックが固定（移動不可）状態か（ロック判定の単一正本）
    static bool isLocked(const QDockWidget* dock);

    void setVisible(bool visible) override;

signals:
    /// 浮動タイトルバーの「ドックを固定」チェックボックスが切り替えられた
    void lockToggleRequested(bool locked);

protected:
    bool event(QEvent* event) override;

private slots:
    void onTopLevelChanged(bool floating);
    void redockToMainWindow();
    void syncFloatingTitleText(const QString& title);
    void syncFloatingTitleBar(QDockWidget::DockWidgetFeatures currentFeatures);

private:
    void ensureFloatingTitleBarCreated();
    void attachFloatingTitleBar();
    void detachFloatingTitleBar();
    QRect titleBarRect() const;

    QWidget* m_floatingTitleBar = nullptr;
    QLabel* m_titleLabel = nullptr;
    QCheckBox* m_lockCheckBox = nullptr;
    QToolButton* m_floatButton = nullptr;
    QToolButton* m_closeButton = nullptr;
    bool m_fallbackDragging = false;
    QPoint m_fallbackDragOffset;
};

#endif // FLOATINGDOCKWIDGET_H
