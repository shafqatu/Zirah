Real signatures for the signature tests (core/src/signed.rs), all public:

- `dev-SHA256SUMS`, `.gpg`, `.mldsa`: a development update list from 15 Dec 2026, its
  file names renamed and signed again on 21 Dec 2026
  (out/arm64-sealed/updates/stable), signed by `scripts/publish.sh` with GnuPG
  and OpenSSL (ML-DSA-65, context `zirah-updates`) using Zirah's
  development keys.
- `dev-pubring.gpg`, `dev-mldsa.pem`: those development public keys
  (mkosi/mkosi.profiles/sealed/mkosi.extra/usr/lib/…).

The release keys must refuse them; the development keys must accept them.
