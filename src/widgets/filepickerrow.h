#ifndef FILEPICKERROW_H
#define FILEPICKERROW_H

/// @file filepickerrow.h
/// @brief ファイルパス入力欄＋「参照…」＋「クリア」ボタンをまとめた再利用ウィジェット

#include <QString>
#include <QWidget>

#include <functional>

class QLineEdit;
class QPushButton;

/**
 * @brief パス入力 QLineEdit と参照・クリアボタンを 1 行に束ねる再利用ウィジェット
 *
 * 開く / 保存ダイアログの切り替え（setSaveMode）や任意の末尾ウィジェット（チェックボックス等）の追加に対応し、
 * 設定パネル側での複数ファイル行の重複コードとスロット群をなくす。
 */
class FilePickerRow : public QWidget
{
    Q_OBJECT
public:
    struct Config {
        QString dialogTitle;                  ///< 開くダイアログのタイトル
        QString saveDialogTitle;              ///< 保存ダイアログのタイトル（空なら dialogTitle）
        QString filter;                       ///< QFileDialog フィルタ
        bool saveMode = false;                ///< true: 保存ダイアログ、false: 開くダイアログ
        std::function<QString()> defaultDir;  ///< パス未入力時の初期ディレクトリ
        QString placeholder;
        QString toolTip;
        QString editObjectName;
        QString browseObjectName;
        QString clearObjectName;
        QString browseLabel;
        QString clearLabel;
    };

    explicit FilePickerRow(const Config& config, QWidget* parent = nullptr);

    QLineEdit* lineEdit() const { return m_edit; }
    QString path() const;
    void setPath(const QString& path);
    void setSaveMode(bool saveMode) { m_saveMode = saveMode; }
    void setEditable(bool editable);
    void addTrailingWidget(QWidget* widget);

signals:
    void cleared();

private slots:
    void onBrowseClicked();
    void onClearClicked();

private:
    Config m_config;
    bool m_saveMode = false;
    QLineEdit* m_edit = nullptr;
    QPushButton* m_browse = nullptr;
    QPushButton* m_clear = nullptr;
};

#endif // FILEPICKERROW_H
