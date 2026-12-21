#ifndef JOSEKISTUDYUICONTROLLER_H
#define JOSEKISTUDYUICONTROLLER_H

/// @file josekistudyuicontroller.h
/// @brief 定跡学習（コース一覧・学習ダイアログ）の起動・駒音連携・操作可否ガード

#include <QObject>

class OperationPolicy;
class PieceSoundPlayer;
class QWidget;

/**
 * @brief メニュー・定跡ウィンドウからの「定跡学習…」起動を統括する UI コントローラ
 */
class JosekiStudyUiController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;           ///< ダイアログの親（必須）
        PieceSoundPlayer* pieceSoundPlayer = nullptr; ///< 学習画面の駒音再生先（任意）
        const OperationPolicy* operationPolicy = nullptr; ///< 動作状態に基づく起動可否判定（任意）
    };

    explicit JosekiStudyUiController(const Deps& deps, QObject* parent = nullptr);

public slots:
    /// 定跡学習コース一覧ダイアログを開く（待機中のみ許可）
    void openCourseDialog();

private:
    Deps m_deps;
};

#endif // JOSEKISTUDYUICONTROLLER_H
