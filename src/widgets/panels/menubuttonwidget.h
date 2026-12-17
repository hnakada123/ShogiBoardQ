#ifndef MENUBUTTONWIDGET_H
#define MENUBUTTONWIDGET_H

/// @file menubuttonwidget.h
/// @brief メニューボタンウィジェットクラスの定義


#include <QWidget>
#include <QAction>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QDrag>
#include <QPointer>

/**
 * @brief メニューウィンドウ用のボタンウィジェット
 *
 * アクションのアイコンとテキストを表示するボタン。
 * カスタマイズモード時には追加/削除ボタンを表示し、
 * ドラッグ&ドロップによる並べ替えに対応する。
 */
class MenuButtonWidget : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief コンストラクタ
     * @param action 関連付けるQAction
     * @param parent 親ウィジェット
     */
    explicit MenuButtonWidget(QAction* action, QWidget* parent = nullptr);
    MenuButtonWidget(QAction* action, int buttonSize, int fontSize, int iconSize, QWidget* parent = nullptr);

    /**
     * @brief 関連付けられているアクションを取得
     * @return QActionへのポインタ
     */
    QAction* action() const { return m_action; }

    /**
     * @brief アクションのobjectNameを取得
     * @return objectName文字列
     */
    QString actionName() const;

    /**
     * @brief カスタマイズモードを設定
     * @param enabled カスタマイズモードを有効にするかどうか
     * @param isFavoriteTab お気に入りタブかどうか
     * @param isInFavorites このアクションがお気に入りに登録済みかどうか
     */
    void setCustomizeMode(bool enabled, bool isFavoriteTab, bool isInFavorites);

    /**
     * @brief ボタンサイズを取得
     * @return 推奨サイズ
     */
    QSize sizeHint() const override;

    /**
     * @brief サイズ設定を更新
     * @param buttonSize ボタンサイズ（幅の基準値）
     * @param fontSize フォントサイズ
     * @param iconSize アイコンサイズ
     */
    void updateSizes(int buttonSize, int fontSize, int iconSize);

    /// 文字を全文収めるのに必要な高さ（行の高さを揃える前の値）
    int naturalHeight() const { return m_naturalHeight; }

    /// 同じタブのボタンと高さを揃える（文字の行数が違っても、ボタンの下端とアイコンの位置を揃える）
    void setRowHeight(int height);

signals:
    /**
     * @brief アクションがトリガーされたときのシグナル
     * @param action トリガーされたアクション
     */
    void actionTriggered(QAction* action);

    /**
     * @brief お気に入りに追加要求シグナル
     * @param actionName アクションのobjectName
     */
    void addToFavorites(const QString& actionName);

    /**
     * @brief お気に入りから削除要求シグナル
     * @param actionName アクションのobjectName
     */
    void removeFromFavorites(const QString& actionName);

    /**
     * @brief ドロップ受け入れシグナル
     * @param sourceActionName ドラッグ元のアクション名
     * @param targetActionName ドロップ先のアクション名
     */
    void dropReceived(const QString& sourceActionName, const QString& targetActionName);

protected:
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void onMainButtonClicked();
    void onAddButtonClicked();
    void onRemoveButtonClicked();
    void onActionChanged();

private:
    void setupUi();
    void applyActionState();
    void updateButtonState();
    void updateGeometryForText();
    void startDrag();

    QPointer<QAction> m_action;
    QPushButton* m_mainButton = nullptr;
    QPushButton* m_addButton = nullptr;
    QPushButton* m_removeButton = nullptr;
    QLabel* m_iconLabel = nullptr;
    QLabel* m_textLabel = nullptr;
    QLabel* m_checkedLabel = nullptr;
    QVBoxLayout* m_mainLayout = nullptr;

    bool m_customizeMode = false;
    bool m_isFavoriteTab = false;
    bool m_isInFavorites = false;
    bool m_actionDirty = false;
    bool m_initialized = false;
    QPoint m_dragStartPosition;
    bool m_dragPending = false;

    // 冗長なアイコン再ラスタライズ・文字計測を避けるキャッシュ
    qint64 m_lastIconCacheKey = 0;
    int m_lastRenderedIconSize = -1;
    QIcon::Mode m_lastIconMode = QIcon::Normal;
    bool m_hasRenderedIcon = false;
    QString m_lastGeometryText;
    int m_lastGeometryButtonSize = -1;
    int m_lastGeometryFontSize = -1;
    int m_lastGeometryIconSize = -1;
    int m_lastGeometryRowHeight = -1;

    // サイズ設定（動的に変更可能）
    int m_buttonWidth = 104;
    int m_buttonHeight = 96;
    int m_naturalHeight = 96;
    int m_rowHeight = 0;
    int m_buttonSize = 104;
    int m_iconSize = 24;
    int m_fontSize = 12;
};

#endif // MENUBUTTONWIDGET_H
