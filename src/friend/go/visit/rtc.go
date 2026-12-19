// SPDX-License-Identifier: GPL-3.0-or-later
package visit

import (
	"encoding/json"
	"errors"
	"net"
	"strings"
	"sync"
	"time"

	"github.com/pion/interceptor"
	"github.com/pion/webrtc/v3"
)

const channelName = "ferrix-help"

var errBlocked = errors.New("no way through")

// Where the engine may be reached, and what it asks
type engineSetup struct {
	port     int    // UDP port for the same network (0: any)
	finder   string // host:port of a STUN server ("": only addresses this computer knows itself)
	loopback bool   // tests
	extra    string // tests: one more address to offer, ip:port
	far      bool   // the friend came through the internet: then the finder's answer is worth waiting for
}

// newPeer makes one side of the connection: VP8 one way, one data channel.
func newPeer(s engineSetup) (*webrtc.PeerConnection, func(), error) {
	media := &webrtc.MediaEngine{}
	feedback := []webrtc.RTCPFeedback{{Type: "nack"}, {Type: "nack", Parameter: "pli"}, {Type: "ccm", Parameter: "fir"}}
	if err := media.RegisterCodec(webrtc.RTPCodecParameters{
		RTPCodecCapability: webrtc.RTPCodecCapability{MimeType: webrtc.MimeTypeVP8, ClockRate: 90000, RTCPFeedback: feedback}, PayloadType: 96,
	}, webrtc.RTPCodecTypeVideo); err != nil {
		return nil, nil, err
	}
	registry := &interceptor.Registry{}
	if err := webrtc.ConfigureNack(media, registry); err != nil {
		return nil, nil, err
	}
	if err := webrtc.ConfigureRTCPReports(registry); err != nil {
		return nil, nil, err
	}
	var set webrtc.SettingEngine
	set.SetICETimeouts(6*time.Second, 20*time.Second, 2*time.Second)
	// The first way that works is taken: on the same network that's the short one, it answers
	// within a few milliseconds. (Half a second to a second of waiting for a better one otherwise.)
	set.SetSrflxAcceptanceMinWait(50 * time.Millisecond)
	set.SetPrflxAcceptanceMinWait(100 * time.Millisecond)
	set.SetDTLSRetransmissionInterval(300 * time.Millisecond) // (a second, doubling, on a network that loses some)
	set.SetIncludeLoopbackCandidate(s.loopback)
	set.SetReceiveMTU(1600)
	closeMux := func() {}
	if s.port > 0 {
		// One port for the same network, which the firewall knows (securityd)
		conn, err := net.ListenUDP("udp", &net.UDPAddr{Port: s.port})
		if err == nil {
			mux := webrtc.NewICEUDPMux(nil, conn)
			set.SetICEUDPMux(mux)
			closeMux = func() { _ = mux.Close(); _ = conn.Close() }
		}
	}
	api := webrtc.NewAPI(webrtc.WithMediaEngine(media), webrtc.WithInterceptorRegistry(registry), webrtc.WithSettingEngine(set))
	var conf webrtc.Configuration
	if s.finder != "" {
		// Asked three times, from three ports: each question is one packet, and without an
		// answer there's often no way through
		stun := "stun:" + s.finder
		conf.ICEServers = []webrtc.ICEServer{{URLs: []string{stun, stun, stun}}}
	}
	pc, err := api.NewPeerConnection(conf)
	if err != nil {
		closeMux()
		return nil, nil, err
	}
	return pc, closeMux, nil
}

// Finder: is this a STUN server's address, host:port?
func Finder(s string) bool {
	if s == "" {
		return true
	}
	host, port, err := net.SplitHostPort(s)
	return err == nil && host != "" && port != "" && len(s) <= 200 && !strings.ContainsAny(s, "/?#@ ")
}

// The connection's details, as they go into a sealed note
type details struct {
	SDP string `json:"sdp"`
}

// How long this side looks for its own addresses. Each kind of address has its own
// question, and one that nobody answers (IPv6 that leads nowhere is common) would hold
// up everything for five seconds. So: until all are answered, or a moment after the
// finder's first answer, or this long. Between two homes it's patient while the finder
// hasn't answered at all: without that there's rarely a way through, and a satellite or a
// weak mobile line takes its time.
var gatherAll, gatherMore, gatherSlow = 1500 * time.Millisecond, 120 * time.Millisecond, 4500 * time.Millisecond

// search starts looking for this side's addresses; the channel closes when there's enough.
func search(pc *webrtc.PeerConnection, desc webrtc.SessionDescription, patient bool) (<-chan struct{}, error) {
	enough := make(chan struct{})
	all := webrtc.GatheringCompletePromise(pc)
	first := make(chan struct{})
	var once sync.Once
	pc.OnICECandidate(func(c *webrtc.ICECandidate) {
		if c != nil && c.Typ == webrtc.ICECandidateTypeSrflx {
			once.Do(func() { close(first) })
		}
	})
	if err := pc.SetLocalDescription(desc); err != nil {
		return nil, err
	}
	go func() {
		defer close(enough)
		long := gatherAll
		if patient {
			long = gatherSlow
		}
		late := time.NewTimer(long)
		defer late.Stop()
		select {
		case <-all:
			return
		case <-late.C:
			return
		case <-first:
		}
		select {
		case <-all:
		case <-time.After(gatherMore):
		}
	}()
	return enough, nil
}

// described gives this side's details with every address found by now.
func described(pc *webrtc.PeerConnection, extra string) ([]byte, error) {
	local := pc.LocalDescription()
	if local == nil {
		return nil, errBlocked
	}
	sdp := local.SDP
	if host, port, err := net.SplitHostPort(extra); extra != "" && err == nil {
		sdp = strings.ReplaceAll(sdp, "a=end-of-candidates\r\n", "")
		sdp = strings.TrimRight(sdp, "\r\n") + "\r\n"
		// (to the first part: everything goes over one connection)
		line := "a=candidate:9999 1 udp 2130706431 " + host + " " + port + " typ host\r\n"
		if i := strings.Index(sdp, "\r\nm="); i >= 0 {
			if j := strings.Index(sdp[i+4:], "\r\nm="); j >= 0 {
				k := i + 4 + j + 2
				sdp = sdp[:k] + line + sdp[k:]
			} else {
				sdp += line
			}
		}
	}
	return json.Marshal(details{SDP: sdp})
}

func readDetails(raw []byte, kind webrtc.SDPType) (d webrtc.SessionDescription, err error) {
	var in details
	if len(raw) > 16*1024 || json.Unmarshal(raw, &in) != nil || in.SDP == "" {
		return d, errBlocked
	}
	return webrtc.SessionDescription{Type: kind, SDP: in.SDP}, nil
}

// A stranger's words go into pion's parsers: whatever they do there, it stays
// an error of this visit
func guarded(f func() error) (err error) {
	defer func() {
		if recover() != nil {
			err = errBlocked
		}
	}()
	return f()
}
