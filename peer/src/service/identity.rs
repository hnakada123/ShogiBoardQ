//! 協力ノードの識別鍵ファイルの安全な読み込み・原子的生成

use std::io::{Read, Write};
use std::path::{Path, PathBuf};

use libp2p::identity::Keypair;
use rand::RngCore;
use sbq_protocol::secret::wipe_slice;

use super::args::ServiceError;

const MAX_IDENTITY_FILE_BYTES: u64 = 1024;

/// 識別鍵の開いたファイル記述子を検証する（Symlink 追従・FIFO ブロック・TOCTOU を防ぐ）
#[cfg(unix)]
fn check_identity_metadata(meta: &std::fs::Metadata) -> Result<(), ServiceError> {
    use std::os::unix::fs::{MetadataExt, PermissionsExt};
    if !meta.file_type().is_file() {
        return Err(ServiceError::Identity("not a regular file".into()));
    }
    if meta.uid() != nix::unistd::getuid().as_raw() {
        return Err(ServiceError::Identity("owned by another user".into()));
    }
    if meta.permissions().mode() & 0o077 != 0 {
        return Err(ServiceError::Identity(
            "readable or writable by other users (chmod 600)".into(),
        ));
    }
    if meta.len() > MAX_IDENTITY_FILE_BYTES {
        return Err(ServiceError::Identity("file is too large".into()));
    }
    Ok(())
}

#[cfg(not(unix))]
fn check_identity_metadata(meta: &std::fs::Metadata) -> Result<(), ServiceError> {
    if !meta.file_type().is_file() {
        return Err(ServiceError::Identity("not a regular file".into()));
    }
    if meta.len() > MAX_IDENTITY_FILE_BYTES {
        return Err(ServiceError::Identity("file is too large".into()));
    }
    Ok(())
}

fn open_existing_identity(path: &Path) -> std::io::Result<std::fs::File> {
    let mut options = std::fs::OpenOptions::new();
    options.read(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        let flags = nix::fcntl::OFlag::O_NOFOLLOW | nix::fcntl::OFlag::O_NONBLOCK;
        options.custom_flags(flags.bits());
    }
    options.open(path)
}

/// ランダム接尾辞付きの安全な一時ファイルを作成して書き出し、リネームする（予測可能な `.tmp` を避ける）
fn create_temp_identity_path(path: &Path) -> PathBuf {
    let mut rnd = [0u8; 8];
    rand::rngs::OsRng.fill_bytes(&mut rnd);
    let mut suffix = String::from(".tmp-");
    for b in rnd {
        suffix.push_str(&format!("{b:02x}"));
    }
    let mut os = path.as_os_str().to_owned();
    os.push(suffix);
    PathBuf::from(os)
}

/// 作成した一時ファイルを既存ファイルの上書きなしに配置する（L-9a）
fn publish_new_identity(temp: &Path, path: &Path) -> Result<(), ServiceError> {
    let link_res = std::fs::hard_link(temp, path);
    let _ = std::fs::remove_file(temp);
    link_res.map_err(|e| ServiceError::Identity(e.to_string()))
}

pub(super) fn load_identity(path: &Path) -> Result<Keypair, ServiceError> {
    match open_existing_identity(path) {
        Ok(file) => {
            let meta = file.metadata().map_err(|e| ServiceError::Identity(e.to_string()))?;
            check_identity_metadata(&meta)?;
            let mut bytes = Vec::new();
            if let Err(e) = file
                .take(MAX_IDENTITY_FILE_BYTES.saturating_add(1))
                .read_to_end(&mut bytes)
            {
                wipe_slice(&mut bytes);
                return Err(ServiceError::Identity(e.to_string()));
            }
            if u64::try_from(bytes.len()).unwrap_or(u64::MAX) > MAX_IDENTITY_FILE_BYTES {
                wipe_slice(&mut bytes);
                return Err(ServiceError::Identity("file is too large".into()));
            }
            let result = Keypair::from_protobuf_encoding(&bytes).map_err(|e| ServiceError::Identity(e.to_string()));
            wipe_slice(&mut bytes);
            result
        }
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => {
            let keypair = Keypair::generate_ed25519();
            let mut bytes = keypair
                .to_protobuf_encoding()
                .map_err(|e| ServiceError::Identity(e.to_string()))?;
            let temp = create_temp_identity_path(path);
            let mut options = std::fs::OpenOptions::new();
            options.write(true).create_new(true);
            #[cfg(unix)]
            {
                use std::os::unix::fs::OpenOptionsExt;
                options.mode(0o600);
                options.custom_flags(nix::fcntl::OFlag::O_NOFOLLOW.bits());
            }
            let write_result = (|| -> Result<(), ServiceError> {
                let mut file = options.open(&temp).map_err(|e| ServiceError::Identity(e.to_string()))?;
                file.write_all(&bytes)
                    .map_err(|e| ServiceError::Identity(e.to_string()))?;
                file.sync_all().map_err(|e| ServiceError::Identity(e.to_string()))?;
                drop(file);
                publish_new_identity(&temp, path)?;
                Ok(())
            })();
            wipe_slice(&mut bytes);
            let _ = std::fs::remove_file(&temp);
            write_result?;
            Ok(keypair)
        }
        Err(e) => Err(ServiceError::Identity(e.to_string())),
    }
}

#[cfg(all(test, unix))]
mod tests {
    use super::*;

    #[test]
    fn load_identity_rejects_symlink_loose_perms_and_oversized_files() {
        use std::os::unix::fs::{symlink, PermissionsExt};
        let pid = std::process::id();
        let base = std::env::temp_dir().join(format!("sbq-peer-id-test-{pid}"));
        let _ = std::fs::remove_dir_all(&base);
        assert!(std::fs::create_dir_all(&base).is_ok());

        let good_path = base.join("good.key");
        let generated = Keypair::generate_ed25519();
        let encoded = generated.to_protobuf_encoding().unwrap_or_default();
        assert!(!encoded.is_empty());
        assert!(std::fs::write(&good_path, &encoded).is_ok());
        assert!(std::fs::set_permissions(&good_path, std::fs::Permissions::from_mode(0o600)).is_ok());
        assert!(load_identity(&good_path).is_ok());

        // 存在しないパスは安全な一時ファイル経由で 0o600 の新規鍵を生成する
        let created_path = base.join("created.key");
        assert!(load_identity(&created_path).is_ok());
        assert!(created_path.exists());

        let loose_path = base.join("loose.key");
        assert!(std::fs::write(&loose_path, &encoded).is_ok());
        assert!(std::fs::set_permissions(&loose_path, std::fs::Permissions::from_mode(0o644)).is_ok());
        assert!(load_identity(&loose_path).is_err());

        let big_path = base.join("big.key");
        assert!(std::fs::write(&big_path, "a".repeat(1025)).is_ok());
        assert!(std::fs::set_permissions(&big_path, std::fs::Permissions::from_mode(0o600)).is_ok());
        assert!(load_identity(&big_path).is_err());

        let link_path = base.join("link.key");
        assert!(symlink(&good_path, &link_path).is_ok());
        assert!(load_identity(&link_path).is_err());

        // L-9a: 既存の識別鍵ファイルがある場合は上書きせずエラーにする
        let race_temp = create_temp_identity_path(&good_path);
        assert!(std::fs::write(&race_temp, b"replacement").is_ok());
        assert!(publish_new_identity(&race_temp, &good_path).is_err());
        assert!(!race_temp.exists());
        assert_eq!(std::fs::read(&good_path).unwrap_or_default(), encoded);

        let _ = std::fs::remove_dir_all(&base);
    }
}
