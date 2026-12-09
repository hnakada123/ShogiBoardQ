//! 秘密バイト列の確実なゼロ化と定数時間比較（zeroize / subtle）

use subtle::ConstantTimeEq;
use zeroize::Zeroize;

/// 最適化で消去されないゼロ化（Vec<u8> や固定長配列スライス用）
pub fn wipe_slice(buf: &mut [u8]) {
    buf.zeroize();
}

/// 32 バイト値の定数時間比較
pub fn ct_eq_32(a: &[u8; 32], b: &[u8; 32]) -> bool {
    bool::from(a.ct_eq(b))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn secret_bytes_compares_in_constant_time_and_wipes() {
        let a = [0x5a; 32];
        let b = [0x5a; 32];
        let c = [0x5b; 32];
        assert!(ct_eq_32(&a, &b));
        assert!(!ct_eq_32(&a, &c));

        let mut buf = [0xffu8; 16];
        wipe_slice(&mut buf);
        assert_eq!(buf, [0u8; 16]);
    }
}
