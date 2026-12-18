//! ShogiBoardQ の P2P対局の通信プロセス `shogiboardq-peer`
//!
//! 招待の接続・NAT越え・中継・フレームの送受信だけを受け持ち、署名・鍵・ファイルを持たない
//! （実装仕様 2.1節・10.4節）。対局・UI側とは標準入出力の IPC（protocol/ipc.md）でやり取りする。

use std::process::ExitCode;
use std::time::Duration;

use sbq_peer_sandbox as sandbox;

mod addr;
mod behaviours;
mod core;
mod limits;
mod listen;
mod player;
mod service;
mod stream;
mod swarm;
mod wire;

/// OS のエラーの文。Windows では OS の文が利用者の言語に訳され、対局・UI側が診断の行を印字できる ASCII に絞ると
/// 欠けるので、番号だけにする（監査 2026-11-21 I-16）
fn os_error_text(e: &std::io::Error) -> String {
    if cfg!(windows) {
        match e.raw_os_error() {
            Some(code) => format!("os error {code}"),
            None => format!("{:?}", e.kind()),
        }
    } else {
        e.to_string()
    }
}

fn run_ipc(initial_ppid: i32, no_loopback: bool, no_netlink: bool) -> ExitCode {
    // 標準入力を読む前（外部の入力を読む前）に、スレッドを作る前の主スレッドで制限を掛ける
    let report = match sandbox::apply_with_options(Some(initial_ppid), no_loopback, no_netlink) {
        Ok(r) => r,
        Err(e) => {
            eprintln!("shogiboardq-peer: sandbox: {e}");
            return ExitCode::from(3);
        }
    };
    let Some(runtime) = runtime() else {
        return ExitCode::from(1);
    };
    let code = runtime.block_on(player::run(report));
    // stdin_task のブロッキング読み取りが開いたままでもハングせず安全にランタイムを閉じる
    runtime.shutdown_timeout(Duration::from_millis(50));
    code
}

/// 非同期の実行器（対局・UI側から使うときと協力ノードで同じ）。作れなければ理由を標準エラーに書いて None
fn runtime() -> Option<tokio::runtime::Runtime> {
    match tokio::runtime::Builder::new_multi_thread()
        .worker_threads(2)
        .enable_all()
        .build()
    {
        Ok(r) => Some(r),
        Err(e) => {
            eprintln!("shogiboardq-peer: runtime: {}", os_error_text(&e));
            None
        }
    }
}

fn main() -> ExitCode {
    // 制限を掛けた後に親が替わっていないかを確かめるため、最初に親を読む
    let initial_ppid = sandbox::initial_parent();
    let mut args: Vec<String> = std::env::args().skip(1).collect();
    // 起動した側の PID（Linux と macOS）。読んだ親と違えば、ほかのことをする前に終わる（監査 2026-11-21 I-15）
    match sandbox::take_parent_pid(&mut args) {
        Ok(Some(expected)) if expected != initial_ppid => {
            eprintln!("shogiboardq-peer: sandbox: the parent process has changed");
            return ExitCode::from(3);
        }
        Ok(_) => {}
        Err(e) => {
            eprintln!("shogiboardq-peer: sandbox: {e}");
            return ExitCode::from(3);
        }
    }
    let no_loopback = args.iter().any(|a| a == sandbox::NO_LOOPBACK_FLAG);
    args.retain(|a| a != sandbox::NO_LOOPBACK_FLAG);
    let no_netlink = args.iter().any(|a| a == sandbox::NO_NETLINK_FLAG);
    args.retain(|a| a != sandbox::NO_NETLINK_FLAG);
    match args.first().map(String::as_str) {
        None => run_ipc(initial_ppid, no_loopback, no_netlink),
        Some("--version") => {
            println!("shogiboardq-peer {}", env!("CARGO_PKG_VERSION"));
            ExitCode::SUCCESS
        }
        Some("--service") => service::run(args.get(1..).unwrap_or_default(), runtime),
        Some(other) => {
            eprintln!("shogiboardq-peer: unknown option {other}");
            ExitCode::from(1)
        }
    }
}

#[cfg(test)]
mod layer_tests {
    use std::path::Path;

    fn collect_rs_files(dir: &Path, out: &mut Vec<std::path::PathBuf>) {
        let Ok(entries) = std::fs::read_dir(dir) else {
            return;
        };
        for entry in entries.flatten() {
            let path = entry.path();
            if path.is_dir() {
                collect_rs_files(&path, out);
            } else if path.extension().is_some_and(|e| e == "rs") {
                out.push(path);
            }
        }
    }

    /// 共有層・player 層・service 層の一方向依存と ipc ⇸ game をソースレベルで保証する
    #[test]
    fn layer_dependencies_are_acyclic_and_unidirectional() {
        let src = Path::new(env!("CARGO_MANIFEST_DIR")).join("src");
        let shared_roots = [
            src.join("addr"),
            src.join("core"),
            src.join("behaviours.rs"),
            src.join("limits.rs"),
            src.join("listen.rs"),
            src.join("stream.rs"),
            src.join("swarm.rs"),
            src.join("wire.rs"),
        ];
        let mut shared_files = Vec::new();
        for p in &shared_roots {
            if p.is_dir() {
                collect_rs_files(p, &mut shared_files);
            } else {
                shared_files.push(p.clone());
            }
        }
        for file in &shared_files {
            let content = std::fs::read_to_string(file).unwrap_or_default();
            for forbidden in ["crate::player", "crate::service", "crate::runtime"] {
                assert!(
                    !content.contains(forbidden),
                    "shared module {} must not depend on {forbidden}",
                    file.display()
                );
            }
        }

        // 共有層内部の方向性（wire は完全リーフ、addr/ip は純 IpAddr 分類リーフ、limits ⇸ core/swarm/behaviours）
        let wire_content = std::fs::read_to_string(src.join("wire.rs")).unwrap_or_default();
        assert!(!wire_content.contains("crate::"), "wire.rs must not depend on other crate modules");

        let addr_ip_content = std::fs::read_to_string(src.join("addr/ip.rs")).unwrap_or_default();
        for forbidden in ["super::shape", "super::policy", "super::transport", "libp2p::"] {
            assert!(
                !addr_ip_content.contains(forbidden),
                "addr/ip.rs must remain a pure IpAddr leaf without {forbidden}"
            );
        }

        let limits_content = std::fs::read_to_string(src.join("limits.rs")).unwrap_or_default();
        for forbidden in ["crate::core", "crate::swarm", "crate::behaviours"] {
            assert!(
                !limits_content.contains(forbidden),
                "limits.rs must not depend on {forbidden}"
            );
        }

        let mut core_files = Vec::new();
        collect_rs_files(&src.join("core"), &mut core_files);
        for file in &core_files {
            let content = std::fs::read_to_string(file).unwrap_or_default();
            for forbidden in ["crate::swarm", "crate::behaviours", "crate::listen"] {
                assert!(
                    !content.contains(forbidden),
                    "core module {} must not depend on {forbidden}",
                    file.display()
                );
            }
        }

        let mut player_files = Vec::new();
        collect_rs_files(&src.join("player"), &mut player_files);
        for file in &player_files {
            let content = std::fs::read_to_string(file).unwrap_or_default();
            for forbidden in ["crate::service", "crate::runtime"] {
                assert!(
                    !content.contains(forbidden),
                    "player module {} must not depend on {forbidden}",
                    file.display()
                );
            }
        }

        let mut service_files = Vec::new();
        collect_rs_files(&src.join("service"), &mut service_files);
        for file in &service_files {
            let content = std::fs::read_to_string(file).unwrap_or_default();
            for forbidden in ["crate::player", "crate::runtime"] {
                assert!(
                    !content.contains(forbidden),
                    "service module {} must not depend on {forbidden}",
                    file.display()
                );
            }
        }

        let ipc_content = std::fs::read_to_string(src.join("player/ipc.rs")).unwrap_or_default();
        assert!(
            !ipc_content.contains("game::") && !ipc_content.contains("super::game"),
            "player/ipc.rs must not depend on player/game.rs"
        );

        let conns_content = std::fs::read_to_string(src.join("player/conns.rs")).unwrap_or_default();
        for forbidden in ["crate::swarm", "super::ipc::Out"] {
            assert!(
                !conns_content.contains(forbidden),
                "player/conns.rs must stay decoupled from {forbidden}"
            );
        }
    }
}
