// SPDX-License-Identifier: GPL-3.0-or-later
package visit

import (
	"bytes"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"net"
	"strings"
	"testing"
	"time"

	"ferrix.local/friend/localmailbox"
	"ferrix.local/friend/mailbox"
	"ferrix.local/friend/proof"
	"ferrix.local/friend/wire"
	"github.com/pion/stun"
	"github.com/pion/webrtc/v3"
)

func init() { Testing = true }

// side plays a line's parent.
type side struct {
	t     *testing.T
	p     *Pipe
	kill  func()
	said  chan Say
	video chan []byte
	file  chan []byte
	done  chan struct{}
}

func start(t *testing.T, s any) *side {
	t.Helper()
	inR, inW := io.Pipe()
	outR, outW := io.Pipe()
	x := &side{t: t, p: NewPipe(outR, inW), kill: func() { _ = inW.Close() }, said: make(chan Say, 100), video: make(chan []byte, 100), file: make(chan []byte, 1000), done: make(chan struct{})}
	go func() {
		Run(NewPipe(inR, outW), logTo(t))
		close(x.done)
		_ = outW.Close()
		go io.Copy(io.Discard, inR)
	}()
	raw, _ := json.Marshal(s)
	who := strings.SplitN(string(raw), ",", 2)[0]
	go func() {
		for {
			k, b, err := x.p.Read()
			if err != nil {
				close(x.said)
				return
			}
			switch k {
			case KindJSON:
				var m Say
				if err := json.Unmarshal(b, &m); err != nil {
					t.Error(err)
				}
				if testing.Verbose() {
					t.Logf("%s says %s", who, b)
				}
				x.said <- m
			case KindVideo:
				x.video <- b
			case KindFile:
				x.file <- b
			}
		}
	}()
	if err := x.p.Write(KindJSON, raw); err != nil {
		t.Fatal(err)
	}
	return x
}

func (x *side) until(is string, within time.Duration) Say {
	x.t.Helper()
	late := time.After(within)
	for {
		select {
		case m, ok := <-x.said:
			if !ok {
				x.t.Fatalf("ended without %q", is)
			}
			if m.Is == is {
				return m
			}
			if m.Is == "over" {
				x.t.Fatalf("over (%s) instead of %q", m.Why, is)
			}
		case <-late:
			x.t.Fatalf("no %q", is)
		}
	}
}

func (x *side) tell(v any) { raw, _ := json.Marshal(v); _ = x.p.Write(KindJSON, raw) }
func (x *side) say(s string) {
	_ = x.p.Write(KindJSON, []byte(`{"do":"say","m":`+s+`}`))
}
func (x *side) heard(t string, within time.Duration) *wire.Message {
	x.t.Helper()
	for end := time.Now().Add(within); ; {
		m := x.until("said", time.Until(end))
		if m.M.T == t {
			return m.M
		}
	}
}
func (x *side) quiet(d time.Duration) {
	x.t.Helper()
	select {
	case m := <-x.said:
		raw, _ := json.Marshal(m)
		x.t.Fatalf("unexpected: %s", raw)
	case <-time.After(d):
	}
}
func (x *side) ended(within time.Duration) {
	x.t.Helper()
	select {
	case <-x.done:
	case <-time.After(within):
		x.t.Fatal("still there")
	}
}

const three = "teapot-lantern-anchor"

func server(t *testing.T) (*localmailbox.Server, string) {
	s := localmailbox.New()
	url := s.Start()
	t.Cleanup(s.Stop)
	return s, url
}

func host(url string) Start {
	return Start{Do: "host", Pictures: three, Name: "Anna", Meeting: url, Seconds: 600}
}
func friend(url, code string) Start {
	return Start{Do: "help", Code: code, Name: "Sam", Meeting: url}
}

// The promises made to the people of the public server, held against what the
// server saw (CONTRACT.md, "Good manners").
func promises(t *testing.T, s *localmailbox.Server, boxes int, moods string) {
	t.Helper()
	var a localmailbox.Account
	for i := 0; i < 50; i++ {
		if a = s.Account(); a.Mailboxes == 0 && a.Nameplates == 0 {
			break
		}
		time.Sleep(50 * time.Millisecond)
	}
	if a.Mailboxes != 0 || a.Nameplates != 0 {
		t.Errorf("left behind: %+v", a)
	}
	if a.Opened != boxes || a.Allocations != boxes {
		t.Errorf("%d mailboxes for %d visits", a.Opened, boxes)
	}
	if a.Adds > 6 || a.Bytes > 40000 || a.LargestBody > 2*mailbox.MaxBody {
		t.Errorf("too much: %d messages, %d bytes, largest %d", a.Adds, a.Bytes, a.LargestBody)
	}
	for _, p := range a.Phases {
		if p != "pake" && p != "version" && p != "0" {
			t.Errorf("an unknown message: %s", p)
		}
	}
	for _, app := range a.Apps {
		if app != proof.AppID || strings.Contains(app, "lothar") {
			t.Errorf("as %s", app)
		}
	}
	if got := strings.Join(a.Moods, " "); moods != "" && got != moods {
		t.Errorf("moods: %s", got)
	}
	t.Logf("the meeting point saw %d messages, %d bytes in all", a.Adds, a.Bytes)
}

func TestWholeVisit(t *testing.T) {
	s, url := server(t)
	anna := start(t, host(url))
	code := anna.until("code", 10*time.Second)
	if code.Number != "42" || code.Far == nil || !*code.Far {
		t.Fatalf("%+v", code)
	}
	began := time.Now()
	sam := start(t, friend(url, "42-"+three))
	if m := anna.until("proved", 10*time.Second); m.Name != "Sam" {
		t.Fatal(m)
	}
	if m := sam.until("proved", 10*time.Second); m.Name != "Anna" {
		t.Fatal(m)
	}
	anna.until("linked", 30*time.Second)
	sam.until("linked", 30*time.Second)
	t.Logf("connected after %v", time.Since(began))
	// The mailbox is closed as soon as they have each other, not at the end
	promises(t, s, 1, "happy happy")

	// Before they are let in: nothing is heard, nothing is seen
	sam.say(`{"t":"at","x":0.5,"y":0.5}`)
	sam.say(`{"t":"ask"}`)
	sam.say(`{"t":"button","n":1,"on":true}`)
	frame := func(key bool, n int) []byte {
		b := bytes.Repeat([]byte{0x31}, n)
		if key {
			b[0] = 0x30
		}
		return append([]byte{byte(n), 1, 0, 0}, b...)
	}
	_ = anna.p.Write(KindVideo, frame(true, 5000))
	anna.drain(400 * time.Millisecond)
	if len(sam.video) != 0 {
		t.Fatal("a picture before anybody was let in")
	}

	anna.say(`{"t":"hello","s":"Anna","may":"point"}`)
	if m := sam.heard("hello", 5*time.Second); *m.S != "Anna" || m.May != "point" {
		t.Fatal(m)
	}
	sam.say(`{"t":"at","x":0.25,"y":0.75}`)
	if m := anna.heard("at", 5*time.Second); *m.X != 0.25 || *m.Y != 0.75 {
		t.Fatal(m)
	}
	// Pointing isn't using
	sam.say(`{"t":"move","x":0.25,"y":0.75}`)
	sam.say(`{"t":"key","n":30,"on":true}`)
	sam.say(`{"t":"ask"}`)
	anna.heard("ask", 5*time.Second)
	// "No" to a question takes nothing away
	anna.say(`{"t":"may","may":"no"}`)
	if m := sam.heard("may", 5*time.Second); m.May != "no" {
		t.Fatal(m)
	}
	sam.say(`{"t":"ring","id":3,"x":0.5,"y":0.5}`)
	anna.heard("ring", 5*time.Second)
	sam.say(`{"t":"ask"}`)
	anna.heard("ask", 5*time.Second)
	anna.say(`{"t":"may","may":"use","len":600}`)
	sam.heard("may", 5*time.Second)
	sam.say(`{"t":"key","n":30,"on":true,"s":"a"}`)
	if m := anna.heard("key", 5*time.Second); *m.N != 30 {
		t.Fatal(m)
	}
	// Taken back: what's still on its way is dropped
	anna.say(`{"t":"may","may":"point"}`)
	sam.say(`{"t":"button","n":1,"on":true}`)
	sam.say(`{"t":"clear"}`)
	anna.heard("clear", 5*time.Second)

	// Pictures arrive whole and in order; the first is asked for
	sizes := map[int]bool{}
	for i := 0; i < 12; i++ {
		_ = anna.p.Write(KindVideo, frame(i == 0, 3000+i*400))
		time.Sleep(30 * time.Millisecond)
	}
	for late := time.After(5 * time.Second); len(sizes) < 8; {
		select {
		case b := <-sam.video:
			sizes[len(b)-4] = true
		case <-late:
			t.Fatalf("%d pictures came", len(sizes))
		}
	}
	// Paused: no picture leaves
	anna.say(`{"t":"paused","on":true}`)
	sam.heard("paused", 5*time.Second)
	time.Sleep(200 * time.Millisecond)
	for len(sam.video) > 0 {
		<-sam.video
	}
	for i := 0; i < 5; i++ {
		_ = anna.p.Write(KindVideo, frame(true, 9000))
	}
	sam.say(`{"t":"at","x":0.1,"y":0.1}`)
	time.Sleep(400 * time.Millisecond)
	for len(sam.video) > 0 {
		if b := <-sam.video; len(b) == 9004 {
			t.Fatal("a picture while paused")
		}
	}
	anna.say(`{"t":"paused","on":false}`)

	// A file, only after a yes
	sam.say(`{"t":"file","id":7,"s":"manual.pdf","len":40000}`)
	if m := anna.heard("file", 5*time.Second); *m.S != "manual.pdf" {
		t.Fatal(m)
	}
	anna.tell(map[string]any{"do": "file-yes", "id": 7, "len": 40000})
	sam.heard("file-yes", 5*time.Second)
	whole := bytes.Repeat([]byte("0123456789"), 4000)
	for i := 0; i < len(whole); i += wire.MaxChunk {
		_ = sam.p.Write(KindFile, whole[i:min(i+wire.MaxChunk, len(whole))])
	}
	sam.say(`{"t":"file-end","id":7}`)
	anna.heard("file-end", 5*time.Second)
	var got []byte
	for len(anna.file) > 0 {
		got = append(got, <-anna.file...)
	}
	if !bytes.Equal(got, whole) {
		t.Fatalf("%d bytes of the file", len(got))
	}

	anna.tell(map[string]any{"do": "end"})
	if m := sam.until("over", 5*time.Second); m.Why != "bye" {
		t.Fatal(m)
	}
	anna.ended(8 * time.Second)
	sam.ended(8 * time.Second)
	promises(t, s, 1, "happy happy")
}

// Reads what comes for a while; nothing of the friend's may be in it
func (x *side) drain(d time.Duration) {
	x.t.Helper()
	for late := time.After(d); ; {
		select {
		case m := <-x.said:
			if m.Is == "said" {
				x.t.Fatalf("heard %q before anybody was let in", m.M.T)
			}
		case <-late:
			return
		}
	}
}

func TestWrongCodeKillsIt(t *testing.T) {
	s, url := server(t)
	anna := start(t, host(url))
	anna.until("code", 10*time.Second)
	eve := start(t, friend(url, "42-teapot-lantern-apple"))
	if m := eve.until("over", 10*time.Second); m.Why != "wrong" {
		t.Fatal(m)
	}
	if m := anna.until("over", 10*time.Second); m.Why != "wrong" {
		t.Fatal(m)
	}
	anna.ended(6 * time.Second)
	// Too late with the right one
	sam := start(t, friend(url, "42-"+three))
	old := nobodyWait
	_ = old
	select {
	case m := <-sam.said:
		if m.Is != "looking" {
			t.Fatal(m)
		}
	case <-time.After(5 * time.Second):
	}
	time.Sleep(300 * time.Millisecond)
	if len(sam.said) > 0 {
		t.Fatal(<-sam.said)
	}
	sam.tell(map[string]any{"do": "end"})
	sam.ended(6 * time.Second)
	a := s.Account()
	if a.Moods[0] != "scary" || a.Moods[1] != "scary" || a.Mailboxes != 0 {
		t.Fatalf("%+v", a)
	}
}

// Somebody who only listens for the answer to their guess: that was a try too
func TestKnockAndSilence(t *testing.T) {
	defer func(d time.Duration) { proofWait = d }(proofWait)
	proofWait = 600 * time.Millisecond
	s, url := server(t)
	anna := start(t, host(url))
	anna.until("code", 10*time.Second)
	box, _ := mailbox.New(url, "eeeeeeeeee", "42", nil, logTo(t))
	_ = box.Add("pake", proof.New("42-apple-apple-apple", "eeeeeeeeee").Start())
	anna.until("knock", 5*time.Second)
	if m := anna.until("over", 5*time.Second); m.Why != "wrong" {
		t.Fatal(m)
	}
	box.Close("errory")
	promises(t, s, 1, "")
}

func TestExpired(t *testing.T) {
	s, url := server(t)
	h := host(url)
	h.Seconds = 1
	anna := start(t, h)
	anna.until("code", 10*time.Second)
	if m := anna.until("over", 5*time.Second); m.Why != "expired" {
		t.Fatal(m)
	}
	promises(t, s, 1, "lonely")
}

func TestCancelAndCrash(t *testing.T) {
	s, url := server(t)
	anna := start(t, host(url))
	anna.until("code", 10*time.Second)
	anna.tell(map[string]any{"do": "end"})
	anna.ended(6 * time.Second)
	promises(t, s, 1, "lonely")
	// Its parent crashed: the pipe is gone
	anna = start(t, host(url))
	box := anna.until("mailbox", 10*time.Second)
	anna.until("code", 10*time.Second)
	anna.kill()
	anna.ended(6 * time.Second)
	promises(t, s, 2, "lonely lonely")
	// The line itself crashed: the parent has the mailbox closed
	s2, url2 := server(t)
	left, _ := mailbox.New(url2, "aaaaaaaaaa", "", nil, logTo(t))
	_ = left
	time.Sleep(200 * time.Millisecond)
	if box.Side == "" || box.Mailbox == "" || box.Number == "" {
		t.Fatal(box)
	}
	a := s2.Account()
	if a.Mailboxes != 1 {
		t.Fatalf("%+v", a)
	}
	tidy := start(t, map[string]any{"do": "tidy", "meeting": url2, "side": "aaaaaaaaaa", "number": "42", "mailbox": boxName(s2)})
	tidy.ended(10 * time.Second)
	promises(t, s2, 1, "errory")
}

func boxName(*localmailbox.Server) string { return fmt.Sprintf("box%04d", 42*7) }

// The meeting point says no: the code works on this network, and says so
// The desktop goes down in the middle of a visit: the line hangs up at once, and the friend
// is told that it broke off, not left before a picture that stands still.
func TestDesktopGoesDown(t *testing.T) {
	for _, how := range []string{"the pipe ends", "the kernel says so"} {
		_, url := server(t)
		inR, inW := io.Pipe()
		outR, outW := io.Pipe()
		line, desk := NewPipe(inR, outW), NewPipe(outR, inW)
		done := make(chan struct{})
		go func() { Run(line, logTo(t)); close(done) }()
		raw, _ := json.Marshal(host(url))
		if err := desk.Write(KindJSON, raw); err != nil {
			t.Fatal(err)
		}
		heard := make(chan Say, 100)
		go func() {
			for {
				k, b, err := desk.Read()
				if err != nil {
					return
				}
				var m Say
				if k == KindJSON && json.Unmarshal(b, &m) == nil {
					heard <- m
				}
			}
		}()
		until := func(is string) {
			late := time.After(20 * time.Second)
			for {
				select {
				case m := <-heard:
					if m.Is == is {
						return
					}
				case <-late:
					t.Fatal("no " + is)
				}
			}
		}
		until("code")
		sam := start(t, friend(url, "42-"+three))
		until("linked")
		desk.Say(map[string]any{"do": "say", "m": map[string]any{"t": "hello", "s": "Anna", "may": "point"}})
		sam.until("linked", 20*time.Second)
		time.Sleep(300 * time.Millisecond)
		if how == "the pipe ends" {
			_ = inW.Close()
		} else {
			line.Gone()
			line.Gone()
		}
		if m := sam.until("over", 3*time.Second); m.Why != "lost" {
			t.Errorf("%s: %+v", how, m)
		}
		select {
		case <-done:
		case <-time.After(6 * time.Second):
			t.Errorf("%s, and the line goes on", how)
		}
		_ = inW.Close()
		_ = outW.Close()
		sam.ended(6 * time.Second)
	}
}

func TestRefused(t *testing.T) {
	s := localmailbox.New()
	s.Welcome = map[string]any{"error": "please stop"}
	url := s.Start()
	defer s.Stop()
	h := host(url)
	anna := start(t, h)
	if m := anna.until("over", 5*time.Second); m.Why != "refused" {
		t.Fatal(m)
	}
	h.Lan = true
	anna = start(t, h)
	m := anna.until("code", 5*time.Second)
	if *m.Far || m.Why != "refused" || !m.Near || m.Number == "" {
		t.Fatalf("%+v", m)
	}
	anna.tell(map[string]any{"do": "end"})
	anna.ended(6 * time.Second)
	time.Sleep(200 * time.Millisecond)
	if a := s.Account(); a.Connections != 2 || a.Adds != 0 || a.Opened != 0 {
		t.Fatalf("%+v", a)
	}
}

// The friend hears the same refusal, and "nobody" only where a mailbox was open
func TestHelperRefusedAndUnreachable(t *testing.T) {
	s := localmailbox.New()
	s.Welcome = map[string]any{"error": "please stop"}
	url := s.Start()
	h := map[string]any{"do": "help", "code": "42-apple-apple-apple", "name": "Sam", "meeting": url}
	if m := start(t, h).until("over", 10*time.Second); m.Why != "refused" {
		t.Fatal(m)
	}
	s.Stop()
	defer func(d time.Duration) { openWait = d }(openWait)
	openWait = 1500 * time.Millisecond
	if m := start(t, h).until("over", 10*time.Second); m.Why != "unreachable" {
		t.Fatal(m)
	}
}

// A number nobody has: Ferrix's own meeting point says so, and there's nothing to wait for
func TestNobodyAtOnce(t *testing.T) {
	s, url := server(t)
	s.SaysNobody = true
	from := time.Now()
	if m := start(t, friend(url, "43-"+three)).until("over", 5*time.Second); m.Why != "nobody" {
		t.Fatal(m)
	}
	t.Log("after ", time.Since(from))
	promises(t, s, 0, "")
}

// A busy meeting point: its answers come late, and it's help between two homes all the same;
// one that isn't there is given up after the first wait
func TestSlowMeetingPoint(t *testing.T) {
	defer func(a, b time.Duration) { numberWait, numberSlow = a, b }(numberWait, numberSlow)
	numberWait, numberSlow = 300*time.Millisecond, 8*time.Second
	_, url := server(t)
	behind := strings.TrimSuffix(strings.TrimPrefix(url, "ws://"), "/v1")
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer l.Close()
	go func() {
		for {
			c, err := l.Accept()
			if err != nil {
				return
			}
			go func() {
				time.Sleep(1500 * time.Millisecond)
				s, err := net.Dial("tcp", behind)
				if err != nil {
					c.Close()
					return
				}
				go func() { _, _ = io.Copy(s, c); s.Close() }()
				_, _ = io.Copy(c, s)
				c.Close()
			}()
		}
	}()
	h := host("ws://" + l.Addr().String() + "/v1")
	h.Lan = true
	anna := start(t, h)
	if m := anna.until("code", 6*time.Second); !*m.Far || m.Number != "42" {
		t.Fatalf("%+v", m)
	}
	anna.tell(map[string]any{"do": "end"})
	anna.ended(6 * time.Second)

	h.Meeting = fmt.Sprintf("ws://127.0.0.1:%d/v1", freePort(t))
	began := time.Now()
	anna = start(t, h)
	if m := anna.until("code", 6*time.Second); *m.Far || m.Why != "unreachable" || time.Since(began) > 3*time.Second {
		t.Fatalf("%+v after %v", m, time.Since(began))
	}
	anna.tell(map[string]any{"do": "end"})
	anna.ended(6 * time.Second)
}

func freePort(t *testing.T) int {
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer l.Close()
	return l.Addr().(*net.TCPAddr).Port
}

// Homes-apart help is off: the same network, and no server anywhere
func TestSameNetworkOnly(t *testing.T) {
	h := host("")
	h.Lan, h.Port = true, freePort(t)
	anna := start(t, h)
	m := anna.until("code", 5*time.Second)
	if *m.Far || m.Why != "off" {
		t.Fatalf("%+v", m)
	}
	f := friend("", m.Number+"-"+three)
	f.Near = []string{fmt.Sprintf("127.0.0.1:%d", h.Port)}
	sam := start(t, f)
	if m := anna.until("proved", 10*time.Second); !m.Near {
		t.Fatal(m)
	}
	anna.until("linked", 30*time.Second)
	sam.until("linked", 30*time.Second)
	sam.tell(map[string]any{"do": "end"})
	if m := anna.until("over", 5*time.Second); m.Why != "bye" {
		t.Fatal(m)
	}
	// Nobody with that number near, and homes-apart off
	f.Near = nil
	sam = start(t, f)
	if m := sam.until("over", 5*time.Second); m.Why != "nobody" {
		t.Fatal(m)
	}
}

// The same network first; the meeting point sees no friend at all
func TestNearBeforeFar(t *testing.T) {
	s, url := server(t)
	h := host(url)
	h.Lan, h.Port = true, freePort(t)
	anna := start(t, h)
	anna.until("code", 10*time.Second)
	f := friend(url, "42-"+three)
	f.Near = []string{fmt.Sprintf("127.0.0.1:%d", freePort(t)), fmt.Sprintf("127.0.0.1:%d", h.Port)}
	sam := start(t, f)
	anna.until("linked", 30*time.Second)
	sam.until("linked", 30*time.Second)
	promises(t, s, 1, "lonely")
	if a := s.Account(); a.Connections != 1 {
		t.Fatalf("%+v", a)
	}
	anna.tell(map[string]any{"do": "end"})
	sam.until("over", 5*time.Second)
}

// A meeting point that changes what passes through it: the visit ends before
// it begins, whatever it changes
func TestMeddling(t *testing.T) {
	flip := func(body string) string {
		b, _ := hex.DecodeString(body)
		b[len(b)-1] ^= 1
		return hex.EncodeToString(b)
	}
	for _, phase := range []string{"version", "0"} {
		s, url := server(t)
		s.Meddle = func(side, p, body string) string {
			if p == phase {
				return flip(body)
			}
			return body
		}
		anna := start(t, host(url))
		anna.until("code", 10*time.Second)
		sam := start(t, friend(url, "42-"+three))
		for m := range sam.said {
			if m.Is == "linked" {
				t.Fatalf("connected with a changed %s", phase)
			}
			if m.Is == "over" {
				break
			}
		}
		anna.kill()
		anna.ended(10 * time.Second)
		sam.ended(10 * time.Second)
	}
	// Its own key in place of each side's
	s, url := server(t)
	s.Meddle = func(side, p, body string) string {
		if p == "pake" {
			return hex.EncodeToString(proof.New("42-guess-guess-guess", side).Start())
		}
		return body
	}
	anna := start(t, host(url))
	anna.until("code", 10*time.Second)
	sam := start(t, friend(url, "42-"+three))
	if m := sam.until("over", 10*time.Second); m.Why != "wrong" {
		t.Fatal(m)
	}
	if m := anna.until("over", 10*time.Second); m.Why != "wrong" {
		t.Fatal(m)
	}
}

func searched(pc *webrtc.PeerConnection, d webrtc.SessionDescription) ([]byte, error) {
	enough, err := search(pc, d, false)
	if err != nil {
		return nil, err
	}
	<-enough
	return described(pc, "")
}

// A finder that never answers (IPv6 that leads nowhere) doesn't hold the visit up, and
// what it doesn't say isn't waited for at the knock either: the details go right behind the name
func TestSilentFinder(t *testing.T) {
	quiet, err := net.ListenPacket("udp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer quiet.Close()
	defer func(d time.Duration) { gatherSlow = d }(gatherSlow)
	gatherSlow = 2 * time.Second
	_, url := server(t)
	h, f := host(url), friend(url, "42-"+three)
	h.Finder, f.Finder = quiet.LocalAddr().String(), quiet.LocalAddr().String()
	anna := start(t, h)
	anna.until("code", 10*time.Second)
	began := time.Now()
	sam := start(t, f)
	anna.until("linked", 10*time.Second)
	sam.until("linked", 10*time.Second)
	if took := time.Since(began); took > 2*gatherSlow+time.Second {
		t.Errorf("connected after %v", took)
	}
	anna.tell(map[string]string{"do": "end"})
	sam.ended(5 * time.Second)
}

// A finder that answers late (a satellite, a weak mobile line): between two homes its answer
// is waited for, on the same network it isn't
func TestSlowFinder(t *testing.T) {
	defer func(a, s time.Duration) { gatherAll, gatherSlow = a, s }(gatherAll, gatherSlow)
	gatherAll, gatherSlow = 300*time.Millisecond, 4*time.Second
	slow, err := net.ListenPacket("udp4", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer slow.Close()
	go func() {
		buf := make([]byte, 1500)
		for {
			n, from, err := slow.ReadFrom(buf)
			if err != nil {
				return
			}
			m := &stun.Message{Raw: append([]byte(nil), buf[:n]...)}
			if m.Decode() != nil {
				continue
			}
			answer, err := stun.Build(m, stun.BindingSuccess, &stun.XORMappedAddress{IP: net.IPv4(203, 0, 113, 9), Port: from.(*net.UDPAddr).Port}, stun.Fingerprint)
			if err != nil {
				return
			}
			time.AfterFunc(900*time.Millisecond, func() { _, _ = slow.WriteTo(answer.Raw, from) })
		}
	}()
	for _, patient := range []bool{true, false} {
		pc, closeMux, err := newPeer(engineSetup{finder: slow.LocalAddr().String(), loopback: true})
		if err != nil {
			t.Fatal(err)
		}
		if _, err := pc.CreateDataChannel("x", nil); err != nil {
			t.Fatal(err)
		}
		d, err := pc.CreateOffer(nil)
		if err != nil {
			t.Fatal(err)
		}
		began := time.Now()
		enough, err := search(pc, d, patient)
		if err != nil {
			t.Fatal(err)
		}
		<-enough
		took := time.Since(began)
		note, err := described(pc, "")
		if err != nil {
			t.Fatal(err)
		}
		if has := strings.Contains(string(note), "203.0.113.9"); has != patient || (patient && took > 2*time.Second) || (!patient && took > 700*time.Millisecond) {
			t.Errorf("patient %v: the address is there: %v, after %v", patient, has, took)
		}
		_ = pc.Close()
		closeMux()
	}
}

// The locked connection is tied to the sealed details: another certificate
// than the one named there isn't talked to
func TestOtherCertificate(t *testing.T) {
	a, closeA, err := newPeer(engineSetup{loopback: true})
	if err != nil {
		t.Fatal(err)
	}
	defer closeA()
	defer a.Close()
	b, closeB, err := newPeer(engineSetup{loopback: true})
	if err != nil {
		t.Fatal(err)
	}
	defer closeB()
	defer b.Close()
	dc, _ := a.CreateDataChannel(channelName, nil)
	opened, failed := make(chan struct{}), make(chan struct{})
	dc.OnOpen(func() { close(opened) })
	a.OnConnectionStateChange(func(s webrtc.PeerConnectionState) {
		if s == webrtc.PeerConnectionStateFailed {
			close(failed)
		}
	})
	offer, _ := a.CreateOffer(nil)
	raw, err := searched(a, offer)
	if err != nil {
		t.Fatal(err)
	}
	d, _ := readDetails(raw, webrtc.SDPTypeOffer)
	if err := b.SetRemoteDescription(d); err != nil {
		t.Fatal(err)
	}
	answer, _ := b.CreateAnswer(nil)
	raw, err = searched(b, answer)
	if err != nil {
		t.Fatal(err)
	}
	d, _ = readDetails(raw, webrtc.SDPTypeAnswer)
	i := strings.Index(d.SDP, "fingerprint:sha-256 ") + len("fingerprint:sha-256 ")
	other := byte('A')
	if d.SDP[i] == 'A' {
		other = 'B'
	}
	d.SDP = d.SDP[:i] + string(other) + d.SDP[i+1:]
	if err := a.SetRemoteDescription(d); err != nil {
		return // refused at once: as good
	}
	select {
	case <-opened:
		t.Fatal("talked to another certificate")
	case <-failed:
	case <-time.After(12 * time.Second):
	}
}

// No way through: said, after a while, and nothing left behind
func TestBlocked(t *testing.T) {
	defer func(d time.Duration) { linkWait = d }(linkWait)
	linkWait = 1500 * time.Millisecond
	s, url := server(t)
	anna := start(t, host(url))
	anna.until("code", 10*time.Second)
	// A friend whose computer can't be reached: right code, details without addresses
	box, _ := mailbox.New(url, "ffffffffff", "42", nil, logTo(t))
	ex := proof.New("42-"+three, "ffffffffff")
	_ = box.Add("pake", ex.Start())
	for offered := false; !offered; {
		e := <-box.Events()
		switch e.Phase {
		case "pake":
			_ = ex.Finish(e.Body)
			note, _ := ex.Seal("version", version("Sam"))
			_ = box.Add("version", note)
		case "0":
			offered = true
			raw, err := ex.Open(e.Side, "0", e.Body)
			if err != nil {
				t.Fatal(err)
			}
			d, _ := readDetails(raw, webrtc.SDPTypeOffer)
			pc, closeMux, _ := newPeer(engineSetup{loopback: true})
			defer closeMux()
			defer pc.Close()
			if err := pc.SetRemoteDescription(d); err != nil {
				t.Fatal(err)
			}
			answer, _ := pc.CreateAnswer(nil)
			var lines []string
			for _, l := range strings.Split(answer.SDP, "\r\n") {
				if !strings.HasPrefix(l, "a=candidate") {
					lines = append(lines, l)
				}
			}
			plain, _ := json.Marshal(details{SDP: strings.Join(lines, "\r\n")})
			note, _ := ex.Seal("0", plain)
			_ = box.Add("0", note)
		}
	}
	if m := anna.until("over", 10*time.Second); m.Why != "blocked" {
		t.Fatal(m)
	}
	box.Close("errory")
	promises(t, s, 1, "")
}

// A friend who knows the code and then sends rubbish: details, messages
func TestRubbishAfterTheRightCode(t *testing.T) {
	for i, plain := range []string{"", "{", `{"sdp":"v=0"}`, `{"sdp":"` + strings.Repeat("a=x ", 3000) + `"}`, `{"sdp":"v=0\r\no=- 0 0 IN IP4 0.0.0.0\r\ns=-\r\nt=0 0\r\nm=video 9 x 96\r\n"}`} {
		_, url := server(t)
		anna := start(t, host(url))
		anna.until("code", 10*time.Second)
		box, _ := mailbox.New(url, "ffffffffff", "42", nil, logTo(t))
		ex := proof.New("42-"+three, "ffffffffff")
		_ = box.Add("pake", ex.Start())
		_ = ex.Finish((<-box.Events()).Body)
		note, _ := ex.Seal("version", version("Sam"))
		_ = box.Add("version", note)
		note, _ = ex.Seal("0", []byte(plain))
		_ = box.Add("0", note)
		if m := anna.until("over", 15*time.Second); m.Why != "blocked" {
			t.Fatal(i, m)
		}
		box.Close("errory")
		anna.ended(8 * time.Second)
	}
	// A name that isn't one is no friend
	_, url := server(t)
	anna := start(t, host(url))
	anna.until("code", 10*time.Second)
	box, _ := mailbox.New(url, "ffffffffff", "42", nil, logTo(t))
	ex := proof.New("42-"+three, "ffffffffff")
	_ = box.Add("pake", ex.Start())
	_ = ex.Finish((<-box.Events()).Body)
	note, _ := ex.Seal("version", version("Sam\u202e"+strings.Repeat("m", 100)))
	_ = box.Add("version", note)
	if m := anna.until("over", 10*time.Second); m.Why != "wrong" {
		t.Fatal(m)
	}
	box.Close("errory")
}

// Rubbish over the connection: dropped, then the end
func TestRubbishOnTheLine(t *testing.T) {
	v := &hosting{may: "point", meter: wire.Meter{PerSecond: 1000, Burst: 1000, Rubbish: 20}, over: make(chan string, 4), log: logTo(t)}
	var out bytes.Buffer
	v.p = NewPipe(&out, &out)
	for i := 0; i < 20; i++ {
		v.heard(webrtc.DataChannelMessage{IsString: true, Data: []byte(`{"t":"run"}`)})
	}
	if out.Len() != 0 || len(v.over) != 0 {
		t.Fatal("rubbish went through, or one slip ended it")
	}
	v.heard(webrtc.DataChannelMessage{Data: []byte("bytes of no file")})
	if len(v.over) != 1 || <-v.over != "rubbish" || out.Len() != 0 {
		t.Fatal("rubbish without end")
	}
	// Too much of what's right
	v = &hosting{may: "point", meter: wire.Meter{PerSecond: 10, Burst: 30, Rubbish: 20}, over: make(chan string, 4), log: logTo(t), p: NewPipe(&out, &out)}
	for i := 0; i < 100; i++ {
		v.heard(webrtc.DataChannelMessage{IsString: true, Data: []byte(`{"t":"at","x":0.5,"y":0.5}`)})
	}
	if len(v.over) == 0 {
		t.Fatal("a flood was let through")
	}
	// More of a file than was said
	v = &hosting{may: "point", meter: wire.Meter{PerSecond: 10, Burst: 30}, bytes: wire.Meter{PerSecond: 1e6, Burst: 1e6}, over: make(chan string, 4), log: logTo(t), p: NewPipe(&out, &out)}
	v.fileYes(1, 10)
	out.Reset()
	v.heard(webrtc.DataChannelMessage{Data: make([]byte, 11)})
	if out.Len() != 0 || v.file != nil || len(v.over) != 1 {
		t.Fatal("more of a file than was said")
	}
}

func TestPictureGetsSmaller(t *testing.T) {
	var out bytes.Buffer
	v := &hosting{p: NewPipe(&out, &out), log: logTo(t), rate: rates[0]}
	now := time.Now()
	v.rateAt, v.calmFrom = now, now
	for i := 0; i < 40; i++ {
		now = now.Add(time.Second)
		v.adapt(0.2, now)
	}
	if v.rate != rates[3] {
		t.Fatal(v.rate)
	}
	for i := 0; i < 200; i++ {
		now = now.Add(time.Second)
		v.adapt(0, now)
	}
	if v.rate != rates[0] {
		t.Fatal(v.rate)
	}
}

// The parent's pipe
func TestPipe(t *testing.T) {
	var b bytes.Buffer
	p := NewPipe(&b, &b)
	_ = p.Write(KindVideo, []byte{1, 2, 3})
	if k, d, err := p.Read(); err != nil || k != KindVideo || len(d) != 3 {
		t.Fatal(k, d, err)
	}
	for _, bad := range [][]byte{{0, 0, 0, 0, 'j'}, {255, 255, 255, 255, 'v'}, {1, 0, 2, 0, 'j'}, {2, 0, 0, 0, 'x', 1}, {1, 0}} {
		if _, _, err := NewPipe(bytes.NewReader(bad), io.Discard).Read(); err == nil {
			t.Fatal(bad)
		}
	}
	for _, s := range []string{"", "{", `{"do":"rm"}`, `{"do":"host"}`, `{"do":"host","pictures":"a-b","name":"Anna","lan":true}`, `{"do":"host","pictures":"teapot-lantern-anchor","name":"","lan":true}`,
		`{"do":"host","pictures":"teapot-lantern-anchor","name":"Anna","meeting":"http://x"}`, `{"do":"help","code":"teapot","name":"Sam"}`} {
		var out bytes.Buffer
		in := bytes.Buffer{}
		_ = NewPipe(nil2, &in).Write(KindJSON, []byte(s))
		Run(NewPipe(&in, &out), logTo(t))
		if _, d, err := NewPipe(&out, io.Discard).Read(); err == nil && !strings.Contains(string(d), `"setup"`) {
			t.Fatalf("%s → %s", s, d)
		}
	}
}

var nil2 = strings.NewReader("")

// Lines of a visit that goes on after its test are dropped
func logTo(t *testing.T) func(string, ...any) {
	over := make(chan struct{})
	t.Cleanup(func() { close(over) })
	return func(f string, v ...any) {
		select {
		case <-over:
		default:
			t.Logf(f, v...)
		}
	}
}
