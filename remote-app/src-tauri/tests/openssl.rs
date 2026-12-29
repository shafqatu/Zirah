//! The app's own libcrypto: OpenSSL 3.5 built in by build.rs (openssl-src),
//! with the two things the seal needs from it, the hybrid key exchange
//! X25519MLKEM768 and ML-DSA-65 signatures.
use line::ossl;

#[test]
fn it_is_openssl_3_5_built_in() {
    let (version, new_enough) = ossl::version();
    eprintln!("libcrypto: {version}");
    assert!(new_enough, "{version}");
    assert!(version.starts_with("OpenSSL 3.5."), "{version}");
}

#[test]
fn x25519mlkem768_agrees() {
    let offer = ossl::HybridOffer::new().expect("an X25519MLKEM768 key");
    assert_eq!(offer.share().len(), ossl::HYBRID_CLIENT_SHARE);
    let (answer, theirs) = ossl::hybrid_answer(offer.share()).expect("the Zirah's answer");
    assert_eq!(answer.len(), ossl::HYBRID_SERVER_SHARE);
    let ours = offer.finish(&answer).expect("the secret");
    assert_eq!(ours.len(), ossl::HYBRID_SECRET);
    assert_eq!(ours, theirs);
}

#[test]
fn ml_dsa_65_signs_and_checks() {
    let key = ossl::MlDsaKey::generate().expect("an ML-DSA-65 key");
    let public = key.public().unwrap();
    assert_eq!(public.len(), ossl::MLDSA_PUBLIC);
    let sig = key.sign(b"zirah-remote").unwrap();
    assert_eq!(sig.len(), ossl::MLDSA_SIGNATURE);
    assert!(ossl::mldsa_verify(&public, b"zirah-remote", &sig));
    assert!(!ossl::mldsa_verify(&public, b"zirah-remotE", &sig));
}
