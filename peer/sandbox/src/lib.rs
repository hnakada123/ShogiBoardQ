//! 権限の制限（protocol/ipc.md 6章、実装仕様 10.4節）
//!
//! Linux: 標準入力を読む前（外部の入力を読む前）に、スレッドを作る前の主スレッドで掛ける
//! （seccomp と Landlock は掛けたスレッドとその後に作るスレッドに効く）。
//!
//! Windows: 制限は起動する側（対局・UI側）がプロセスを作るときに掛ける（AppContainer・ジョブ・子プロセスの禁止）。
//! 通信プロセスは、標準入力を読む前に、それらが掛かっていることを確かめる。掛かっていなければ動かない。
//!
//! macOS: Linux と同じく、標準入力を読む前に通信プロセスが自分で掛ける（サンドボックス Seatbelt。プロセス全体に効く）。

#[cfg(target_os = "linux")]
mod linux;
#[cfg(target_os = "macos")]
mod macos;
#[cfg(windows)]
mod windows;

pub const NO_LOOPBACK_FLAG: &str = "--no-loopback";
pub const NO_NETLINK_FLAG: &str = "--no-netlink";
pub const PARENT_PID_FLAG: &str = "--parent-pid";

/// 掛けた制限
#[derive(Clone, Debug)]
pub struct SandboxReport {
    /// 必須のものをすべて掛けた
    pub applied: bool,
    pub os: &'static str,
    pub mechanisms: Vec<&'static str>,
    pub landlock_abi: i32,
}

/// 起動した側の PID（`--parent-pid <pid>`）を引数から取り除いて読む（引数のどこに置いてもよい）。無ければ None。
/// 値が無い・10進の正の整数でない・2回ある、Linux と macOS 以外の OS では理由を返す
pub fn take_parent_pid(args: &mut Vec<String>) -> Result<Option<i32>, String> {
    let Some(at) = args.iter().position(|a| a == PARENT_PID_FLAG) else {
        return Ok(None);
    };
    if !cfg!(any(target_os = "linux", target_os = "macos")) {
        return Err(format!("{PARENT_PID_FLAG} is not supported on this operating system"));
    }
    args.remove(at);
    if at >= args.len() {
        return Err(format!("{PARENT_PID_FLAG} needs a value"));
    }
    let value = args.remove(at);
    if args.iter().any(|a| a == PARENT_PID_FLAG) {
        return Err(format!("{PARENT_PID_FLAG} is given twice"));
    }
    let valid = !value.is_empty() && value.bytes().all(|b| b.is_ascii_digit()) && !value.starts_with('0');
    match value.parse::<i32>() {
        Ok(pid) if valid && pid > 0 => Ok(Some(pid)),
        _ => Err(format!("{PARENT_PID_FLAG} is not a process id")),
    }
}

/// 親の PID（起動の直後に読む。制限を掛けた後に親が替わっていないかを確かめる）
pub fn initial_parent() -> i32 {
    #[cfg(unix)]
    {
        nix_parent()
    }
    #[cfg(not(unix))]
    {
        0
    }
}

#[cfg(any(target_os = "linux", target_os = "macos"))]
fn nix_parent() -> i32 {
    nix::unistd::getppid().as_raw()
}

#[cfg(all(unix, not(any(target_os = "linux", target_os = "macos"))))]
fn nix_parent() -> i32 {
    0
}

/// 制限を掛ける（Linux と macOS。Windows では、起動する側が掛けた制限を確かめる）。掛けられなければ理由。initial_ppid を渡すと、
/// 親の終了で終わるようにする（協力ノードは渡さない）。no_loopback は、loopback への発信を OS の側でも止める
/// （`--no-loopback`。macOS だけ。OS の側で止められない Linux と、起動する側が決める Windows では受け付けない）
pub fn apply(initial_ppid: Option<i32>, no_loopback: bool) -> Result<SandboxReport, String> {
    apply_with_options(initial_ppid, no_loopback, false)
}

/// 制限を掛ける（Linux 向け `--no-netlink` オプション付き。`relay_only` 等で NETLINK_ROUTE 不要時に指定）
pub fn apply_with_options(
    initial_ppid: Option<i32>,
    no_loopback: bool,
    no_netlink: bool,
) -> Result<SandboxReport, String> {
    #[cfg(target_os = "macos")]
    {
        if no_netlink {
            return Err("--no-netlink is not supported on this operating system".to_owned());
        }
        macos::apply(initial_ppid, no_loopback)
    }
    #[cfg(not(target_os = "macos"))]
    {
        if no_loopback {
            return Err("--no-loopback is not supported on this operating system".to_owned());
        }
        apply_without_loopback_option(initial_ppid, no_netlink)
    }
}

#[cfg(not(target_os = "macos"))]
fn apply_without_loopback_option(initial_ppid: Option<i32>, no_netlink: bool) -> Result<SandboxReport, String> {
    #[cfg(target_os = "linux")]
    {
        linux::apply(initial_ppid, !no_netlink)
    }
    #[cfg(windows)]
    {
        if no_netlink {
            return Err("--no-netlink is not supported on this operating system".to_owned());
        }
        windows::apply(initial_ppid.is_some())
    }
    #[cfg(not(any(target_os = "linux", windows)))]
    {
        let _ = (initial_ppid, no_netlink);
        Err("the sandbox is not implemented for this operating system".to_owned())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn args(list: &[&str]) -> Vec<String> {
        list.iter().map(|s| (*s).to_owned()).collect()
    }

    #[cfg(any(target_os = "linux", target_os = "macos"))]
    #[test]
    fn parent_pid_is_taken_from_anywhere() {
        let mut a = args(&["--sandbox-self-test", "--parent-pid", "1234", "file=x"]);
        assert_eq!(take_parent_pid(&mut a), Ok(Some(1234)));
        assert_eq!(a, args(&["--sandbox-self-test", "file=x"]));
        let mut none = args(&["--no-loopback"]);
        assert_eq!(take_parent_pid(&mut none), Ok(None));
        assert_eq!(none, args(&["--no-loopback"]));
        let mut last = args(&["--parent-pid", "7"]);
        assert_eq!(take_parent_pid(&mut last), Ok(Some(7)));
        assert!(last.is_empty());
        for bad in [
            &["--parent-pid"][..],
            &["--parent-pid", ""],
            &["--parent-pid", "0"],
            &["--parent-pid", "-5"],
            &["--parent-pid", "+5"],
            &["--parent-pid", "012"],
            &["--parent-pid", "x1"],
            &["--parent-pid", "99999999999"],
            &["--parent-pid", "5", "--parent-pid", "5"],
        ] {
            assert!(take_parent_pid(&mut args(bad)).is_err(), "{bad:?}");
        }
    }

    #[cfg(not(any(target_os = "linux", target_os = "macos")))]
    #[test]
    fn parent_pid_is_refused_elsewhere() {
        assert!(take_parent_pid(&mut args(&["--parent-pid", "5"])).is_err());
    }
}
