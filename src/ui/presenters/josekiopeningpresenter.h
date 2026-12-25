#ifndef JOSEKIOPENINGPRESENTER_H
#define JOSEKIOPENINGPRESENTER_H

/// @file josekiopeningpresenter.h
/// @brief 表示中の手順の戦型・囲いをステータスバーに出す

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include "josekiopeningdetector.h"

class AppActivityState;
class KifuNavigationState;
class OperationPolicy;
class QAction;
class QStatusBar;
class QToolButton;

/**
 * @brief 表示中の手順の戦型・囲いを判定し、ステータスバーのボタンに出す
 *
 * 表示中の手と動作状態が変わるたびに出し直す。押されたらコースを知らせるだけで、
 * 定跡学習の画面を開くのは受け手（JosekiStudyUiController）。
 */
class JosekiOpeningPresenter : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QStatusBar* statusBar = nullptr;                  ///< 表示先（必須・非所有）
        const KifuNavigationState* navState = nullptr;    ///< 表示中の手順（必須）
        const OperationPolicy* operationPolicy = nullptr; ///< 出してよいか・定跡学習を開けるか（必須）
        const AppActivityState* activity = nullptr;       ///< 動作状態の変化の知らせ（必須）
    };

    explicit JosekiOpeningPresenter(const Deps& deps, QObject* parent = nullptr);

    /// ステータスバーのボタン（テスト用）
    QToolButton* indicatorButton() const;

public slots:
    /// コースの一覧を読み直して出し直す
    void reloadCourses();

signals:
    /// 判定した戦型・囲いのコースが選ばれた
    void courseRequested(const QString& storageId);

private slots:
    void updateIndicator();
    void onIndicatorClicked();
    void onCourseActionTriggered(QAction* action);

private:
    void ensureDetectorBuilt();
    bool canOpenStudy() const;
    /// 表示中の手までの局面（終局の行は除く）
    QStringList shownPositions() const;
    /// 判定した戦型・囲いの表示（先手は ▲、後手は △ を付ける。両者が同じなら印を付けずに 1 つ）
    QString indicatorText() const;
    /// 判定した戦型・囲いのコース（同じコースは 1 つ。先手の戦法・囲い、後手の戦法・囲いの順）
    QList<JosekiOpeningDetector::Match> detectedCourses() const;

    Deps m_deps;
    JosekiOpeningDetector m_detector;
    bool m_detectorBuilt = false;
    JosekiOpeningDetector::Result m_lastDetection;
    QPointer<QToolButton> m_button;   ///< 持ち主はステータスバー
};

#endif // JOSEKIOPENINGPRESENTER_H
