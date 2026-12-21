# Phone scanning: the page the phone opens

`nacl-fast.min.js` is TweetNaCl-js 1.0.3, public domain (https://tweetnacl.js.org),
taken unchanged from Debian's `node-tweetnacl` 1.0.3+dfsg-3 package
(`/usr/share/nodejs/tweetnacl/nacl-fast.min.js`), so Node.js is never needed.
The phone page uses its `nacl.secretbox` (XSalsa20-Poly1305) to lock each photo with the
key from the QR code's `#` part, which browsers never send over the network; Zirah Reader
opens them with libsodium's `crypto_secretbox_open_easy`.

The page itself: `index.html`, `phone.css`, `phone.js` (no frameworks, no inline
script or style, nothing fetched from elsewhere) and `mark.svg` (a copy of
`branding/zirah-mark-metal.svg`). They're built into `zirah-reader-scanhelper`
(`scanhelper/CMakeLists.txt`), which fills in `__BASE__` and `__NAME__` in
`index.html` when it serves it.
