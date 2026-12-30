// Zirah Remote's build: OpenSSL 3.5's libcrypto built into the app, then
// Tauri's own steps.
//
// The line (src/remote/line) calls libcrypto by hand-written FFI for the two
// things rustls and ring don't do, the hybrid key exchange X25519MLKEM768 and
// ML-DSA-65 signatures (src/remote/line/src/ossl.rs). On Zirah it uses
// Debian's OpenSSL 3.5; the app turns that off ("system-crypto") and carries
// its own, built here from openssl-src (OpenSSL 3.5.5) and linked statically,
// so nothing is looked for on the computer at run time.
use std::path::Path;

fn main() {
    // THIRD-PARTY-NOTICES.txt (a resource every build carries) is written by
    // scripts/notices.py, which the build scripts run first; a plain
    // `cargo build` or `tauri dev` before that gets a stand-in, so the
    // resource is there to bundle.
    let notices = Path::new("THIRD-PARTY-NOTICES.txt");
    if !notices.exists() {
        std::fs::write(notices, "Not written yet: run python3 scripts/notices.py (the build scripts do).\n")
            .expect("THIRD-PARTY-NOTICES.txt");
    }
    libcrypto();
    tauri_build::build()
}

fn libcrypto() {
    // openssl-src configures OpenSSL with no-shared, no-module, no-tests and
    // the "no-dso" feature (nothing loaded at run time), and builds only the
    // libraries (no apps, no docs). The default provider, which holds
    // ML-KEM-768, X25519 and ML-DSA-65, is always built in.
    let built = openssl_src::Build::new().build();
    let lib = built.lib_dir();
    println!("cargo:rustc-link-search=native={}", lib.display());
    // (MSVC's is libcrypto.lib; everywhere else libcrypto.a)
    let msvc = std::env::var("CARGO_CFG_TARGET_ENV").is_ok_and(|e| e == "msvc");
    println!("cargo:rustc-link-lib=static={}", if msvc { "libcrypto" } else { "crypto" });
    let os = std::env::var("CARGO_CFG_TARGET_OS").unwrap_or_default();
    match os.as_str() {
        "windows" => {
            // (what OpenSSL itself links on Windows, as openssl-sys names it)
            for l in ["advapi32", "crypt32", "gdi32", "user32", "ws2_32"] {
                println!("cargo:rustc-link-lib=dylib={l}");
            }
        }
        "linux" => {
            // GNU ld reads each archive once, where it stands on the command
            // line, and only for what's missing by then. The line's rlib, which
            // uses libcrypto, comes after this crate's own libraries, so the
            // archive is named once more at the very end, where it can answer it.
            let archive = lib.join("libcrypto.a");
            println!("cargo:rustc-link-arg={}", archive.display());
            println!("cargo:rustc-link-arg=-lpthread");
        }
        _ => {}
    }
}
