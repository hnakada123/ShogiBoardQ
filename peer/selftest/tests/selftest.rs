//! テスト専用サンドボックス自己試験バイナリの結合試験

#![cfg(any(target_os = "linux", target_os = "macos"))]
#![allow(
    clippy::unwrap_used,
    clippy::expect_used,
    clippy::panic,
    clippy::indexing_slicing,
    clippy::arithmetic_side_effects
)]

use std::process::Command;

use serde_json::Value;

const BIN: &str = env!("CARGO_BIN_EXE_shogiboardq-peer-selftest");

#[test]
fn parent_pid_must_match() {
    let own = std::process::id().to_string();
    let wrong = (std::process::id() + 1).to_string();
    for (pid, code) in [(wrong.as_str(), Some(3)), ("abc", Some(3))] {
        let output = Command::new(BIN)
            .args(["--parent-pid", pid])
            .env_clear()
            .output()
            .unwrap();
        assert_eq!(output.status.code(), code, "{pid}");
        assert!(output.stdout.is_empty(), "{pid}");
        let line = String::from_utf8_lossy(&output.stderr);
        assert!(line.starts_with("shogiboardq-peer-selftest: sandbox: "), "{line}");
    }
    let output = Command::new(BIN)
        .args(["--parent-pid", own.as_str()])
        .env_clear()
        .output()
        .unwrap();
    assert_eq!(output.status.code(), Some(0));
    let v: Value = serde_json::from_slice(&output.stdout).expect("json");
    assert_eq!(v["applied"], true);
}

#[test]
fn sandbox_self_test_denies_forbidden_operations() {
    let output = Command::new(BIN).env_clear().output().unwrap();
    assert_eq!(output.status.code(), Some(0));
    let v: Value = serde_json::from_slice(&output.stdout).expect("json");
    assert_eq!(v["applied"], true);
    #[cfg(target_os = "linux")]
    let denied = [
        "read_file",
        "write_file",
        "exec",
        "fork",
        "unix_socket",
        "unix_connect_abstract",
        "signal_parent",
        "stat_at_empty_path",
        "open_o_path",
    ];
    #[cfg(target_os = "macos")]
    let denied = [
        "read_file",
        "write_file",
        "exec",
        "fork",
        "signal_parent",
        "sysctl_procargs_parent",
        "sysctl_proc_all",
        "sysctl_hostname",
        "proc_list_pids",
        "proc_pidpath_parent",
    ];
    for name in denied {
        assert_eq!(v["results"][name], "denied", "{name}: {v}");
    }
    #[cfg(target_os = "macos")]
    assert_eq!(v["results"]["main_bundle"], "allowed", "{v}");
}

#[cfg(target_os = "linux")]
#[test]
fn no_netlink_flag_denies_netlink_route() {
    let output = Command::new(BIN)
        .arg("--no-netlink")
        .env_clear()
        .output()
        .unwrap();
    assert_eq!(output.status.code(), Some(0));
    let v: Value = serde_json::from_slice(&output.stdout).expect("json");
    assert_eq!(v["applied"], true);
    assert_eq!(v["results"]["netlink_route"], "denied", "{v}");
}
