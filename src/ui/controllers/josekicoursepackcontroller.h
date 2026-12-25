#ifndef JOSEKICOURSEPACKCONTROLLER_H
#define JOSEKICOURSEPACKCONTROLLER_H

/// @file josekicoursepackcontroller.h
/// @brief 定跡学習の「コース管理」（コースの取り込み・書き出し・削除・フォルダを開く）

#include <QObject>
#include <QString>

class JosekiCourseDialog;

/**
 * @brief コース一覧の「コース管理」の操作を受け、フォルダを尋ねて教材のファイルを動かし、結果を知らせる
 *
 * ファイルの検査と書き込みは JosekiCoursePackStorage。変えた後の一覧の読み直しは dialog に頼む。
 */
class JosekiCoursePackController : public QObject
{
    Q_OBJECT

public:
    /// dialog は所有しない（このコントローラより長く生きること）
    explicit JosekiCoursePackController(JosekiCourseDialog* dialog, QObject* parent = nullptr);

    /// フォルダ sourceDir のコースを取り込み、一覧で選ぶ
    void importFrom(const QString& sourceDir);
    /// コースを destParentDir の下に書き出す
    void exportTo(const QString& storageId, const QString& destParentDir);
    /// 利用者が足したコースと、その学習履歴を消す（確認は済んでいるものとする）
    void remove(const QString& storageId);

private slots:
    void onImportRequested();
    void onExportRequested(const QString& storageId);
    void onDeleteRequested(const QString& storageId);
    void onOpenFolderRequested();

private:
    QString courseTitle(const QString& storageId) const;

    JosekiCourseDialog* m_dialog = nullptr;
};

#endif // JOSEKICOURSEPACKCONTROLLER_H
