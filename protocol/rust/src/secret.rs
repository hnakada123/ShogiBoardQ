//! 秘密バイト列の確実なゼロ化と定数時間比較（zeroize / subtle）

use subtle::ConstantTimeEq;
use zeroize::Zeroize;

/// Drop 時に自動でゼロ化され、定数時間比較を提供する固定長秘密バイト列
#[derive(Clone, Debug)]
pub struct SecretBytes<const N: usize>([u8; N]);

impl<const N: usize> SecretBytes<N> {
    pub const fn new(bytes: [u8; N]) -> Self {
        Self(bytes)
    }

    pub fn as_bytes(&self) -> &[u8; N] {
        &self.0
    }

    pub fn ct_eq_bytes(&self, other: &[u8; N]) -> bool {
        bool::from(self.0.ct_eq(other))
    }
}

impl<const N: usize> PartialEq for SecretBytes<N> {
    fn eq(&self, other: &Self) -> bool {
        bool::from(self.0.ct_eq(&other.0))
    }
}

impl<const N: usize> Eq for SecretBytes<N> {}

impl<const N: usize> Drop for SecretBytes<N> {
    fn drop(&mut self) {
        self.0.zeroize();
    }
}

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
        let a = SecretBytes::new([0x5a; 32]);
        let b = SecretBytes::new([0x5a; 32]);
        let c = SecretBytes::new([0x5b; 32]);
        assert!(a.ct_eq_bytes(b.as_bytes()));
        assert!(!a.ct_eq_bytes(c.as_bytes()));
        assert_eq!(a, b);
        assert_ne!(a, c);
        assert!(ct_eq_32(a.as_bytes(), b.as_bytes()));
        assert!(!ct_eq_32(a.as_bytes(), c.as_bytes()));

        let mut buf = [0xffu8; 16];
        wipe_slice(&mut buf);
        assert_eq!(buf, [0u8; 16]);
    }
}
