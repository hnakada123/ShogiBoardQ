#ifndef USICOMMANDCONTROLLER_H
#define USICOMMANDCONTROLLER_H

/// @file usicommandcontroller.h
/// @brief USI ログパネルからの手動コマンド送信コントローラ

#include <QObject>
#include <QPointer>
#include <QString>

class EngineSlots;
class UsiLogPanel;

/**
 * @brief USI ログパネルで入力された手動コマンドを稼働中のエンジン枠（E1 / E2）へ送信するコントローラ
 */
class UsiCommandController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        EngineSlots* engines = nullptr;
        UsiLogPanel* usiLog = nullptr;
    };

    explicit UsiCommandController(const Deps& deps, QObject* parent = nullptr);
    ~UsiCommandController() override;

public slots:
    /// USI ログパネルから入力されたコマンドを稼働中エンジンへ送信する
    void sendCommand(int target, const QString& command);

private:
    EngineSlots* m_engines = nullptr;
    QPointer<UsiLogPanel> m_usiLog;
};

#endif // USICOMMANDCONTROLLER_H
