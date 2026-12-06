//! Windows 向け権限の制限の検査（起動側が掛けた AppContainer・ジョブ・緩和ポリシーを検証）

use crate::SandboxReport;
use sbq_protocol::schema_generated::sandbox::{mech, os};

/// 起動する側が掛けた制限を確かめる。必須のものが1つでも掛かっていなければ理由を返す
pub fn apply(with_parent: bool) -> Result<SandboxReport, String> {
    if !with_parent {
        // 協力ノードは識別鍵のファイルを自分で読むので、起動の時点でファイルを読めなくする AppContainer とは合わない
        return Err("the service mode is not supported on Windows".to_owned());
    }
    let c = sbq_peer_win32::confinement()?;
    let mut mechanisms = Vec::new();
    if !c.app_container {
        return Err("not running in an AppContainer".to_owned());
    }
    mechanisms.push(mech::APPCONTAINER);
    if !c.in_job || !c.kill_on_job_close {
        return Err("not in a job that ends with the parent".to_owned());
    }
    mechanisms.push(mech::JOB_KILL_ON_CLOSE);
    if c.active_process_limit != Some(1) {
        return Err("the job does not limit the number of processes to one".to_owned());
    }
    mechanisms.push(mech::JOB_SINGLE_PROCESS);
    if !c.no_child_process {
        return Err("child processes are not forbidden".to_owned());
    }
    mechanisms.push(mech::NO_CHILD_PROCESS);
    if !c.die_on_unhandled_exception {
        return Err("the job does not suppress the error reporting dialog".to_owned());
    }
    mechanisms.push(mech::NO_ERROR_DIALOG);
    // ここからは、起動した側が起動の条件と照らす（どれが要るかは起動の条件で決まるので、ここでは断らない）。
    if !c.private_network {
        mechanisms.push(mech::NO_PRIVATE_NETWORK);
    }
    // 起動した側が掛ける緩和ポリシー（読めなかったものは入れない）
    for (on, name) in [
        (c.no_dynamic_code, mech::NO_DYNAMIC_CODE),
        (c.no_win32k, mech::NO_WIN32K),
        (c.no_untrusted_images, mech::NO_UNTRUSTED_IMAGES),
        (c.prefer_system32_images, mech::PREFER_SYSTEM32_IMAGES),
        (c.no_extension_points, mech::NO_EXTENSION_POINTS),
        (c.no_non_system_fonts, mech::NO_NON_SYSTEM_FONTS),
    ] {
        if on {
            mechanisms.push(name);
        }
    }
    Ok(SandboxReport {
        applied: true,
        os: os::WINDOWS,
        mechanisms,
        landlock_abi: 0,
    })
}
