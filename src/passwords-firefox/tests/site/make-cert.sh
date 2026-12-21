#!/bin/sh
# A test certificate authority and a certificate for the two made-up sites,
# for fieldnote.py. Only for a test machine: the CA's key stays in DIR, which
# must not be committed (out/ is ignored by git).
#   make-cert.sh DIR     → DIR/ca.pem (to trust in the test Firefox), DIR/server.pem, DIR/server.key
set -eu
D=${1:?usage: make-cert.sh DIR}
mkdir -p "$D"
cd "$D"
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -days 30 \
    -subj "/CN=Zirah passkey tests (made-up CA)" -keyout ca.key -out ca.pem \
    -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null
openssl req -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -subj "/CN=fieldnote.example" \
    -keyout server.key -out server.csr 2>/dev/null
printf 'subjectAltName=DNS:fieldnote.example,DNS:otherfield.example\nextendedKeyUsage=serverAuth\nbasicConstraints=CA:FALSE\n' > ext.cnf
openssl x509 -req -in server.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 30 -extfile ext.cnf -out server.pem 2>/dev/null
rm -f server.csr ext.cnf ca.srl
chmod 600 ca.key server.key
echo "$D/ca.pem $D/server.pem $D/server.key"
