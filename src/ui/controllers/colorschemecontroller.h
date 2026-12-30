#ifndef COLORSCHEMECONTROLLER_H
#define COLORSCHEMECONTROLLER_H

/// @file colorschemecontroller.h
/// @brief 「画面の配色」（自動・明るい・暗い）のメニューの処理の定義

#include <QObject>

class QAction;
class QActionGroup;
class QWidget;

/// 「設定」→「画面の配色」。選んだ配色を保存し、次の起動から使うことを知らせる（反映は main.cpp）
class ColorSchemeController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;   ///< 再起動の知らせの親
        QAction* system = nullptr;         ///< 自動（OS に合わせる）
        QAction* light = nullptr;
        QAction* dark = nullptr;
    };

    explicit ColorSchemeController(const Deps& deps, QObject* parent = nullptr);

private slots:
    /// 配色の項目が選ばれた（項目の data が設定の値）
    void onTriggered(QAction* action);

private:
    QActionGroup* m_group = nullptr;
    QWidget* m_parentWidget = nullptr;
};

#endif // COLORSCHEMECONTROLLER_H
