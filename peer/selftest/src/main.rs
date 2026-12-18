//! テスト専用の権限の制限プローブ実行ファイル `shogiboardq-peer-selftest`
//!
//! 本番バイナリ `shogiboardq-peer` と同一の `sbq-peer-sandbox` 制限を掛けた後に、禁止操作が
//! 拒否されるかを検証して JSON を標準出力に返す。本番配布物には含めない。

use std::process::ExitCode;

use sbq_peer_sandbox::{self as sandbox, SandboxReport, NO_LOOPBACK_FLAG, NO_NETLINK_FLAG};
use serde_json::{json, Value};

#[cfg(target_os = "linux")]
mod linux;
#[cfg(target_os = "macos")]
mod macos;
#[cfg(windows)]
mod windows;

fn run_probe(report: &SandboxReport, targets: &[String]) -> Value {
    #[cfg(target_os = "linux")]
    {
        let _ = targets;
        json!({
            "applied": report.applied,
            "mechanisms": report.mechanisms,
            "landlockAbi": report.landlock_abi,
            "results": linux::run(),
        })
    }
    #[cfg(windows)]
    {
        json!({
            "applied": report.applied,
            "mechanisms": report.mechanisms,
            "results": windows::run(targets),
        })
    }
    #[cfg(target_os = "macos")]
    {
        json!({
            "applied": report.applied,
            "mechanisms": report.mechanisms,
            "results": macos::run(targets),
        })
    }
    #[cfg(not(any(target_os = "linux", windows, target_os = "macos")))]
    {
        let _ = targets;
        json!({ "applied": report.applied, "results": {} })
    }
}

fn main() -> ExitCode {
    let initial_ppid = sandbox::initial_parent();
    let mut args: Vec<String> = std::env::args().skip(1).collect();
    match sandbox::take_parent_pid(&mut args) {
        Ok(Some(expected)) if expected != initial_ppid => {
            eprintln!("shogiboardq-peer-selftest: sandbox: the parent process has changed");
            return ExitCode::from(3);
        }
        Ok(_) => {}
        Err(e) => {
            eprintln!("shogiboardq-peer-selftest: sandbox: {e}");
            return ExitCode::from(3);
        }
    }
    let no_loopback = args.iter().any(|a| a == NO_LOOPBACK_FLAG);
    args.retain(|a| a != NO_LOOPBACK_FLAG);
    let no_netlink = args.iter().any(|a| a == NO_NETLINK_FLAG);
    args.retain(|a| a != NO_NETLINK_FLAG);
    // 互換のため先頭の --sandbox-self-test が付いていても受け付ける
    if args.first().map(String::as_str) == Some("--sandbox-self-test") {
        args.remove(0);
    }
    match sandbox::apply_with_options(Some(initial_ppid), no_loopback, no_netlink) {
        Ok(report) => {
            println!("{}", run_probe(&report, &args));
            ExitCode::SUCCESS
        }
        Err(e) => {
            println!("{}", json!({ "applied": false, "error": e }));
            ExitCode::from(3)
        }
    }
}
