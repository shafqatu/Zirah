// Built without Go's modules, from Debian's packages of these libraries
// (CMakeLists.txt, ../CONTRACT.md "What it's built with"); this file only tells
// Go that the import paths below carry their versions.
module zirah.local/friend

go 1.24

require (
	github.com/coder/websocket v1.8.12
	github.com/pion/interceptor v0.1.12
	github.com/pion/rtcp v1.2.10
	github.com/pion/rtp v1.7.13
	github.com/pion/webrtc/v3 v3.1.56
	golang.org/x/crypto v0.25.0
	salsa.debian.org/vasudev/gospake2 v0.0.0
)
