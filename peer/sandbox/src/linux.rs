//! Linux 向け権限の制限（Landlock + seccomp-bpf + PR_SET_PDEATHSIG + RLIMIT_CORE）

use std::collections::BTreeMap;

use landlock::{Access, AccessFs, LandlockStatus, Ruleset, RulesetAttr, RulesetStatus, Scope, ABI};
use nix::sys::prctl;
use nix::sys::resource::{setrlimit, Resource};
use nix::sys::signal::Signal;
use nix::unistd::getppid;
use seccompiler::{
    BpfProgram, SeccompAction, SeccompCmpArgLen, SeccompCmpOp, SeccompCondition, SeccompFilter, SeccompRule, TargetArch,
};
#[cfg(target_arch = "x86_64")]
use seccompiler::sock_filter;

use crate::SandboxReport;
use sbq_protocol::schema_generated::sandbox::{mech, os};

fn errno_eperm() -> u32 {
    u32::try_from(libc::EPERM).unwrap_or(1)
}

fn errno_enosys() -> u32 {
    u32::try_from(libc::ENOSYS).unwrap_or(38)
}

fn cond(arg: u8, op: SeccompCmpOp, value: u64) -> Result<SeccompCondition, String> {
    SeccompCondition::new(arg, SeccompCmpArgLen::Qword, op, value).map_err(|e| format!("seccomp condition: {e}"))
}

/// int の引数（下位32ビット）の条件
fn cond32(arg: u8, op: SeccompCmpOp, value: u64) -> Result<SeccompCondition, String> {
    SeccompCondition::new(arg, SeccompCmpArgLen::Dword, op, value).map_err(|e| format!("seccomp condition: {e}"))
}

fn rule(conditions: Vec<SeccompCondition>) -> Result<SeccompRule, String> {
    SeccompRule::new(conditions).map_err(|e| format!("seccomp rule: {e}"))
}

fn arch() -> Result<TargetArch, String> {
    TargetArch::try_from(std::env::consts::ARCH).map_err(|e| format!("seccomp arch: {e}"))
}

fn as_u64(v: libc::c_int) -> u64 {
    u64::try_from(v).unwrap_or(0)
}

// Linux 5.2–6.17 の新規マウント/属性/名前空間/秘匿メモリ系 syscall 番号（x86_64 / aarch64 共通、H5）
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_OPEN_TREE: libc::c_long = 428;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_MOVE_MOUNT: libc::c_long = 429;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_FSOPEN: libc::c_long = 430;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_FSCONFIG: libc::c_long = 431;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_FSMOUNT: libc::c_long = 432;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_FSPICK: libc::c_long = 433;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_MOUNT_SETATTR: libc::c_long = 442;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_QUOTACTL_FD: libc::c_long = 443;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_MEMFD_SECRET: libc::c_long = 447;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_STATMOUNT: libc::c_long = 457;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_LISTMOUNT: libc::c_long = 458;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_SETXATTRAT: libc::c_long = 463;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_GETXATTRAT: libc::c_long = 464;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_LISTXATTRAT: libc::c_long = 465;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_REMOVEXATTRAT: libc::c_long = 466;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_OPEN_TREE_ATTR: libc::c_long = 467;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_FILE_GETATTR: libc::c_long = 468;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_FILE_SETATTR: libc::c_long = 469;
#[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
const NR_LISTNS: libc::c_long = 470;

/// 拒否する呼び出しの規則表（EPERM を返す）
fn deny_rules(allow_netlink: bool) -> Result<BTreeMap<i64, Vec<SeccompRule>>, String> {
    let mut rules: BTreeMap<i64, Vec<SeccompRule>> = BTreeMap::new();
    let unconditional: &[libc::c_long] = &[
        libc::SYS_execve,
        libc::SYS_execveat,
        libc::SYS_ptrace,
        libc::SYS_process_vm_readv,
        libc::SYS_process_vm_writev,
        libc::SYS_kill,
        libc::SYS_pidfd_open,
        libc::SYS_pidfd_send_signal,
        libc::SYS_pidfd_getfd,
        libc::SYS_mount,
        libc::SYS_umount2,
        libc::SYS_pivot_root,
        libc::SYS_chroot,
        libc::SYS_unshare,
        libc::SYS_setns,
        libc::SYS_bpf,
        libc::SYS_perf_event_open,
        libc::SYS_keyctl,
        libc::SYS_add_key,
        libc::SYS_request_key,
        libc::SYS_init_module,
        libc::SYS_finit_module,
        libc::SYS_delete_module,
        libc::SYS_kexec_load,
        libc::SYS_kexec_file_load,
        libc::SYS_quotactl,
        libc::SYS_reboot,
        libc::SYS_swapon,
        libc::SYS_swapoff,
        libc::SYS_acct,
        libc::SYS_userfaultfd,
        libc::SYS_personality,
        libc::SYS_io_uring_setup,
        libc::SYS_io_uring_enter,
        libc::SYS_io_uring_register,
        libc::SYS_memfd_create,
        libc::SYS_kcmp,
        libc::SYS_migrate_pages,
        libc::SYS_move_pages,
        libc::SYS_setpgid,
        // Linux 5.2–6.17 の新規マウント/属性/xattr/名前空間/秘匿メモリ系 syscall（H5: open_tree+fstat 迂回・*xattrat 遮断）
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_OPEN_TREE,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_MOVE_MOUNT,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_FSOPEN,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_FSCONFIG,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_FSMOUNT,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_FSPICK,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_MOUNT_SETATTR,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_QUOTACTL_FD,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_MEMFD_SECRET,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_STATMOUNT,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_LISTMOUNT,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_SETXATTRAT,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_GETXATTRAT,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_LISTXATTRAT,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_REMOVEXATTRAT,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_OPEN_TREE_ATTR,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_FILE_GETATTR,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_FILE_SETATTR,
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        NR_LISTNS,
        // Landlock 非対象またはメタデータ漏洩源となるファイルシステム・監視系 syscall を拒否（H8・M13）
        libc::SYS_inotify_init1,
        libc::SYS_inotify_add_watch,
        libc::SYS_inotify_rm_watch,
        libc::SYS_fanotify_init,
        libc::SYS_fanotify_mark,
        libc::SYS_readlinkat,
        libc::SYS_faccessat,
        libc::SYS_faccessat2,
        libc::SYS_chdir,
        libc::SYS_fchdir,
        libc::SYS_statfs,
        libc::SYS_name_to_handle_at,
        libc::SYS_open_by_handle_at,
        // パス経由の stat / openat(O_PATH) による存在・メタデータ列挙を無条件に拒否（M-1）
        libc::SYS_newfstatat,
        libc::SYS_statx,
        libc::SYS_openat,
        libc::SYS_openat2,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_open,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_fork,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_vfork,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_inotify_init,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_stat,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_lstat,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_access,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_readlink,
        // ほかのスレッド・プロセスへのシグナル（スレッドの ID だけで送る。自分のプロセスの中では使わない）
        libc::SYS_tkill,
        // ファイルの属性の変更・破壊（Landlock ABI V1/V2 は truncate を止めない。属性変更や xattr 読取も止める）
        libc::SYS_truncate,
        libc::SYS_fchmod,
        libc::SYS_fchmodat,
        libc::SYS_fchmodat2,
        libc::SYS_fchown,
        libc::SYS_fchownat,
        libc::SYS_utimensat,
        libc::SYS_setxattr,
        libc::SYS_lsetxattr,
        libc::SYS_fsetxattr,
        libc::SYS_removexattr,
        libc::SYS_lremovexattr,
        libc::SYS_fremovexattr,
        libc::SYS_getxattr,
        libc::SYS_lgetxattr,
        libc::SYS_fgetxattr,
        libc::SYS_listxattr,
        libc::SYS_llistxattr,
        libc::SYS_flistxattr,
        // SysV IPC・POSIX メッセージキュー（Landlock 対象外。同一 UID の共有メモリ等への接続を止める）
        libc::SYS_shmget,
        libc::SYS_shmat,
        libc::SYS_shmctl,
        libc::SYS_shmdt,
        libc::SYS_msgget,
        libc::SYS_msgsnd,
        libc::SYS_msgrcv,
        libc::SYS_msgctl,
        libc::SYS_semget,
        libc::SYS_semop,
        libc::SYS_semtimedop,
        libc::SYS_semctl,
        libc::SYS_mq_open,
        libc::SYS_mq_unlink,
        libc::SYS_mq_timedsend,
        libc::SYS_mq_timedreceive,
        libc::SYS_mq_notify,
        libc::SYS_mq_getsetattr,
        // 他プロセスの資源上限・優先度・スケジューラ・セッション操作を止める
        libc::SYS_prlimit64,
        libc::SYS_setpriority,
        libc::SYS_ioprio_set,
        libc::SYS_sched_setscheduler,
        libc::SYS_sched_setparam,
        libc::SYS_sched_setattr,
        libc::SYS_sched_setaffinity,
        libc::SYS_setsid,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_chmod,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_chown,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_lchown,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_utime,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_utimes,
        #[cfg(target_arch = "x86_64")]
        libc::SYS_futimesat,
    ];
    for &nr in unconditional {
        rules.insert(nr, vec![]);
    }
    // 動的コード実行（W^X 違反）を防ぐため PROT_EXEC を伴う mmap / mprotect / pkey_mprotect を拒否（M13）
    let prot_exec = as_u64(libc::PROT_EXEC);
    for nr in [libc::SYS_mmap, libc::SYS_mprotect, libc::SYS_pkey_mprotect] {
        rules.insert(
            nr,
            vec![rule(vec![cond32(2, SeccompCmpOp::MaskedEq(prot_exec), prot_exec)?])?],
        );
    }
    // 端末入力注入（TIOCSTI / TIOCLINUX）を拒否（M13）
    const IOCTL_TIOCSTI: u64 = 0x5412;
    const IOCTL_TIOCLINUX: u64 = 0x541c;
    rules.insert(
        libc::SYS_ioctl,
        vec![
            rule(vec![cond32(1, SeccompCmpOp::Eq, IOCTL_TIOCSTI)?])?,
            rule(vec![cond32(1, SeccompCmpOp::Eq, IOCTL_TIOCLINUX)?])?,
        ],
    );
    // シグナルは自分のプロセスの中だけ（tgkill・rt_tgsigqueueinfo・rt_sigqueueinfo の第1引数はプロセスの ID）。
    // Landlock のシグナルのスコープ（ABI 6 以上）がない古いカーネルでも、親やほかのプロセスへ送らせない
    let own_pid = u64::from(std::process::id());
    for nr in [libc::SYS_tgkill, libc::SYS_rt_tgsigqueueinfo, libc::SYS_rt_sigqueueinfo] {
        rules.insert(nr, vec![rule(vec![cond32(0, SeccompCmpOp::Ne, own_pid)?])?]);
    }
    // prctl はスレッド名の設定・取得（PR_SET_NAME / PR_GET_NAME）以外は拒否する。
    // PR_SET_PDEATHSIG の解除や PR_SET_DUMPABLE の変更などを止める（A6）
    rules.insert(
        libc::SYS_prctl,
        vec![rule(vec![
            cond32(0, SeccompCmpOp::Ne, as_u64(libc::PR_SET_NAME))?,
            cond32(0, SeccompCmpOp::Ne, as_u64(libc::PR_GET_NAME))?,
        ])?],
    );
    // スレッドでない clone（プロセスの複製）を拒否する
    let clone_thread = as_u64(libc::CLONE_THREAD);
    rules.insert(
        libc::SYS_clone,
        vec![
            SeccompRule::new(vec![cond(0, SeccompCmpOp::MaskedEq(clone_thread), 0)?])
                .map_err(|e| format!("seccomp rule: {e}"))?,
        ],
    );
    // AF_INET・AF_INET6（および allow_netlink 時のみ AF_NETLINK）以外のソケットを拒否する。
    // AF_INET・AF_INET6 は TCP と UDP だけ（ICMP などを拒否）、AF_NETLINK は NETLINK_ROUTE のみ（I1: relay_only 等では遮断）。
    let mut other_family_conds = vec![
        cond32(0, SeccompCmpOp::Ne, as_u64(libc::AF_INET))?,
        cond32(0, SeccompCmpOp::Ne, as_u64(libc::AF_INET6))?,
    ];
    if allow_netlink {
        other_family_conds.push(cond32(0, SeccompCmpOp::Ne, as_u64(libc::AF_NETLINK))?);
    }
    let mut socket_rules = vec![rule(other_family_conds)?];
    if allow_netlink {
        socket_rules.push(rule(vec![
            cond32(0, SeccompCmpOp::Eq, as_u64(libc::AF_NETLINK))?,
            cond32(2, SeccompCmpOp::Ne, as_u64(libc::NETLINK_ROUTE))?,
        ])?);
    }
    let sock_stream = as_u64(libc::SOCK_STREAM);
    let sock_dgram = as_u64(libc::SOCK_DGRAM);
    const SOCK_TYPE_MASK: u64 = 0x0f;
    for family in [libc::AF_INET, libc::AF_INET6] {
        socket_rules.push(rule(vec![
            cond32(0, SeccompCmpOp::Eq, as_u64(family))?,
            cond32(2, SeccompCmpOp::Ne, 0)?,
            cond32(2, SeccompCmpOp::Ne, as_u64(libc::IPPROTO_TCP))?,
            cond32(2, SeccompCmpOp::Ne, as_u64(libc::IPPROTO_UDP))?,
        ])?);
        // SOCK_STREAM / SOCK_DGRAM 以外（SOCK_RAW・SOCK_PACKET 等）を拒否（M13）
        for sock_type in 0u64..=SOCK_TYPE_MASK {
            if sock_type == sock_stream || sock_type == sock_dgram {
                continue;
            }
            socket_rules.push(rule(vec![
                cond32(0, SeccompCmpOp::Eq, as_u64(family))?,
                cond32(1, SeccompCmpOp::MaskedEq(SOCK_TYPE_MASK), sock_type)?,
            ])?);
        }
    }
    rules.insert(libc::SYS_socket, socket_rules);
    let mut socketpair_conds = vec![
        cond32(0, SeccompCmpOp::Ne, as_u64(libc::AF_INET))?,
        cond32(0, SeccompCmpOp::Ne, as_u64(libc::AF_INET6))?,
    ];
    if allow_netlink {
        socketpair_conds.push(cond32(0, SeccompCmpOp::Ne, as_u64(libc::AF_NETLINK))?);
    }
    rules.insert(libc::SYS_socketpair, vec![rule(socketpair_conds)?]);
    Ok(rules)
}

/// 拒否する呼び出しの表（EPERM を返す）
fn deny_filter(allow_netlink: bool) -> Result<BpfProgram, String> {
    let rules = deny_rules(allow_netlink)?;
    let filter = SeccompFilter::new(
        rules,
        SeccompAction::Allow,
        SeccompAction::Errno(errno_eperm()),
        arch()?,
    )
    .map_err(|e| format!("seccomp filter: {e}"))?;
    BpfProgram::try_from(filter).map_err(|e| format!("seccomp compile: {e}"))
}

/// x86_64 の上の x32 の呼び出し（番号に 0x40000000 を立てたもの）を止める。seccompiler の表はアーキテクチャの値
/// （x32 も x86_64 と同じ AUDIT_ARCH_X86_64）と番号で照らすので、x32 の番号で呼ぶと拒否の表に当たらない
/// （監査 2026-11-13 P8）。通信プロセスは x32 の呼び出しを使わないので、使えばプロセスを終わらせる
#[cfg(target_arch = "x86_64")]
fn x32_filter() -> BpfProgram {
    const BPF_LD_W_ABS: u16 = 0x20;
    const BPF_JMP_JEQ_K: u16 = 0x15;
    const BPF_JMP_JSET_K: u16 = 0x45;
    const BPF_RET_K: u16 = 0x06;
    const AUDIT_ARCH_X86_64: u32 = 0xc000_003e;
    const X32_SYSCALL_BIT: u32 = 0x4000_0000;
    const SECCOMP_RET_KILL_PROCESS: u32 = 0x8000_0000;
    const SECCOMP_RET_ALLOW: u32 = 0x7fff_0000;
    // seccomp_data の nr は先頭、arch はその次（4バイト目）
    const OFFSET_NR: u32 = 0;
    const OFFSET_ARCH: u32 = 4;
    let insn = |code: u16, jt: u8, jf: u8, k: u32| sock_filter { code, jt, jf, k };
    vec![
        insn(BPF_LD_W_ABS, 0, 0, OFFSET_ARCH),
        // x86_64 でなければ（ほかのアーキテクチャの表が見る）通す
        insn(BPF_JMP_JEQ_K, 0, 3, AUDIT_ARCH_X86_64),
        insn(BPF_LD_W_ABS, 0, 0, OFFSET_NR),
        insn(BPF_JMP_JSET_K, 0, 1, X32_SYSCALL_BIT),
        insn(BPF_RET_K, 0, 0, SECCOMP_RET_KILL_PROCESS),
        insn(BPF_RET_K, 0, 0, SECCOMP_RET_ALLOW),
    ]
}

/// clone3 は ENOSYS（libc が clone に戻る。clone3 の引数は構造体なので中身を確かめられない）
fn clone3_filter() -> Result<BpfProgram, String> {
    let mut rules: BTreeMap<i64, Vec<SeccompRule>> = BTreeMap::new();
    rules.insert(libc::SYS_clone3, vec![]);
    let filter = SeccompFilter::new(
        rules,
        SeccompAction::Allow,
        SeccompAction::Errno(errno_enosys()),
        arch()?,
    )
    .map_err(|e| format!("seccomp filter: {e}"))?;
    BpfProgram::try_from(filter).map_err(|e| format!("seccomp compile: {e}"))
}

pub fn apply(initial_ppid: Option<i32>, allow_netlink: bool) -> Result<SandboxReport, String> {
    let mut mechanisms = Vec::new();

    if let Some(ppid) = initial_ppid {
        prctl::set_pdeathsig(Signal::SIGKILL).map_err(|e| format!("PR_SET_PDEATHSIG: {e}"))?;
        if getppid().as_raw() != ppid {
            return Err("parent already exited".to_owned());
        }
        mechanisms.push(mech::PARENT_DEATH_SIGNAL);
    }

    setrlimit(Resource::RLIMIT_CORE, 0, 0).map_err(|e| format!("RLIMIT_CORE: {e}"))?;
    prctl::set_dumpable(false).map_err(|e| format!("PR_SET_DUMPABLE: {e}"))?;
    mechanisms.push(mech::NO_CORE_DUMP);

    prctl::set_no_new_privs().map_err(|e| format!("PR_SET_NO_NEW_PRIVS: {e}"))?;
    mechanisms.push(mech::NO_NEW_PRIVS);

    // ファイルの操作をすべて拒否する（規則を1つも足さない）。知っている最新の ABI の権利を求め、
    // カーネルが知らないものは落とす（BestEffort）。ABI 6 以上ならスコープ（抽象 Unix ソケット・シグナル）も掛ける
    let target = ABI::V9;
    let status = Ruleset::default()
        .handle_access(AccessFs::from_all(target))
        .map_err(|e| format!("landlock: {e}"))?
        .scope(Scope::from_all(target))
        .map_err(|e| format!("landlock: {e}"))?
        .create()
        .map_err(|e| format!("landlock: {e}"))?
        .restrict_self()
        .map_err(|e| format!("landlock: {e}"))?;
    let abi = match status.landlock {
        LandlockStatus::Available { effective_abi, .. } => effective_abi,
        _ => ABI::Unsupported,
    };
    if status.ruleset == RulesetStatus::NotEnforced || abi == ABI::Unsupported {
        return Err("landlock is not available".to_owned());
    }
    mechanisms.push(mech::LANDLOCK_FS);
    if abi >= ABI::V6 {
        mechanisms.push(mech::LANDLOCK_SCOPE);
    }

    #[cfg(target_arch = "x86_64")]
    seccompiler::apply_filter(&x32_filter()).map_err(|e| format!("seccomp: {e}"))?;
    seccompiler::apply_filter(&clone3_filter()?).map_err(|e| format!("seccomp: {e}"))?;
    seccompiler::apply_filter(&deny_filter(allow_netlink)?).map_err(|e| format!("seccomp: {e}"))?;
    mechanisms.push(mech::SECCOMP);

    Ok(SandboxReport {
        applied: true,
        os: os::LINUX,
        mechanisms,
        landlock_abi: abi as i32,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    /// 拒否の表が組み立てられる（条件の値・引数の長さが正しい）
    #[test]
    fn filters_build() {
        assert!(deny_filter(true).is_ok_and(|p| !p.is_empty()));
        assert!(deny_filter(false).is_ok_and(|p| !p.is_empty()));
        assert!(clone3_filter().is_ok_and(|p| !p.is_empty()));
    }

    /// H5: 新規マウント/属性/xattr/名前空間/秘匿メモリ系 syscall がすべて無条件拒否表に含まれること
    #[test]
    fn deny_rules_cover_modern_linux_syscalls() {
        let Ok(rules) = deny_rules(true) else {
            return;
        };
        assert_eq!(rules.get(&libc::SYS_quotactl).map(Vec::len), Some(0));
        assert_eq!(rules.get(&libc::SYS_kexec_file_load).map(Vec::len), Some(0));
        #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
        for nr in [
            NR_OPEN_TREE,
            NR_MOVE_MOUNT,
            NR_FSOPEN,
            NR_FSCONFIG,
            NR_FSMOUNT,
            NR_FSPICK,
            NR_MOUNT_SETATTR,
            NR_QUOTACTL_FD,
            NR_MEMFD_SECRET,
            NR_STATMOUNT,
            NR_LISTMOUNT,
            NR_SETXATTRAT,
            NR_GETXATTRAT,
            NR_LISTXATTRAT,
            NR_REMOVEXATTRAT,
            NR_OPEN_TREE_ATTR,
            NR_FILE_GETATTR,
            NR_FILE_SETATTR,
            NR_LISTNS,
        ] {
            assert_eq!(rules.get(&nr).map(Vec::len), Some(0), "syscall {nr} must be unconditionally denied");
        }
    }

    /// x32 の番号（0x40000000 を立てたもの）でプロセスを終わらせる（監査 2026-11-13 P8）
    #[cfg(target_arch = "x86_64")]
    #[test]
    fn x32_calls_are_killed() {
        let program = x32_filter();
        let jset = program.get(3).map(|i| (i.code, i.k));
        assert_eq!(jset, Some((0x45, 0x4000_0000)));
        let deny = program.get(4).map(|i| (i.code, i.k));
        assert_eq!(deny, Some((0x06, 0x8000_0000)));
        // x86_64 でなければ通す（4つ先の ALLOW へ）
        assert_eq!(program.get(1).map(|i| (i.jt, i.jf)), Some((0, 3)));
        assert_eq!(program.get(5).map(|i| i.k), Some(0x7fff_0000));
    }
}
