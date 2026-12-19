// SPDX-License-Identifier: GPL-3.0-or-later
package visit

import (
	"context"
	"crypto/rand"
	"encoding/binary"
	"encoding/json"
	"errors"
	"io"
	"math/big"
	"net"
	"regexp"
	"strconv"
	"sync"
	"time"

	"ferrix.local/friend/mailbox"
	"ferrix.local/friend/near"
	"ferrix.local/friend/proof"
	"ferrix.local/friend/wire"
	"github.com/pion/rtcp"
	"github.com/pion/webrtc/v3"
	"github.com/pion/webrtc/v3/pkg/media"
)

func init() { mailbox.AppID = proof.AppID }

// Start is what the parent says first.
type Start struct {
	Do       string   `json:"do"`
	Pictures string   `json:"pictures"` // the side that's helped: teapot-lantern-anchor
	Code     string   `json:"code"`     // the friend: the whole code
	Name     string   `json:"name"`
	Meeting  string   `json:"meeting"` // the meeting point ("": same network only)
	Finder   string   `json:"finder"`  // STUN, host:port
	Near     []string `json:"near"`    // tests: where to look on this network, instead of asking it
	Lan      bool     `json:"lan"`     // helped: be there for the same network too
	Port     int      `json:"port"`    // helped: the port for that (TCP and UDP)
	Seconds  int      `json:"seconds"` // how long the code lives
	Extra    string   `json:"extra"`   // tests (Testing)
}

// Testing lets loopback addresses in: never in what's installed.
var Testing = false

// TestExtra is one more address of this computer (IP:PORT) for such a build: a
// test machine behind QEMU's network, which this computer reaches another way.
var TestExtra = ""

var pictures = regexp.MustCompile(`^[a-z0-9]{2,16}-[a-z0-9]{2,16}-[a-z0-9]{2,16}$`)
var wholeCode = regexp.MustCompile(`^([0-9]{1,6})-[a-z0-9]{2,16}-[a-z0-9]{2,16}-[a-z0-9]{2,16}$`)

// What the line tells its parent
type Say struct {
	Is      string        `json:"is"`
	Number  string        `json:"number,omitempty"`
	Far     *bool         `json:"far,omitempty"`
	Why     string        `json:"why,omitempty"`
	Name    string        `json:"name,omitempty"`
	M       *wire.Message `json:"m,omitempty"`
	Side    string        `json:"side,omitempty"`
	Mailbox string        `json:"mailbox,omitempty"`
	Kbps    int           `json:"kbps,omitempty"`
	Near    bool          `json:"near,omitempty"`
}

type command struct {
	Do string        `json:"do"`
	M  *wire.Message `json:"m"`
}

type versions struct {
	App struct {
		Ferrix int    `json:"ferrix-help"`
		Name   string `json:"name"`
	} `json:"app_versions"`
}

func version(name string) []byte {
	var v versions
	v.App.Ferrix, v.App.Name = 1, name
	raw, _ := json.Marshal(v)
	return raw
}

func readVersion(raw []byte) (string, bool) {
	var v versions
	if len(raw) > 4096 || json.Unmarshal(raw, &v) != nil || v.App.Ferrix < 1 || !wire.Name(v.App.Name) {
		return "", false
	}
	return v.App.Name, true
}

type lane struct {
	place mailbox.Place
	ex    *proof.Exchange
	side  string
	far   bool
}

// input is what the parent sends, read in one place
type input struct {
	kind byte
	body []byte
	err  error
}

func reader(p *Pipe) <-chan input {
	ch := make(chan input, 8)
	go func() {
		<-p.gone
		ch <- input{err: io.EOF}
	}()
	go func() {
		for {
			k, b, err := p.Read()
			ch <- input{k, b, err}
			if err != nil {
				return
			}
		}
	}()
	return ch
}

func isEnd(in input) bool {
	if in.err != nil {
		return true
	}
	var c command
	return in.kind == KindJSON && json.Unmarshal(in.body, &c) == nil && c.Do == "end"
}

// How long the line waits at each step
var (
	numberWait = 9 * time.Second  // the meeting point's number, before it's the same network only…
	numberSlow = 31 * time.Second // …and as long again while it's there, but slow
	proofWait  = 40 * time.Second // after somebody knocked
	detailWait = 45 * time.Second
	linkWait   = 25 * time.Second
)

// Host is the side that is helped. It returns when the visit is over.
func Host(p *Pipe, s Start, log func(string, ...any)) {
	in := reader(p)
	if !pictures.MatchString(s.Pictures) || !wire.Name(s.Name) || !Finder(s.Finder) || (s.Meeting == "" && !s.Lan) ||
		(s.Meeting != "" && mailbox.Address(s.Meeting) != nil) || s.Port < 0 || s.Port > 65535 {
		p.Say(Say{Is: "over", Why: "setup"})
		return
	}
	life := time.Duration(min(max(s.Seconds, 1), 600)) * time.Second
	expire := time.NewTimer(life)
	defer expire.Stop()

	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	var lanes []*lane
	closeAll := func(mood string) {
		var wg sync.WaitGroup
		for _, l := range lanes {
			wg.Add(1)
			go func(l *lane) { defer wg.Done(); l.place.Close(mood) }(l)
		}
		wg.Wait()
	}

	var lobby *mailbox.Lobby
	if s.Lan {
		if l, err := net.Listen("tcp", ":"+strconv.Itoa(s.Port)); err == nil {
			side := proof.NewSide()
			lobby = mailbox.Listen(l, side, log)
			lanes = append(lanes, &lane{place: lobby, side: side})
		} else {
			log("no door for this network: %v", err)
		}
	}
	far, why := false, "off"
	number := ""
	if s.Meeting != "" {
		side := proof.NewSide()
		box, err := mailbox.New(s.Meeting, side, "", func(n, id string) { p.Say(Say{Is: "mailbox", Number: n, Side: side, Mailbox: id}) }, log)
		if err != nil {
			why = "setup"
		} else {
			l := &lane{place: box, side: side, far: true}
			got := make(chan string, 1)
			bad := make(chan error, 1)
			go func() {
				c, stop := context.WithTimeout(ctx, numberWait)
				n, err := box.Number(c)
				stop()
				if errors.Is(err, context.DeadlineExceeded) && box.Trying() {
					c, stop = context.WithTimeout(ctx, numberSlow)
					n, err = box.Number(c)
					stop()
				}
				if err != nil {
					bad <- err
				} else {
					got <- n
				}
			}()
		waiting:
			for {
				select {
				case number = <-got:
					far, why = true, ""
					lanes = append(lanes, l)
					break waiting
				case err := <-bad:
					why = "unreachable"
					if errors.Is(err, mailbox.ErrRefused) {
						why = "refused"
					}
					box.Close("errory")
					break waiting
				case i := <-in:
					if isEnd(i) {
						lanes = append(lanes, l)
						closeAll("lonely")
						return
					}
				}
			}
		}
	}
	if len(lanes) == 0 {
		p.Say(Say{Is: "over", Why: why})
		return
	}
	if number == "" {
		n, _ := rand.Int(rand.Reader, big.NewInt(99))
		number = strconv.Itoa(int(n.Int64()) + 1)
	}
	code := number + "-" + s.Pictures
	var here *lane // the way the friend came
	type arrival struct {
		l *lane
		e mailbox.Event
	}
	arrivals := make(chan arrival)
	lost := make(chan *lane, len(lanes))
	for _, l := range lanes {
		l.ex = proof.New(code, l.side)
		if lobby != nil && l.place == mailbox.Place(lobby) {
			lobby.SetNumber(number)
		}
		_ = l.place.Add("pake", l.ex.Start())
		go func(l *lane) {
			for {
				select {
				case e := <-l.place.Events():
					select {
					case arrivals <- arrival{l, e}:
					case <-ctx.Done():
						return
					}
				case <-l.place.Done():
					select {
					case lost <- l:
					case <-ctx.Done():
					}
					return
				case <-ctx.Done():
					return
				}
			}
		}(l)
	}
	answering, quiet := context.WithCancel(ctx)
	defer quiet()
	if lobby != nil {
		go func() {
			if err := near.Answer(answering, number, s.Port); err != nil {
				log("this network can't be asked for the number: %v", err)
			}
		}()
	}
	p.Say(Say{Is: "code", Number: number, Far: &far, Why: why, Near: lobby != nil})

	// The direct connection is made ready as soon as somebody knocks, while they show that they
	// know the code: the search for this computer's addresses takes a moment. Its details go right
	// behind the name, sealed with the key that only the right code gives: to anybody else they
	// say nothing.
	var made *offering
	var making chan offering
	defer func() {
		if making != nil {
			go func() { o := <-making; o.close() }()
		} else if made != nil {
			made.close()
		}
	}()
	keyed, told := false, false
	var toldErr error
	tell := func() {
		if told || !keyed || made == nil {
			return
		}
		told = true
		if toldErr = made.err; toldErr != nil {
			return
		}
		note, err := here.ex.Seal("0", made.note)
		if err == nil {
			err = here.place.Add("0", note)
		}
		toldErr = err
	}

	// ---- somebody comes: one try, over one of the ways ----
	var other string
	var proveBy <-chan time.Time
	var early []mailbox.Event
	for proved := false; !proved; {
		select {
		case i := <-in:
			if isEnd(i) {
				closeAll("lonely")
				return
			}
		case <-expire.C:
			closeAll("lonely")
			p.Say(Say{Is: "over", Why: "expired"})
			return
		case o := <-making:
			made, making = &o, nil
			tell()
		case <-proveBy:
			// Knocked, but never showed that they know the code: that was the try
			closeAll("scary")
			p.Say(Say{Is: "over", Why: "wrong"})
			return
		case l := <-lost:
			if here == l || (here == nil && errors.Is(l.place.Err(), mailbox.ErrCrowded)) {
				closeAll("scary")
				p.Say(Say{Is: "over", Why: "wrong"})
				return
			}
			if here != nil {
				continue
			}
			left := lanes[:0]
			for _, x := range lanes {
				if x != l {
					left = append(left, x)
				}
			}
			lanes = left
			if l.far {
				far = false
				p.Say(Say{Is: "far", Far: &far, Why: "unreachable"})
			}
			if len(lanes) == 0 {
				p.Say(Say{Is: "over", Why: "unreachable"})
				return
			}
		case a := <-arrivals:
			if here != nil && a.l != here {
				continue
			}
			if here == nil {
				here, other = a.l, a.e.Side
				quiet()
				proveBy = time.After(proofWait)
				for _, l := range lanes {
					if l != here {
						go l.place.Close("lonely")
					}
				}
				lanes = []*lane{here}
				p.Say(Say{Is: "knock"})
				making = make(chan offering, 1)
				go func(to chan offering, far bool) {
					to <- makeOffer(p, in, log, engineSetup{port: s.Port, finder: s.Finder, loopback: Testing, extra: extraAddress(s.Extra), far: far})
				}(making, here.far)
			}
			if a.e.Side != other {
				closeAll("scary")
				p.Say(Say{Is: "over", Why: "wrong"})
				return
			}
			right := true
			switch a.e.Phase {
			case "pake":
				if here.ex.Finish(a.e.Body) != nil {
					right = false
					break
				}
				sealed, err := here.ex.Seal("version", version(s.Name))
				if err != nil || here.place.Add("version", sealed) != nil {
					right = false
					break
				}
				keyed = true
				tell()
			case "version":
				plain, err := here.ex.Open(other, "version", a.e.Body)
				name, ok := readVersion(plain)
				if err != nil || !ok {
					right = false
					break
				}
				proved = true
				p.Say(Say{Is: "proved", Name: name, Near: !here.far})
			default:
				early = append(early, a.e)
				right = len(early) < 4
			}
			if !right {
				closeAll("scary")
				p.Say(Say{Is: "over", Why: "wrong"})
				return
			}
		}
	}
	expire.Stop()

	// ---- the direct connection ----
	fail := func(why string) {
		closeAll("errory")
		p.Say(Say{Is: "over", Why: why})
	}
	for making != nil {
		select {
		case o := <-making:
			made, making = &o, nil
			tell()
		case i := <-in:
			if isEnd(i) {
				closeAll("errory")
				return
			}
		}
	}
	if toldErr != nil {
		log("no connection: %v", toldErr)
		fail("blocked")
		return
	}
	v := made.v
	pc := v.pc
	answered := func(e mailbox.Event) error {
		if e.Side != other || e.Phase != "0" {
			return errBlocked
		}
		plain, err := here.ex.Open(other, "0", e.Body)
		if err != nil {
			return err
		}
		return guarded(func() error {
			d, err := readDetails(plain, webrtc.SDPTypeAnswer)
			if err != nil {
				return err
			}
			return pc.SetRemoteDescription(d)
		})
	}
	for _, e := range early {
		if answered(e) != nil {
			fail("blocked")
			return
		}
	}
	patience := time.NewTimer(detailWait)
	defer patience.Stop()
	for linked := false; !linked; {
		select {
		case i := <-in:
			if isEnd(i) {
				closeAll("errory")
				return
			}
			v.take(i)
		case a := <-arrivals:
			if a.l != here {
				continue
			}
			if err := answered(a.e); err != nil {
				log("the friend's details: %v", err)
				fail("blocked")
				return
			}
			patience.Reset(linkWait)
		case l := <-lost:
			if l == here && pc.RemoteDescription() == nil {
				p.Say(Say{Is: "over", Why: "lost"})
				return
			}
		case <-patience.C:
			fail("blocked")
			return
		case why := <-v.over:
			if why == "lost" {
				why = "blocked"
			}
			fail(why)
			return
		case <-v.linked:
			linked = true
		}
	}
	// They have each other: the meeting point isn't needed any more
	go closeAll("happy")
	here.ex.Forget()
	p.Say(Say{Is: "linked", Near: !here.far})
	v.run()
	done := make(chan struct{})
	go func() { closeAll("happy"); close(done) }()
	select {
	case <-done:
	case <-time.After(5 * time.Second):
	}
}

func extraAddress(extra string) string {
	if Testing && extra == "" {
		extra = TestExtra
	}
	if Testing {
		return extra
	}
	return ""
}

// ---- while they are connected ----------------------------------------------------

type hosting struct {
	p      *Pipe
	log    func(string, ...any)
	pc     *webrtc.PeerConnection
	in     <-chan input
	over   chan string
	linked chan struct{}

	mu       sync.Mutex
	dc       *webrtc.DataChannel
	track    *webrtc.TrackLocalStaticSample
	may      string // no (not let in yet), see, point, use
	paused   bool
	meter    wire.Meter
	bytes    wire.Meter
	file     *wire.Message
	left     int64
	lastPts  uint32
	lastKey  time.Time
	rate     int
	rateAt   time.Time
	calmFrom time.Time
}

// offering is a connection that's ready to be offered, and its details
type offering struct {
	v        *hosting
	closeMux func()
	note     []byte
	err      error
}

func (o *offering) close() {
	if o.v != nil {
		_ = o.v.pc.Close()
		o.closeMux()
	}
}

func makeOffer(p *Pipe, in <-chan input, log func(string, ...any), s engineSetup) (o offering) {
	pc, closeMux, err := newPeer(s)
	if err != nil {
		return offering{err: err}
	}
	o.closeMux = closeMux
	o.v = &hosting{p: p, log: log, pc: pc, in: in, may: "no", meter: wire.Meter{PerSecond: 120, Burst: 240, Rubbish: 20},
		bytes: wire.Meter{PerSecond: 12 << 20, Burst: 24 << 20}, over: make(chan string, 4), linked: make(chan struct{})}
	o.err = guarded(func() error {
		if err := o.v.prepare(); err != nil {
			return err
		}
		offer, err := pc.CreateOffer(nil)
		if err != nil {
			return err
		}
		enough, err := search(pc, offer, s.far && s.finder != "")
		if err != nil {
			return err
		}
		<-enough
		o.note, err = described(pc, s.extra)
		return err
	})
	return o
}

func (v *hosting) end(why string) {
	select {
	case v.over <- why:
	default:
	}
}

func (v *hosting) prepare() error {
	track, err := webrtc.NewTrackLocalStaticSample(webrtc.RTPCodecCapability{MimeType: webrtc.MimeTypeVP8, ClockRate: 90000}, "screen", "ferrix")
	if err != nil {
		return err
	}
	v.track = track
	sender, err := v.pc.AddTransceiverFromTrack(track, webrtc.RTPTransceiverInit{Direction: webrtc.RTPTransceiverDirectionSendonly})
	if err != nil {
		return err
	}
	go v.feedback(sender.Sender())
	ordered := true
	dc, err := v.pc.CreateDataChannel(channelName, &webrtc.DataChannelInit{Ordered: &ordered})
	if err != nil {
		return err
	}
	v.dc = dc
	var once sync.Once
	dc.OnOpen(func() { once.Do(func() { close(v.linked) }) })
	dc.OnMessage(v.heard)
	dc.OnClose(func() { v.end("lost") })
	v.pc.OnDataChannel(func(d *webrtc.DataChannel) { _ = d.Close() }) // ours is the only one
	v.pc.OnTrack(func(t *webrtc.TrackRemote, r *webrtc.RTPReceiver) { _ = r.Stop() })
	v.pc.OnConnectionStateChange(func(s webrtc.PeerConnectionState) {
		switch s {
		case webrtc.PeerConnectionStateFailed, webrtc.PeerConnectionStateClosed:
			v.end("lost")
		case webrtc.PeerConnectionStateDisconnected:
			v.p.Say(Say{Is: "shaky"})
		case webrtc.PeerConnectionStateConnected:
			v.p.Say(Say{Is: "steady"})
		}
	})
	return nil
}

// What the friend says. Nothing is heard before they are let in, but goodbye.
func (v *hosting) heard(m webrtc.DataChannelMessage) {
	v.mu.Lock()
	defer v.mu.Unlock()
	now := time.Now()
	if !m.IsString {
		if v.file == nil || int64(len(m.Data)) > v.left || len(m.Data) > wire.MaxChunk || len(m.Data) == 0 || !v.bytes.Take(float64(len(m.Data)), now) {
			v.file = nil
			v.bad()
			return
		}
		v.left -= int64(len(m.Data))
		_ = v.p.Write(KindFile, m.Data)
		return
	}
	if !v.meter.Take(1, now) {
		v.bad()
		return
	}
	msg, err := wire.Parse(m.Data, wire.Friend)
	if err != nil {
		v.bad()
		return
	}
	if msg.T == "bye" {
		v.end("bye")
		return
	}
	if v.may == "no" {
		return
	}
	switch msg.T {
	case "at", "away", "draw", "ring", "note", "clear":
		if v.may == "see" || v.paused {
			return
		}
	case "move", "button", "wheel", "key":
		if v.may != "use" || v.paused {
			return // (on its way when it was taken back)
		}
	case "look":
		v.freshPicture()
		return
	case "file":
		if v.file != nil {
			v.bad()
			return
		}
	case "file-end":
		if v.file == nil || *v.file.ID != *msg.ID || v.left != 0 {
			v.file = nil
			v.bad()
			return
		}
		v.file = nil
	case "file-off":
		v.file = nil
	}
	v.p.Say(Say{Is: "said", M: msg})
}

func (v *hosting) bad() {
	if v.meter.Bad() {
		v.log("the other side keeps sending what isn't ours")
		v.end("rubbish")
	}
}

func (v *hosting) freshPicture() {
	if time.Since(v.lastKey) > 900*time.Millisecond {
		v.lastKey = time.Now()
		v.p.Say(Say{Is: "key"})
	}
}

// What the parent says: messages for the friend, pictures, the end
func (v *hosting) take(i input) {
	switch {
	case i.err != nil:
		// The desktop is gone, without a goodbye. The friend's side is told by closing what
		// they talk over, or it would wait before a picture that stands still
		v.mu.Lock()
		dc := v.dc
		v.mu.Unlock()
		if dc != nil {
			_ = dc.Close()
		}
		v.end("end")
	case i.kind == KindVideo:
		v.picture(i.body)
	case i.kind == KindJSON:
		var c command
		if json.Unmarshal(i.body, &c) != nil {
			return
		}
		switch c.Do {
		case "end":
			v.say(&wire.Message{T: "bye"})
			v.end("end")
		case "say":
			if c.M != nil {
				v.say(c.M)
			}
		}
	}
}

func (v *hosting) say(m *wire.Message) {
	raw, err := wire.Encode(m, wire.Helped)
	if err != nil {
		v.log("the desktop's message isn't one: %.40s", m.T)
		return
	}
	v.mu.Lock()
	switch m.T {
	case "hello", "may":
		if m.May != "no" { // ("no" answers a question; what they may stays as it was)
			v.may = m.May
		}
	case "paused":
		v.paused = *m.On
	}
	dc := v.dc
	v.mu.Unlock()
	_ = dc.SendText(string(raw))
}

// Files are opened by the parent's yes
func (v *hosting) fileYes(id int, size int64) {
	v.mu.Lock()
	defer v.mu.Unlock()
	v.file, v.left = &wire.Message{T: "file", ID: &id}, size
}

func (v *hosting) picture(b []byte) {
	v.mu.Lock()
	defer v.mu.Unlock()
	if len(b) < 5 || v.may == "no" || v.paused {
		return
	}
	pts := binary.LittleEndian.Uint32(b)
	d := time.Duration(pts-v.lastPts) * time.Millisecond
	if v.lastPts == 0 || d <= 0 || d > 5*time.Second {
		d = 66 * time.Millisecond
	}
	v.lastPts = pts
	_ = v.track.WriteSample(media.Sample{Data: b[4:], Duration: d})
}

// The friend's computer says how the picture arrives
func (v *hosting) feedback(s *webrtc.RTPSender) {
	v.mu.Lock()
	v.rate, v.rateAt, v.calmFrom = rates[0], time.Now(), time.Now()
	v.mu.Unlock()
	for {
		packets, _, err := s.ReadRTCP()
		if err != nil {
			return
		}
		v.mu.Lock()
		for _, p := range packets {
			switch r := p.(type) {
			case *rtcp.PictureLossIndication, *rtcp.FullIntraRequest:
				v.freshPicture()
			case *rtcp.ReceiverReport:
				for _, one := range r.Reports {
					v.adapt(float64(one.FractionLost)/256, time.Now())
				}
			}
		}
		v.mu.Unlock()
	}
}

// The picture's bytes a second, best first: less when much gets lost, more
// again after a quiet while
var rates = []int{2500, 1300, 650, 300}

func (v *hosting) adapt(loss float64, now time.Time) {
	i := 0
	for i < len(rates)-1 && rates[i] != v.rate {
		i++
	}
	if loss > 0.02 {
		v.calmFrom = now
	}
	switch {
	case loss > 0.08 && i < len(rates)-1 && now.Sub(v.rateAt) > 6*time.Second:
		i++
	case loss <= 0.02 && i > 0 && now.Sub(v.calmFrom) > 30*time.Second && now.Sub(v.rateAt) > 30*time.Second:
		i--
	default:
		return
	}
	v.rate, v.rateAt = rates[i], now
	v.p.Say(Say{Is: "rate", Kbps: v.rate})
}

func (v *hosting) run() {
	for {
		select {
		case i := <-v.in:
			if i.err == nil && i.kind == KindJSON {
				// "file-yes" carries the size for the line alone
				var c struct {
					Do  string `json:"do"`
					ID  int    `json:"id"`
					Len int64  `json:"len"`
				}
				if json.Unmarshal(i.body, &c) == nil && c.Do == "file-yes" {
					if c.Len > 0 && c.Len <= wire.MaxFile {
						v.fileYes(c.ID, c.Len)
						v.say(&wire.Message{T: "file-yes", ID: &c.ID})
					}
					continue
				}
			}
			v.take(i)
		case why := <-v.over:
			if why == "end" {
				time.Sleep(150 * time.Millisecond) // the goodbye goes first
			}
			v.p.Say(Say{Is: "over", Why: why})
			return
		}
	}
}
