# Zirah release keys: the public parts

Exported by `scripts/release-keys.sh export` from the key image on 2026-12-21T09:50Z.
The private parts are only in the encrypted key image and its USB copy (keys/README.md).
What each key signs: docs/design.md, "Release builds, keys and publishing".

| File | What it is | SHA-256 fingerprint |
|---|---|---|
| zirah-secureboot.crt, zirah-mok.der | Secure Boot / MOK certificate (RSA 2048, SHA-256), `CN=Zirah release Secure Boot key,O=Zirah`, valid Dec 21 09:50:52 2026 GMT to Dec 20 09:50:52 2056 GMT | `98be4481fd06f6f70537f1bf327d8686753ebbcc9f7d4958fcd230177dafaf63` |
| tpm2-pcr-public-key.pem | the security chip's initrd PCR key (RSA 2048) | `4b1592174bd36b0e1c7780e3036d9588b1945e15603c868b814bf5c28987f0d4` |
| import-pubring.gpg | the update key (GnuPG, ed25519, no expiry): Zirah release update signing key | `A873B56AD666876061C4FB6877C8710BCA11ACF3` (GnuPG fingerprint) |
| zirah-mldsa.pem | the post-quantum signing key (ML-DSA-65) | `81315533a36683aa4325105404d0f73c6c37820fe276bb11c7675709696f8050` |

To check a copy of the key image against these: `scripts/release-keys.sh status` with it mounted.
