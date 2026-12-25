#ifndef MENUBUTTONWIDGET_H
#define MENUBUTTONWIDGET_H

/// @file menubuttonwidget.h
/// @brief メニューボタンウィジェットクラスの定義


#include <QWidget>
#include <QAction>
#include <QPointer>

#include "menubuttonface.h"

class MenuFavoriteDrag;
class QPushButton;

/**
 * @brief メニューウィンドウ用のボタンウィジェット
 *
 * アクションのアイコンとテキストを表示するボタン。
 * カスタマイズモード時には追加/削除ボタンを表示し、
 * ドラッグ&ドロップによる並べ替えに対応する。
 * 見た目（アイコン・文字・大きさ）は MenuButtonFace、ドラッグの開始と中身は MenuFavoriteDrag が持つ。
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
    int naturalHeight() const { return m_face.naturalHeight(); }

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
    void startDrag();

private:
    void applyActionState();
    void updateButtonState();
    void updateGeometryForText();

    QPointer<QAction> m_action;
    QPushButton* m_mainButton = nullptr;
    MenuButtonFace m_face;                  ///< m_mainButton の中身（m_mainButton の後に作る）
    MenuFavoriteDrag* m_drag = nullptr;     ///< 子オブジェクト
    QPushButton* m_addButton = nullptr;
    QPushButton* m_removeButton = nullptr;

    bool m_customizeMode = false;
    bool m_isFavoriteTab = false;
    bool m_isInFavorites = false;
    bool m_actionDirty = false;   ///< 隠れている間に QAction が変わった（表示のときに反映する）
};

#endif // MENUBUTTONWIDGET_H
