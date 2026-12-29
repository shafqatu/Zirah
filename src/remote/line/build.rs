// libcrypto: the system's (Zirah: Debian's OpenSSL 3.5), unless the crate that
// uses this one links its own (the app: OpenSSL 3.5 built in, static).
fn main() {
    println!("cargo:rerun-if-env-changed=ZIRAH_REMOTE_OPENSSL_LIB");
    if std::env::var_os("CARGO_FEATURE_SYSTEM_CRYPTO").is_some() {
        if let Some(dir) = std::env::var_os("ZIRAH_REMOTE_OPENSSL_LIB") {
            println!("cargo:rustc-link-search=native={}", dir.to_string_lossy());
        }
        println!("cargo:rustc-link-lib=crypto");
    }
}
