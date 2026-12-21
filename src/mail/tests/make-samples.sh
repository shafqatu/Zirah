#!/bin/sh
# Make sample mail for `zirah-mail --demo` and zirah-mail-tests, with the
# openssl command line: a test authority, people's certificates, signed,
# encrypted, tampered and Microsoft-protected messages. example.com only.
#
#   make-samples.sh OUT [DATA_HOME]
#
# OUT gets keys/ (the test authority and everyone's keys) and mail/ (the
# messages, newest first by file name). With DATA_HOME, Alex's certificate
# store is set up under DATA_HOME/zirah/certificates as Mail expects it.
set -eu
out=$(realpath -m "$1")
data=${2:-}
rm -rf "$out"
mkdir -p "$out/keys" "$out/mail"
k="$out/keys"
m="$out/mail"
cd "$k"

openssl req -x509 -newkey rsa:2048 -nodes -keyout ca.key -out ca.pem -days 3650 -sha256 \
    -subj "/O=Example Test/CN=Example Issuing CA" \
    -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null

person() {   # file "Name" email
    openssl req -newkey rsa:2048 -nodes -keyout "$1.key" -out "$1.csr" -subj "/CN=$2/emailAddress=$3" 2>/dev/null
    printf 'basicConstraints=CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\nextendedKeyUsage=emailProtection\nsubjectAltName=email:%s\n' "$3" > "$1.ext"
    openssl x509 -req -in "$1.csr" -CA ca.pem -CAkey ca.key -CAcreateserial -out "$1.pem" -days 825 -sha256 -extfile "$1.ext" 2>/dev/null
    openssl pkcs8 -topk8 -nocrypt -in "$1.key" -out "$1.p8"
}
person alex "Alex Example" alex@example.com
person dana "Dana Lee" dana@example.com
person sam "Sam Okafor" sam@example.com
person it "Example IT" it@example.com
person updates "Zirah Updates" updates@example.com
# Someone who made their own certificate
openssl req -x509 -newkey rsa:2048 -nodes -keyout mallory.key -out mallory.pem -days 365 -sha256 \
    -subj "/CN=Mallory/emailAddress=mallory@example.net" -addext "subjectAltName=email:mallory@example.net" \
    -addext "keyUsage=digitalSignature,keyEncipherment" -addext "extendedKeyUsage=emailProtection" 2>/dev/null

# Dates in this computer's time zone, so "today" is today here
tz=$(date "+%z")
today=$(date "+%a, %d %b %Y")
yesterday=$(date -d yesterday "+%a, %d %b %Y")
ago() { date -d "$1 days ago" "+%a, %d %b %Y"; }

# A small PDF and a small PNG for attachments
printf '%%PDF-1.4\n1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\n3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 200 100]>>endobj\ntrailer<</Root 1 0 R>>\n%%%%EOF\n' > contract.pdf
python3 - <<'PY'
import struct, zlib
w = h = 64
rows = b"".join(b"\x00" + b"".join(bytes((40 + x, 110 + y, 170 + (x + y) // 2)) for x in range(w)) for y in range(h))
chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
open("lake.png", "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                             + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
PY

# 1. Signed and encrypted, from Dana, with a PDF
cat > contract.txt <<EOF
Content-Type: multipart/mixed; boundary="b1"

--b1
Content-Type: text/plain; charset=utf-8

Hi Alex,

Attached is the signed contract for the first-quarter order. Please countersign by Friday and send it back the same way, signed and encrypted.

Thanks, Dana
--b1
Content-Type: application/pdf; name="Q1-order-contract.pdf"
Content-Transfer-Encoding: base64
Content-Disposition: attachment; filename="Q1-order-contract.pdf"

$(base64 -w 76 contract.pdf)
--b1--
EOF
openssl cms -sign -in contract.txt -signer dana.pem -inkey dana.key -md sha256 > contract-signed.txt
{
    printf 'Date: %s 09:12:00 %s\nMessage-ID: <contract-1@example.com>\n' "$today" "$tz"
    printf 'Cc: Sam Okafor <sam@example.com>\n'
    openssl cms -encrypt -in contract-signed.txt -aes256 -from "Dana Lee <dana@example.com>" -to "Alex Example <alex@example.com>" \
        -subject "Signed contract for the Q1 order" alex.pem
} > "$m/01-secure.eml"

# 2. Microsoft Purview message encryption (the HTML wrapper with its read link)
cat > "$m/02-ome.eml" <<EOF
Date: $yesterday 16:40:00 $tz
From: HR Team <hr@example.com>
To: Alex Example <alex@example.com>
Subject: Payroll changes (confidential)
Message-ID: <ome-1@example.com>
MIME-Version: 1.0
Content-Type: multipart/mixed; boundary="ome"

--ome
Content-Type: text/html; charset=utf-8

<html><body><p>HR Team (hr@example.com) has sent you a protected message.</p>
<p><a href="https://outlook.office365.com/Encryption/retrieve.ashx?recipientemailaddress=alex%40example.com&amp;senderemailaddress=hr%40example.com&amp;type=envelope">Read the message</a></p>
<p>Learn about messages protected by Microsoft Purview Message Encryption.</p></body></html>
--ome
Content-Type: text/html; name="message.html"
Content-Disposition: attachment; filename="message.html"

<html><body><form action="https://outlook.office365.com/Encryption/store.ashx" method="post"><input type="hidden" name="ItemData" value="AAAA"></form></body></html>
--ome--
EOF

# 3. Signed only, from Zirah Updates
cat > update.txt <<EOF
Content-Type: text/plain; charset=utf-8

Security update 0.0.2 is ready. It installs at the next restart and can be undone from Control Panel › Software.

Details: https://example.com/zirah/0.0.2
EOF
{
    printf 'Date: %s 08:00:00 %s\nMessage-ID: <update-1@example.com>\n' "$yesterday" "$tz"
    openssl cms -sign -in update.txt -signer updates.pem -inkey updates.key -md sha256 \
        -from "Zirah Updates <updates@example.com>" -to "alex@example.com" -subject "Security update 0.0.2 is ready"
} > "$m/03-signed.eml"

# 4. Photos (an attachment and an inline image), HTML with a remote image and a script
cat > "$m/04-photos.eml" <<EOF
Date: $(ago 3) 18:30:00 $tz
From: Priya Shah <priya@example.com>
To: Alex Example <alex@example.com>
Subject: Photos from Saturday
Message-ID: <photos-1@example.com>
MIME-Version: 1.0
Content-Type: multipart/mixed; boundary="p1"

--p1
Content-Type: multipart/related; boundary="p2"

--p2
Content-Type: text/html; charset=utf-8

<html><head><script>alert('no')</script><link rel="stylesheet" href="https://tracker.example.com/s.css"></head>
<body><p>Here are the ones from the hike, the lake ones came out best.</p>
<p><img src="cid:lake@example.com" width="64" height="64"></p>
<p><img src="https://tracker.example.com/pixel.gif" width="1" height="1"></p>
<p onclick="steal()"><a href="javascript:steal()">Not a link</a> · <a href="https://example.com/album">The whole album</a></p>
<form action="https://example.com/login"><input name="password"></form></body></html>
--p2
Content-Type: image/png
Content-ID: <lake@example.com>
Content-Transfer-Encoding: base64

$(base64 -w 76 lake.png)
--p2--
--p1
Content-Type: image/png; name="lake.png"
Content-Disposition: attachment; filename="lake.png"
Content-Transfer-Encoding: base64

$(base64 -w 76 lake.png)
--p1--
EOF

# 5. Signed, from Example IT, with an attachment
cat > cert-note.txt <<EOF
Content-Type: multipart/mixed; boundary="c1"

--c1
Content-Type: text/plain; charset=utf-8

Your certificate for signing and encrypting mail is ready. It's attached, and Control Panel › Certificates can add it.
--c1
Content-Type: application/pkix-cert; name="Alex Example.cer"
Content-Disposition: attachment; filename="Alex Example.cer"
Content-Transfer-Encoding: base64

$(openssl x509 -in alex.pem -outform DER | base64 -w 76)
--c1--
EOF
{
    printf 'Date: %s 11:05:00 %s\nMessage-ID: <cert-1@example.com>\n' "$(ago 4)" "$tz"
    openssl cms -sign -in cert-note.txt -signer it.pem -inkey it.key -md sha256 \
        -from "Example IT <it@example.com>" -to "alex@example.com" -subject "Your new email certificate"
} > "$m/05-it.eml"

# 6. Plain text with Latin-1 and an encoded subject
{
    printf 'Date: %s 10:00:00 %s\nFrom: Library <library@example.com>\nTo: alex@example.com\n' "$(ago 5)" "$tz"
    printf 'Subject: =?iso-8859-1?Q?Two_books_are_due_next_week_=96_renew_or_return?=\nMessage-ID: <lib-1@example.com>\n'
    printf 'MIME-Version: 1.0\nContent-Type: text/plain; charset=iso-8859-1\nContent-Transfer-Encoding: quoted-printable\n\n'
    printf 'Renew them online or at the desk before 8 December. Caf=E9 opening hours are on the website.\n'
} > "$m/06-library.eml"

# 7. Plain, from Sam
cat > "$m/07-lunch.eml" <<EOF
Date: $(ago 6) 12:20:00 $tz
From: Sam Okafor <sam@example.com>
To: Alex Example <alex@example.com>
Subject: Lunch on Thursday?
Message-ID: <lunch-1@example.com>
MIME-Version: 1.0
Content-Type: text/plain; charset=utf-8

The new place on the corner does a good soup. 12:30?

> Are you around this week?
EOF

printf '{"name": "Alex Example", "email": "alex@example.com", "unread": ["01-secure", "02-ome"]}\n' > "$m/demo.json"

# Kept apart from the inbox: for tests only
t="$out/tests"
mkdir -p "$t"
# Changed after signing
sed 's/Friday/Monday/' contract-signed.txt > tampered-inner.txt
{ printf 'From: Dana Lee <dana@example.com>\nTo: alex@example.com\nSubject: Tampered\n'; cat tampered-inner.txt; } > "$t/tampered.eml"
{ printf 'From: Dana Lee <dana@example.com>\nTo: alex@example.com\nSubject: Signed\n'; cat contract-signed.txt; } > "$t/signed.eml"
# Signed by Dana's certificate, but claiming to be from someone else
{ printf 'From: Dana Lee <dana@example.org>\nTo: alex@example.com\nSubject: Mismatch\n'; cat contract-signed.txt; } > "$t/mismatch.eml"
# Self-signed
openssl cms -sign -in update.txt -signer mallory.pem -inkey mallory.key -md sha256 \
    -from "Mallory <mallory@example.net>" -to "alex@example.com" -subject "Trust me" > "$t/selfsigned.eml"
# Opaque signed-data (application/pkcs7-mime; smime-type=signed-data)
openssl cms -sign -nodetach -in update.txt -signer updates.pem -inkey updates.key -md sha256 \
    -from "Zirah Updates <updates@example.com>" -to "alex@example.com" -subject "Opaque" > "$t/opaque.eml"
# Encrypted for someone else (Dana)
openssl cms -encrypt -in update.txt -aes256 -from "x@example.com" -to "dana@example.com" -subject "Not for Alex" dana.pem > "$t/not-for-alex.eml"
# Rights-protected (Purview / IRM): message.rpmsg
cat > "$t/rpmsg.eml" <<EOF
From: HR Team <hr@example.com>
To: alex@example.com
Subject: Restricted
MIME-Version: 1.0
Content-Type: multipart/mixed; boundary="r1"

--r1
Content-Type: text/plain; charset=utf-8

This message is protected with Microsoft Purview Information Protection. Open it in Microsoft Outlook.
--r1
Content-Type: application/x-microsoft-rpmsg-message; name="message.rpmsg"
Content-Disposition: attachment; filename="message.rpmsg"
Content-Transfer-Encoding: base64

$(head -c 300 /dev/urandom | base64 -w 76)
--r1--
EOF
cp "$m/01-secure.eml" "$m/02-ome.eml" "$m/04-photos.eml" "$t/"

if [ -n "$data" ]; then
    s="$data/zirah/certificates"
    rm -rf "$s"
    mkdir -p "$s/yours/alex" "$s/authorities" "$s/people" "$s/distrusted"
    chmod 700 "$s" "$s/yours" "$s/yours/alex"
    cp alex.pem "$s/yours/alex/cert.pem"
    cp alex.p8 "$s/yours/alex/key.pem"
    chmod 600 "$s/yours/alex/key.pem"
    printf '{"name": "Alex, Example email 2026", "purposes": ["email-sign", "email-encrypt"], "created": "2026-11-01"}\n' > "$s/yours/alex/meta.json"
    cp ca.pem "$s/authorities/$(openssl x509 -in ca.pem -noout -fingerprint -sha256 | sed 's/.*=//; s/://g' | tr A-F a-f).pem"
fi
echo "samples in $out"
