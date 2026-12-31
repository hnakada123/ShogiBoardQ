/// @file p2pwindowtext.cpp
/// @brief P2P対局の画面の文の実装

#include "p2pwindowtext.h"

#include <QDateTime>
#include <QStringList>

#include "p2pschema_generated.h"

bool P2pWindowText::isInviteString(const QString& input)
{
    return input.trimmed().startsWith(QLatin1String("sbqinv"));
}

QString P2pWindowText::inviteInput(const QString& input)
{
    if (isInviteString(input)) return input.trimmed();
    QString code;
    const QString folded = input.normalized(QString::NormalizationForm_KC);
    for (const QChar c : folded) {
        const char16_t u = c.unicode();
        if ((u >= u'0' && u <= u'9') || (u >= u'A' && u <= u'Z') || (u >= u'a' && u <= u'z')) code.append(c.toUpper());
    }
    return code;
}

QString P2pWindowText::playerIdText(const QByteArray& playerKey)
{
    const QString hex = QString::fromLatin1(playerKey.toHex());
    QStringList groups;
    for (qsizetype i = 0; i < hex.size(); i += 8) groups << hex.mid(i, 8);
    return groups.join(QLatin1Char(' '));
}

QString P2pWindowText::shortPlayerId(const QByteArray& playerKey)
{
    return QString::fromLatin1(playerKey.toHex().left(12)) + QStringLiteral("…");
}

QString P2pWindowText::timeControlText(const P2p::TimeControlTerms& terms)
{
    const qint64 mainSeconds = static_cast<qint64>(terms.mainMs / 1000);
    const qint64 byoyomiSeconds = static_cast<qint64>(terms.byoyomiMs / 1000);
    QString main;
    if (mainSeconds % 60 == 0) main = tr("%1分").arg(mainSeconds / 60);
    else main = tr("%1秒").arg(mainSeconds);
    if (byoyomiSeconds == 0) return main;
    if (mainSeconds == 0) return tr("秒読み%1秒").arg(byoyomiSeconds);
    return tr("%1＋秒読み%2秒").arg(main).arg(byoyomiSeconds);
}

QString P2pWindowText::playerKindText(P2p::PlayerKind kind)
{
    return kind == P2p::PlayerKind::Engine ? tr("エンジン") : tr("人間");
}

QString P2pWindowText::playerKindsText(const P2p::RulesTerms& rules)
{
    return tr("先手: %1、後手: %2").arg(playerKindText(rules.black), playerKindText(rules.white));
}

QString P2pWindowText::rulesText(const P2p::RulesTerms& rules)
{
    // だれが指すか（人間・エンジン）は、双方が確定する条件に入る。アプリは、対局中に検討・定跡の表示を出さない
    const QString players = rules.isHumanOnly()
        ? tr("人間どうしの対局で、検討・定跡の表示は使えません。")
        : tr("エンジンが指す対局です（%1）。検討・定跡の表示は使えません。").arg(playerKindsText(rules));
    return tr("ルール: 平手。%1入玉宣言はありません（双方の合意で引き分けにできます）。"
              "千日手は引き分け、連続王手の千日手は王手をかけた側の負け、512手で引き分けです。待ったはありません。")
        .arg(players);
}

QString P2pWindowText::recordContentsText()
{
    return tr("対局記録（証跡）には、双方のプレイヤーID・条件（人間が指すかエンジンが指すかを含みます）・対局を始めた"
              "おおよその日時・全手順と自己申告の消費時間・双方がプレイヤー鍵で確定した結果が残り、双方の手元に保存されます。"
              "表示名・エンジンの名前・IPアドレス・手元で付けた名前は残りません。アプリから公開・送信はしません。");
}

QString P2pWindowText::causeText(P2p::Cause cause)
{
    switch (cause) {
    case P2p::Cause::Resign: return tr("投了");
    case P2p::Cause::Checkmate: return tr("詰み");
    case P2p::Cause::Timeout: return tr("時間切れ");
    case P2p::Cause::Repetition: return tr("千日手");
    case P2p::Cause::PerpetualCheck: return tr("連続王手の千日手");
    case P2p::Cause::AgreedDraw: return tr("合意による引き分け");
    case P2p::Cause::MaxPly: return tr("512手到達");
    case P2p::Cause::AgreedAbort: return tr("合意による中断");
    }
    return QString();
}

QString P2pWindowText::outcomeText(P2p::Outcome outcome, P2p::Cause cause)
{
    QString result;
    switch (outcome) {
    case P2p::Outcome::BlackWins: result = tr("先手の勝ち"); break;
    case P2p::Outcome::WhiteWins: result = tr("後手の勝ち"); break;
    case P2p::Outcome::Draw: result = tr("引き分け"); break;
    case P2p::Outcome::Aborted: result = tr("中断"); break;
    }
    return tr("%1（%2）").arg(result, causeText(cause));
}

QString P2pWindowText::myOutcomeText(P2p::Outcome outcome, P2p::Cause cause, bool iAmBlack)
{
    QString result;
    switch (outcome) {
    case P2p::Outcome::BlackWins: result = iAmBlack ? tr("勝ち") : tr("負け"); break;
    case P2p::Outcome::WhiteWins: result = iAmBlack ? tr("負け") : tr("勝ち"); break;
    case P2p::Outcome::Draw: result = tr("引き分け"); break;
    case P2p::Outcome::Aborted: result = tr("中断"); break;
    }
    return tr("%1（%2）").arg(result, causeText(cause));
}

QString P2pWindowText::errorText(P2p::ErrorCode code)
{
    switch (code) {
    case P2p::ErrorCode::UnsupportedVersion: return tr("相手のアプリの版に対応していません。");
    case P2p::ErrorCode::WrongNetwork: return tr("相手は別のネットワークに参加しています。");
    case P2p::ErrorCode::Busy: return tr("相手は今、ほかの相手と交渉中か対局中です。");
    case P2p::ErrorCode::Expired: return tr("期限を過ぎました。");
    case P2p::ErrorCode::ConditionMismatch: return tr("条件・先後の希望・表示名が合いませんでした。");
    case P2p::ErrorCode::InvalidSignature: return tr("相手が名乗ったIDの持ち主であることを確かめられませんでした。");
    case P2p::ErrorCode::InvalidMove: return tr("合法でない手を受け取りました。");
    case P2p::ErrorCode::StateConflict: return tr("双方の局面が食い違いました。");
    case P2p::ErrorCode::ClockMismatch: return tr("相手の申告した消費時間が、こちらで測った時間と許容差を超えて食い違いました。");
    case P2p::ErrorCode::LimitExceeded: return tr("メッセージの数が上限を超えました。");
    case P2p::ErrorCode::StorageError: return tr("対局の記録を保存できませんでした。");
    case P2p::ErrorCode::Cancelled: return tr("取りやめました。");
    case P2p::ErrorCode::DisconnectLimit: return tr("1局の切断時間の合計が上限を超えました。");
    case P2p::ErrorCode::GameTimeLimit: return tr("1局の時間の上限に達しました。");
    case P2p::ErrorCode::ClockDiscontinuity: return tr("スリープや時計の変更で、計時の連続性を確かめられなくなりました。");
    }
    return QString();
}

QString P2pWindowText::settlementText(P2p::Settlement ending, std::optional<P2p::ErrorCode> error)
{
    switch (ending) {
    case P2p::Settlement::MutuallySigned: return tr("結果が一致し、双方で確定しました。");
    case P2p::Settlement::SignatureMissing: return tr("結果は一致しましたが、相手の確定が届きませんでした（相手の確定なしの記録）。");
    case P2p::Settlement::Aborted:
        return tr("対局は中断されました（結果未確定）。") + (error ? errorText(*error) : QString());
    case P2p::Settlement::Error:
        return tr("対局を続けられませんでした（結果未確定）。") + (error ? errorText(*error) : QString());
    case P2p::Settlement::Disconnected: return tr("回線を復旧できませんでした（通信中断・結果未確定）。");
    // アプリの終了での中断は、再起動の後にジャーナルから直した記録だけ（通知には出ない）
    case P2p::Settlement::Interrupted:
    case P2p::Settlement::None: break;
    }
    return QString();
}

QString P2pWindowText::settlementLabel(P2p::Settlement settlement)
{
    switch (settlement) {
    case P2p::Settlement::MutuallySigned: return tr("双方で確定");
    case P2p::Settlement::SignatureMissing: return tr("相手の確定なし");
    case P2p::Settlement::Aborted: return tr("中断（結果未確定）");
    case P2p::Settlement::Error: return tr("エラー（結果未確定）");
    case P2p::Settlement::Disconnected: return tr("通信中断（結果未確定）");
    case P2p::Settlement::Interrupted: return tr("アプリの終了で中断（結果未確定）");
    case P2p::Settlement::None: break;
    }
    return QString();
}

QString P2pWindowText::categoryText(P2p::EvidenceReport::Category category)
{
    switch (category) {
    case P2p::EvidenceReport::Category::MutuallySigned: return tr("双方で確定");
    case P2p::EvidenceReport::Category::DeterminedByRecord: return tr("棋譜から決まる結果");
    case P2p::EvidenceReport::Category::Unconfirmed: return tr("結果未確定");
    }
    return QString();
}

QString P2pWindowText::startFailureText(P2pLobbyService::StartFailure failure)
{
    switch (failure) {
    case P2pLobbyService::StartFailure::None: break;
    case P2pLobbyService::StartFailure::Locked: return tr("ほかの ShogiBoardQ が P2P対局を使っています。");
    case P2pLobbyService::StartFailure::NetworkNotAllowed: return tr("このビルドはそのネットワークに参加できません。");
    case P2pLobbyService::StartFailure::BuildExpired:
        return tr("このビルドは使用期限を過ぎたので、「インターネット」のネットワークに参加できません。新しい版に更新してください。"
                  "保存した記録の確認と、「ローカル」のネットワークは使えます。");
    case P2pLobbyService::StartFailure::NoIdentity: return tr("プレイヤー鍵を読み込んでいません。");
    case P2pLobbyService::StartFailure::AutomationEnabled:
        return tr("自動化 API を有効にして起動したときは、P2P対局を使えません。");
    case P2pLobbyService::StartFailure::Busy:
        return tr("対局・検討などの最中は接続できません。終えてから接続してください。");
    }
    return QString();
}

QString P2pWindowText::peerFailureText(PeerProcess::Failure failure, const QString& detail)
{
    switch (failure) {
    case PeerProcess::Failure::None: break;
    case PeerProcess::Failure::NotFound: return tr("通信プロセス（shogiboardq-peer）が見つかりません。");
    case PeerProcess::Failure::UnsupportedOs:
        return tr("この OS では、通信プロセスの権限を制限できないので、P2P対局を使えません。");
    case PeerProcess::Failure::SandboxFailed: {
        const QString text = tr("通信プロセスの権限を制限できなかったので、P2P対局を使えません。制限なしでは続けません。");
        return detail.isEmpty() ? text : text + QLatin1Char('\n') + detail;
    }
    case PeerProcess::Failure::HelloMismatch:
    case PeerProcess::Failure::ProtocolViolation:
        return tr("通信プロセスとのやり取りに異常があったので、通信プロセスを止めました。");
    case PeerProcess::Failure::Crashed:
        return tr("通信プロセスが異常終了しました。招待・交渉は取り消し、対局中なら中断（結果未確定）になります。");
    }
    return QString();
}

QString P2pWindowText::inviteRejectionText(PeerIpc::InviteRejection rejection, bool code)
{
    if (code) {
        switch (rejection) {
        case PeerIpc::InviteRejection::WrongNetwork:
            // 同じ LAN の合言葉（相手の LAN の中の接続先が入っている）を、「インターネット」で入力した
            return tr("この合言葉は、同じLANの相手の招待のものです。「同じPC・同じLAN」で接続しているときに使えます。");
        case PeerIpc::InviteRejection::Own: return tr("自分が作った合言葉です。");
        case PeerIpc::InviteRejection::Expired:
        case PeerIpc::InviteRejection::NotFound:
            // 協力ノードを使う合言葉: 協力ノードは、期限が過ぎた・1回引き取られた招待を消すので、理由を見分けられない
            return tr("この合言葉の招待が見つかりません。合言葉が違うか、期限（10分）が過ぎたか、もう使われています。"
                      "相手に新しい招待を作ってもらってください。");
        case PeerIpc::InviteRejection::NoNode:
            return tr("この合言葉の招待は、協力ノードから受け取ります。招待した人と同じ協力ノード（合言葉に対応したもの）を"
                      "「接続」タブで登録して、接続し直してください。");
        case PeerIpc::InviteRejection::Unreadable: return tr("合言葉を読めません。入力した文字を確かめてください。");
        }
        return QString();
    }
    switch (rejection) {
    case PeerIpc::InviteRejection::Expired: return tr("招待文字列の期限が過ぎています。");
    case PeerIpc::InviteRejection::WrongNetwork: return tr("別のネットワークの招待文字列です。");
    case PeerIpc::InviteRejection::Own: return tr("自分が作った招待文字列です。");
    // 協力ノードへの問い合わせは合言葉だけなので、招待文字列では起きない
    case PeerIpc::InviteRejection::NotFound:
    case PeerIpc::InviteRejection::NoNode:
    case PeerIpc::InviteRejection::Unreadable: return tr("招待文字列を読めません。");
    }
    return QString();
}

QString P2pWindowText::connectFailureText(const P2pLobbyService::ConnectFailure& failure, bool localNetwork)
{
    using Attempt = P2pLobbyService::ConnectAttempt;
    using Stage = P2pLobbyService::ConnectFailure::Stage;
    if (failure.attempt == Attempt::Friend) {
        switch (failure.stage) {
        case Stage::Rejected:
            // 在席の知らせは通信プロセスが作って読む。読めない・期限が過ぎたものは、調べ直すまで使えない
            return tr("相手の在席の知らせを使えませんでした（期限が過ぎています）。少し待ってから、もう一度お試しください。");
        case Stage::NotOpened:
            if (failure.reason == PeerIpc::CloseReason::NoRelayRoute) {
                return tr("相手の在席の知らせに、あなたの協力ノードの中継を通る接続先がありません。「協力ノードの中継だけを使う」設定では、"
                          "相手と同じ協力ノードを「接続」タブで登録する必要があります。");
            }
            return tr("相手に接続できませんでした。相手が接続を終えたか、回線の状態が変わっています。");
        case Stage::Refused:
            // 友だちは、対局中・交渉中の間と、在席の知らせを取り消した後は、申し込みを何も返さずに閉じる
            return tr("相手は、今は申し込みを受けられません。対局中か、在席の知らせが古くなっています。"
                      "少し待ってから、もう一度お試しください。");
        case Stage::Cancelled:
            break;
        }
        return QString();
    }
    const bool code = failure.attempt != Attempt::InviteString;
    switch (failure.stage) {
    case Stage::Rejected: return inviteRejectionText(failure.rejection, code);
    case Stage::Refused:
        // 招待した側は、招待のトークンが合わない接続を何も返さずに閉じる。合言葉は、形が正しければ中身の違いを
        // こちらでは見分けられない（期限も入っていない）ので、考えられる理由を並べる
        return code ? tr("相手につながりましたが、合言葉が受け付けられませんでした。合言葉が違うか、期限（10分）が過ぎたか、"
                         "もう使われています。相手に新しい招待を作ってもらってください。")
                    : tr("相手につながりましたが、招待文字列が受け付けられませんでした。もう使われたか、取り消されています。"
                         "相手に新しい招待を作ってもらってください。");
    case Stage::Cancelled: return QString();
    case Stage::NotOpened: break;
    }
    if (failure.reason == PeerIpc::CloseReason::NoRelayRoute) {
        return tr("この招待文字列には、あなたの協力ノードの中継を通る接続先がありません。「協力ノードの中継だけを使う」設定では、"
                  "相手と同じ協力ノードを「接続」タブで登録する必要があります。");
    }
    QString text = failure.reason == PeerIpc::CloseReason::Timeout ? tr("相手に接続できませんでした（時間切れ）。")
                                                                   : tr("相手に接続できませんでした。");
    if (failure.attempt == Attempt::LanCode) {
        // 同じ LAN の合言葉には接続先が入っている。1文字違うと別の PC を指すことがある
        text += QLatin1Char('\n') + tr("合言葉が正しいか、招待した側のアプリが接続したままかを確かめてください。");
    }
    if (localNetwork) {
        // 同じ LAN の別の PC: 招待した側の PC が、外から届く接続を止めていることが多い
        text += QLatin1Char('\n')
                + tr("同じLANの別のPCとつなぐときは、招待した側のPCのファイアウォールで、TCP と UDP の %1 番ポートへの接続が"
                     "許可されているか確かめてください。招待する側を入れ替えると、つながることがあります。")
                      .arg(P2p::Schema::Network::kLanPort);
    }
    return text;
}

QString P2pWindowText::unusableInviteText(PeerIpc::InviteKind kind, bool relayOnly)
{
    if (!relayOnly) {
        return tr("この招待には、今の設定でつなげる接続先がありません。招待した相手に、ウィンドウの上の「招待の経路」を"
                  "確かめてもらってください。");
    }
    // 中継だけでは、協力ノード以外へ直接つながない（通信プロセスが「使える候補」から外す）
    if (kind == PeerIpc::InviteKind::LanCode) {
        return tr("この合言葉は、同じLANの相手と直接つなぐ招待のものです。「協力ノードの中継だけを使う」ではつなげません。"
                  "「接続」タブで「直接つなぐ」に切り替えるか、相手に協力ノードの中継を通る招待を作ってもらってください。");
    }
    return tr("この招待には、あなたの協力ノードの中継を通る接続先がありません。「協力ノードの中継だけを使う」では、"
              "相手と同じ協力ノードを「接続」タブで登録する必要があります。");
}

QString P2pWindowText::dateTimeText(quint64 seconds)
{
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(seconds)).toString(QStringLiteral("yyyy/MM/dd HH:mm:ss"));
}

QString P2pWindowText::engineNoticeText(P2pGameCoordinator::EngineNoticeKind kind, const QString& detail)
{
    using Kind = P2pGameCoordinator::EngineNoticeKind;
    switch (kind) {
    case Kind::StartFailed:
        return detail.isEmpty()
            ? tr("エンジンを使えないので、対局の開始を取りやめました。")
            : tr("エンジンを使えないので、対局の開始を取りやめました。") + QLatin1Char('\n') + detail;
    case Kind::TurnTimedOut:
        return tr("エンジンが持ち時間の間に指し手を返しませんでした。");
    case Kind::StoppedInGame:
        return detail.isEmpty()
            ? tr("エンジンが止まったので、対局を中断しました（結果未確定）。")
            : tr("エンジンが止まったので、対局を中断しました（結果未確定）。") + QLatin1Char('\n') + detail;
    case Kind::IllegalMove:
        return tr("エンジンが指せない手（%1）を返したので、投了しました。").arg(detail);
    case Kind::DeclaredWin:
        return tr("エンジンが入玉宣言勝ちを選びましたが、P2P対局は入玉宣言を扱いません。相手に引き分けを申し出ました。"
                  "相手が断ったときは、投了するか、対局をやめてください。");
    }
    return QString();
}
