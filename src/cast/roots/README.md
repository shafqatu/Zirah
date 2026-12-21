# Google Cast root certificates

The two certificates every genuine Google Cast device's certificate leads back
to. Zirah checks a TV against them before it sends anything (src/cast/deviceauth.cpp).

Taken on 2026-12-03 from Chromium's Open Screen library (BSD-3-Clause, see
LICENSE.openscreen), https://chromium.googlesource.com/openscreen, files
`cast/common/certificate/cast_root_ca_cert_der-inc.h` and
`cast/common/certificate/eureka_root_ca_der-inc.h`, turned from their DER bytes
into PEM unchanged.

| File | Subject | Valid until | SHA-256 |
|---|---|---|---|
| cast-root-ca.pem | Google Inc, OU=Cast, CN=Cast Root CA | 2034-03-28 | 80:9A:F1:47:00:B3:FE:26:11:AD:59:7E:B1:58:4D:63:54:31:3B:64:CC:DB:33:90:F0:97:FA:3E:58:26:D6:CA |
| eureka-root-ca.pem | Google Inc, OU=Google TV, CN=Eureka Root CA | 2032-12-12 | CA:F6:D1:E3:7B:53:22:03:E0:1A:76:BF:07:18:7B:B7:31:CC:D3:88:01:56:5A:B2:21:1A:2C:0A:B7:F3:BC:46 |

Check: `openssl x509 -in cast-root-ca.pem -noout -fingerprint -sha256`
