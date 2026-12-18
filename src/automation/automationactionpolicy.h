#ifndef AUTOMATIONACTIONPOLICY_H
#define AUTOMATIONACTIONPOLICY_H

/// @file automationactionpolicy.h
/// @brief 自動化 API から実行してよい QAction の許可判定

class QAction;

/**
 * @brief `action.trigger` / メニュー操作の許可判定
 *
 * 個々の QAction への許可タグは作成元（MainWindowActionPolicy::apply 等）が
 * AutomationMeta::setActionAccess() で宣言し、未タグの QAction は既定で拒否される。
 */
namespace AutomationActionPolicy {

/// 自動化 API から指定 QAction を実行してよいか（nullptr や未タグは false）
bool isAllowed(const QAction* action);

/// 自動化 API から P2P対局を操作してよいか。ガイドの画像を撮るためのビルド（CMake の
/// ENABLE_P2P_DOCS_AUTOMATION）で、しかも撮影の環境だと環境変数 SHOGIBOARDQ_P2P_DOCS_LAB=1 で明示して起動した
/// ときだけ true。ふだんのビルドでは、ローカルのソケットから招待・対局・確定を始めさせないため false
/// （docs/dev/p2p-game-spec.md 11章）。撮影用のビルドを誤って配っても、ふだんの起動では動かせない（監査 2026-11-13 I-e）
bool allowsP2pPlay();

/// 撮影の環境だと明示する環境変数（値は "1"）
inline constexpr char kP2pDocsLabVariable[] = "SHOGIBOARDQ_P2P_DOCS_LAB";

} // namespace AutomationActionPolicy

#endif // AUTOMATIONACTIONPOLICY_H
