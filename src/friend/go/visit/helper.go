// SPDX-License-Identifier: GPL-3.0-or-later
package visit

import (
	"context"
	"encoding/binary"
	"encoding/json"
	"errors"
	"sync"
	"time"

	"ferrix.local/friend/mailbox"
	"ferrix.local/friend/near"
	"ferrix.local/friend/proof"
	"ferrix.local/friend/wire"
	"github.com/pion/rtcp"
	"github.com/pion/rtp/codecs"
	"github.com/pion/webrtc/v3"
	"github.com/pion/webrtc/v3/pkg/media/samplebuilder"
)

var (
	nobodyWait = 35 * time.Second // in an open mailbox
	openWait   = 50 * time.Second // for the mailbox
)

// Helper is the friend's side.
func Helper(p *Pipe, s Start, log func(string, ...any)) {
	in := reader(p)
	m := wholeCode.FindStringSubmatch(s.Code)
	if m == nil || !wire.Name(s.Name) || !Finder(s.Finder) || len(s.Near) > 6 || (s.Meeting != "" && mailbox.Address(s.Meeting) != nil) {
		p.Say(Say{Is: "over", Why: "setup"})
		return
	}
	number := m[1]
	p.Say(Say{Is: "looking"})
	// This network first: then nobody else learns anything
	here := s.Near
	if !Testing {
		ctx, cancel := context.WithCancel(context.Background())
		found := make(chan []string, 1)
		go func() { found <- near.Find(ctx, number) }()
		for here = nil; here == nil; {
			select {
			case here = <-found:
				if here == nil {
					here = []string{}
				}
			case i := <-in:
				if isEnd(i) {
					cancel()
					return
				}
			}
		}
		cancel()
	}
	addresses := make([]string, 0, 8)
	for _, n := range here {
		if near.Local(n) {
			addresses = append(addresses, "ws://"+n+"/v1")
		}
	}
	nearby := len(addresses)
	if s.Meeting != "" {
		addresses = append(addresses, s.Meeting)
	}
	why := "nobody"
	if len(addresses) == 0 {
		p.Say(Say{Is: "over", Why: why})
		return
	}
	for i, address := range addresses {
		h := &helping{p: p, log: log, in: in, over: make(chan string, 4), linked: make(chan struct{})}
		again, reason := h.try(address, number, s, i < nearby)
		if !again {
			if reason != "" {
				p.Say(Say{Is: "over", Why: reason})
			}
			return
		}
		if reason != "" {
			why = reason
		}
	}
	p.Say(Say{Is: "over", Why: why})
}

type helping struct {
	p      *Pipe
	log    func(string, ...any)
	in     <-chan input
	over   chan string
	linked chan struct{}

	pc *webrtc.PeerConnection
	mu sync.Mutex
	dc *webrtc.DataChannel
}

func (h *helping) end(why string) {
	select {
	case h.over <- why:
	default:
	}
}

// try goes to one place. again: nobody was there, the next place may have them.
func (h *helping) try(address, number string, s Start, near bool) (again bool, why string) {
	side := proof.NewSide()
	ex := proof.New(s.Code, side)
	box, err := mailbox.New(address, side, number, nil, h.log)
	if err != nil {
		return true, "nobody"
	}
	if near {
		box.OneTry()
	}
	_ = box.Add("pake", ex.Start())
	mood := "errory"
	var once sync.Once
	closeBox := func() { once.Do(func() { box.Close(mood) }) }
	defer closeBox()

	wait := time.NewTimer(openWait)
	defer wait.Stop()
	opened, isOpen := box.Open(), false
	other := ""
	proved := false
	var offer []byte
	for offer == nil {
		select {
		case i := <-h.in:
			if isEnd(i) {
				mood = "lonely"
				return false, ""
			}
		case <-wait.C:
			mood = "lonely"
			switch {
			case other != "":
				return false, "lost"
			case isOpen || near:
				return true, "nobody"
			default:
				return true, "unreachable"
			}
		case <-opened:
			opened, isOpen = nil, true
			if other == "" {
				wait.Reset(nobodyWait)
			}
		case <-box.Done():
			switch {
			case other != "":
				return false, "lost"
			case errors.Is(box.Err(), mailbox.ErrCrowded):
				return false, "used"
			case near || errors.Is(box.Err(), mailbox.ErrNobody):
				return true, "nobody"
			case errors.Is(box.Err(), mailbox.ErrRefused):
				return true, "refused"
			default:
				return true, "unreachable"
			}
		case e := <-box.Events():
			if other == "" {
				other = e.Side
			}
			if e.Side != other {
				mood = "scary"
				return false, "wrong"
			}
			switch e.Phase {
			case "pake":
				if ex.Finish(e.Body) != nil {
					mood = "scary"
					return false, "wrong"
				}
				sealed, err := ex.Seal("version", version(s.Name))
				if err != nil || box.Add("version", sealed) != nil {
					return false, "lost"
				}
				wait.Reset(proofWait)
			case "version":
				plain, err := ex.Open(other, "version", e.Body)
				name, ok := readVersion(plain)
				if err != nil || !ok {
					mood = "scary"
					return false, "wrong"
				}
				proved = true
				wait.Reset(detailWait)
				h.p.Say(Say{Is: "proved", Name: name, Near: near})
			case "0":
				plain, err := ex.Open(other, "0", e.Body)
				if err != nil || !proved {
					mood = "scary"
					return false, "wrong"
				}
				offer = plain
			default:
				return false, "lost"
			}
		}
	}

	pc, closeMux, err := newPeer(engineSetup{finder: s.Finder, loopback: Testing})
	if err != nil {
		h.log("no connection: %v", err)
		return false, "blocked"
	}
	defer closeMux()
	defer pc.Close()
	h.pc = pc
	h.prepare()
	err = guarded(func() error {
		d, err := readDetails(offer, webrtc.SDPTypeOffer)
		if err != nil {
			return err
		}
		if err := pc.SetRemoteDescription(d); err != nil {
			return err
		}
		answer, err := pc.CreateAnswer(nil)
		if err != nil {
			return err
		}
		enough, err := search(pc, answer, !near && s.Finder != "")
		if err != nil {
			return err
		}
		<-enough
		note, err := described(pc, extraAddress(s.Extra))
		if err != nil {
			return err
		}
		if note, err = ex.Seal("0", note); err != nil {
			return err
		}
		return box.Add("0", note)
	})
	if err != nil {
		h.log("no connection: %v", err)
		return false, "blocked"
	}
	wait.Reset(linkWait + 5*time.Second)
	for linked := false; !linked; {
		select {
		case i := <-h.in:
			if isEnd(i) {
				return false, ""
			}
		case <-wait.C:
			return false, "blocked"
		case why := <-h.over:
			if why == "lost" {
				why = "blocked"
			}
			return false, why
		case <-h.linked:
			linked = true
		}
	}
	mood = "happy"
	go closeBox()
	ex.Forget()
	h.p.Say(Say{Is: "linked", Near: near})
	for {
		select {
		case i := <-h.in:
			if i.err != nil || isEnd(i) {
				h.send(&wire.Message{T: "bye"})
				time.Sleep(150 * time.Millisecond)
				return false, "end"
			}
			h.take(i)
		case why := <-h.over:
			return false, why
		}
	}
}

func (h *helping) prepare() {
	var meter = wire.Meter{PerSecond: 60, Burst: 200, Rubbish: 20}
	var once, first sync.Once
	h.pc.OnDataChannel(func(d *webrtc.DataChannel) {
		mine := false
		first.Do(func() { mine = d.Label() == channelName })
		if !mine {
			_ = d.Close()
			return
		}
		h.mu.Lock()
		h.dc = d
		h.mu.Unlock()
		d.OnOpen(func() { once.Do(func() { close(h.linked) }) })
		d.OnClose(func() { h.end("lost") })
		d.OnMessage(func(m webrtc.DataChannelMessage) {
			if !m.IsString || !meter.Take(1, time.Now()) {
				if meter.Bad() {
					h.end("rubbish")
				}
				return
			}
			msg, err := wire.Parse(m.Data, wire.Helped)
			if err != nil {
				if meter.Bad() {
					h.end("rubbish")
				}
				return
			}
			if msg.T == "bye" {
				h.end("bye")
				return
			}
			h.p.Say(Say{Is: "said", M: msg})
		})
	})
	h.pc.OnTrack(h.watch)
	h.pc.OnConnectionStateChange(func(s webrtc.PeerConnectionState) {
		switch s {
		case webrtc.PeerConnectionStateFailed, webrtc.PeerConnectionStateClosed:
			h.end("lost")
		case webrtc.PeerConnectionStateDisconnected:
			h.p.Say(Say{Is: "shaky"})
		case webrtc.PeerConnectionStateConnected:
			h.p.Say(Say{Is: "steady"})
		}
	})
}

// The picture: put together again from its pieces, for the viewer, which
// unpacks it in a place of its own without files or network
func (h *helping) watch(t *webrtc.TrackRemote, _ *webrtc.RTPReceiver) {
	if t.Codec().MimeType != webrtc.MimeTypeVP8 {
		return
	}
	defer func() { _ = recover() }()
	builder := samplebuilder.New(256, &codecs.VP8Packet{}, 90000)
	needKey := true
	var asked time.Time
	ask := func() {
		if time.Since(asked) > time.Second {
			asked = time.Now()
			_ = h.pc.WriteRTCP([]rtcp.Packet{&rtcp.PictureLossIndication{MediaSSRC: uint32(t.SSRC())}})
		}
	}
	ask()
	for {
		packet, _, err := t.ReadRTP()
		if err != nil {
			return
		}
		builder.Push(packet)
		for s := builder.Pop(); s != nil; s = builder.Pop() {
			if len(s.Data) == 0 || len(s.Data) > maxVideo-4 {
				continue
			}
			if s.PrevDroppedPackets > 0 {
				needKey = true
			}
			key := s.Data[0]&1 == 0
			if needKey && !key {
				ask()
				continue
			}
			needKey = false
			out := make([]byte, 4+len(s.Data))
			binary.LittleEndian.PutUint32(out, s.PacketTimestamp/90)
			copy(out[4:], s.Data)
			_ = h.p.Write(KindVideo, out)
		}
	}
}

func (h *helping) take(i input) {
	switch i.kind {
	case KindJSON:
		var c command
		if json.Unmarshal(i.body, &c) == nil && c.Do == "say" && c.M != nil {
			h.send(c.M)
		}
	case KindFile:
		h.mu.Lock()
		dc := h.dc
		h.mu.Unlock()
		if dc == nil || len(i.body) == 0 || len(i.body) > wire.MaxChunk {
			return
		}
		// Not faster than it leaves: the parent waits on the pipe meanwhile
		for n := 0; dc.BufferedAmount() > 1<<20 && n < 3000; n++ {
			time.Sleep(10 * time.Millisecond)
		}
		_ = dc.Send(i.body)
	}
}

func (h *helping) send(m *wire.Message) {
	raw, err := wire.Encode(m, wire.Friend)
	if err != nil {
		h.log("the window's message isn't one: %.40s", m.T)
		return
	}
	h.mu.Lock()
	dc := h.dc
	h.mu.Unlock()
	if dc != nil {
		_ = dc.SendText(string(raw))
	}
}

// Tidy closes the mailbox of a line that crashed.
func Tidy(address, side, number, box string, log func(string, ...any)) error {
	return mailbox.Tidy(address, side, number, box, log)
}

// Run reads what to do and does it, once.
func Run(p *Pipe, log func(string, ...any)) {
	kind, body, err := p.Read()
	if err != nil || kind != KindJSON {
		return
	}
	var s Start
	if json.Unmarshal(body, &s) != nil {
		p.Say(Say{Is: "over", Why: "setup"})
		return
	}
	switch s.Do {
	case "host":
		Host(p, s, log)
	case "help":
		Helper(p, s, log)
	case "tidy":
		var t struct {
			Meeting, Side, Number, Mailbox string
		}
		if json.Unmarshal(body, &t) == nil {
			ctx, cancel := context.WithTimeout(context.Background(), 30*time.Second)
			defer cancel()
			done := make(chan error, 1)
			go func() { done <- Tidy(t.Meeting, t.Side, t.Number, t.Mailbox, log) }()
			select {
			case err := <-done:
				if err != nil {
					log("the old mailbox: %v", err)
				}
			case <-ctx.Done():
			}
		}
	default:
		p.Say(Say{Is: "over", Why: "setup"})
	}
}
