// SPDX-License-Identifier: GPL-3.0-or-later
package mailbox_test

import (
	"context"
	"encoding/json"
	"encoding/pem"
	"errors"
	"net"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"ferrix.local/friend/localmailbox"
	"ferrix.local/friend/mailbox"
	"ferrix.local/friend/proof"
	"github.com/coder/websocket"
)

func init() { mailbox.AppID = proof.AppID }

func number(t *testing.T, p mailbox.Place) string {
	t.Helper()
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	n, err := p.Number(ctx)
	if err != nil {
		t.Fatal(err)
	}
	return n
}

func next(t *testing.T, p mailbox.Place) mailbox.Event {
	t.Helper()
	select {
	case e := <-p.Events():
		return e
	case <-p.Done():
		t.Fatal("closed: ", p.Err())
	case <-time.After(15 * time.Second):
		t.Fatal("nothing came")
	}
	return mailbox.Event{}
}

func over(t *testing.T, p mailbox.Place, want error, within time.Duration) {
	t.Helper()
	select {
	case <-p.Done():
		if !errors.Is(p.Err(), want) {
			t.Fatalf("%v, not %v", p.Err(), want)
		}
	case <-time.After(within):
		t.Fatal("still trying")
	}
}

// Two sides through the server: what each leaves reaches the other once, and
// nothing is left behind.
func TestThere(t *testing.T) {
	s := localmailbox.New()
	url := s.Start()
	defer s.Stop()
	var name atomic.Value
	a, err := mailbox.New(url, "aaaaaaaaaa", "", func(n, id string) { name.Store(n + " " + id) }, logTo(t))
	if err != nil {
		t.Fatal(err)
	}
	n := number(t, a)
	_ = a.Add("pake", []byte("one"))
	b, err := mailbox.New(url, "bbbbbbbbbb", n, nil, logTo(t))
	if err != nil {
		t.Fatal(err)
	}
	_ = b.Add("pake", []byte("two"))
	if e := next(t, b); string(e.Body) != "one" || e.Phase != "pake" || e.Side != "aaaaaaaaaa" {
		t.Fatal(e)
	}
	if e := next(t, a); string(e.Body) != "two" {
		t.Fatal(e)
	}
	_ = a.Add("version", []byte("three"))
	if e := next(t, b); string(e.Body) != "three" || e.Phase != "version" {
		t.Fatal(e)
	}
	a.Close("happy")
	b.Close("happy")
	got := s.Account()
	if got.Mailboxes != 0 || got.Nameplates != 0 || got.Opened != 1 || got.Closed != 2 || got.Allocations != 1 {
		t.Fatalf("left behind: %+v", got)
	}
	if !strings.HasPrefix(name.Load().(string), n+" ") {
		t.Fatal(name.Load())
	}
	if err := a.Add("more", nil); err == nil {
		t.Fatal("a closed mailbox took a message")
	}
}

// Cancelled before anybody came, and cancelled before the server even answered
func TestCancelled(t *testing.T) {
	s := localmailbox.New()
	url := s.Start()
	defer s.Stop()
	a, _ := mailbox.New(url, "aaaaaaaaaa", "", nil, logTo(t))
	number(t, a)
	_ = a.Add("pake", []byte("one"))
	a.Close("lonely")
	for i := 0; i < 20; i++ {
		b, _ := mailbox.New(url, proof.NewSide(), "", nil, logTo(t))
		time.Sleep(time.Duration(i) * 300 * time.Microsecond)
		b.Close("lonely")
	}
	if got := s.Account(); got.Mailboxes != 0 || got.Nameplates != 0 {
		t.Fatalf("left behind: %+v", got)
	}
}

// An error in the welcome is the server's last word
func TestWelcomeSaysNo(t *testing.T) {
	for _, welcome := range []map[string]any{
		{"error": "Ferrix may not use this server"},
		{"permission-required": map[string]any{"hashcash": map[string]any{"bits": 6}}},
	} {
		s := localmailbox.New()
		s.Welcome = welcome
		url := s.Start()
		a, _ := mailbox.New(url, "aaaaaaaaaa", "", nil, logTo(t))
		_ = a.Add("pake", []byte("one"))
		over(t, a, mailbox.ErrRefused, 3*time.Second)
		time.Sleep(100 * time.Millisecond)
		if got := s.Account(); got.Connections != 1 || got.Adds != 0 || got.Allocations != 0 || len(got.Apps) != 0 {
			t.Fatalf("went on after the no: %+v", got)
		}
		s.Stop()
	}
	s := localmailbox.New()
	s.Welcome = map[string]any{"permission-required": map[string]any{"none": map[string]any{}, "hashcash": map[string]any{}}}
	url := s.Start()
	defer s.Stop()
	a, _ := mailbox.New(url, "aaaaaaaaaa", "", nil, logTo(t))
	number(t, a)
	a.Close("lonely")
}

// A server that's down: a few tries, further and further apart, then no more
func TestNoStorm(t *testing.T) {
	defer mailbox.SetBackoff(20*time.Millisecond, 60*time.Millisecond, 150*time.Millisecond, 300*time.Millisecond)()
	s := localmailbox.New()
	url := s.Start()
	defer s.Stop()
	s.SetDown(true)
	began := time.Now()
	a, _ := mailbox.New(url, "aaaaaaaaaa", "", nil, logTo(t))
	over(t, a, mailbox.ErrUnreachable, 10*time.Second)
	if took := time.Since(began); took < 530*time.Millisecond {
		t.Fatalf("no waiting between tries: %v", took)
	}
	time.Sleep(400 * time.Millisecond)
	if got := s.Account(); got.Connections != mailbox.MaxTries {
		t.Fatalf("%d connections", got.Connections)
	}
	if b := mailbox.Backoff(); len(b) != 4 {
		t.Fatal(b)
	}
}

// The waits themselves
func TestBackoffGrows(t *testing.T) {
	var last, sum time.Duration
	for _, w := range mailbox.Backoff() {
		if w < 2*last || w < 2*time.Second {
			t.Fatal(w)
		}
		last = w
		sum += w
	}
	if sum < 50*time.Second {
		t.Fatal(sum)
	}
}

// Cut off in the middle: the same mailbox again, every message once
func TestCutOff(t *testing.T) {
	defer mailbox.SetBackoff(20 * time.Millisecond)()
	s := localmailbox.New()
	url := s.Start()
	defer s.Stop()
	a, _ := mailbox.New(url, "aaaaaaaaaa", "", nil, logTo(t))
	n := number(t, a)
	_ = a.Add("pake", []byte("one"))
	time.Sleep(100 * time.Millisecond)
	s.Cut()
	time.Sleep(200 * time.Millisecond)
	b, _ := mailbox.New(url, "bbbbbbbbbb", n, nil, logTo(t))
	if e := next(t, b); string(e.Body) != "one" {
		t.Fatal(e)
	}
	_ = b.Add("pake", []byte("two"))
	if e := next(t, a); string(e.Body) != "two" {
		t.Fatal(e)
	}
	s.Cut()
	_ = b.Add("version", []byte("three"))
	if e := next(t, a); string(e.Body) != "three" {
		t.Fatal(e)
	}
	select {
	case e := <-a.Events():
		t.Fatal("twice: ", e)
	case <-time.After(200 * time.Millisecond):
	}
	a.Close("happy")
	b.Close("happy")
	got := s.Account()
	if got.Mailboxes != 0 || got.Nameplates != 0 || got.Opened != 1 || got.Allocations != 1 {
		t.Fatalf("%+v", got)
	}
}

// A program that crashed: its parent closes the mailbox by its name
func TestTidy(t *testing.T) {
	s := localmailbox.New()
	url := s.Start()
	defer s.Stop()
	names := make(chan [2]string, 1)
	a, _ := mailbox.New(url, "aaaaaaaaaa", "", func(n, id string) { names <- [2]string{n, id} }, logTo(t))
	number(t, a)
	name := <-names
	// (a is left as a crash leaves it: its connection gone, nothing closed)
	if got := s.Account(); got.Mailboxes != 1 || got.Nameplates != 1 {
		t.Fatalf("%+v", got)
	}
	if err := mailbox.Tidy(url, "aaaaaaaaaa", name[0], name[1], logTo(t)); err != nil {
		t.Fatal(err)
	}
	if got := s.Account(); got.Mailboxes != 0 || got.Nameplates != 0 || got.Moods[0] != "errory" {
		t.Fatalf("%+v", got)
	}
	a.Close("errory")
}

// A third one finds it crowded
func TestCrowded(t *testing.T) {
	s := localmailbox.New()
	url := s.Start()
	defer s.Stop()
	a, _ := mailbox.New(url, "aaaaaaaaaa", "", nil, logTo(t))
	n := number(t, a)
	b, _ := mailbox.New(url, "bbbbbbbbbb", n, nil, logTo(t))
	_ = a.Add("pake", []byte("one"))
	next(t, b)
	c, _ := mailbox.New(url, "cccccccccc", n, nil, logTo(t))
	_ = c.Add("pake", []byte("three"))
	// (the second released the number, so the third gets another, empty mailbox, or "crowded")
	select {
	case e := <-c.Events():
		t.Fatal("the third one read: ", e)
	case <-time.After(300 * time.Millisecond):
	}
	a.Close("happy")
	b.Close("happy")
	c.Close("lonely")
	if got := s.Account(); got.Mailboxes != 0 {
		t.Fatalf("%+v", got)
	}
}

// Ferrix's own meeting point: a locked address that hears the number, says at once when nobody
// has it, and notices a connection that died while somebody waited.
func TestOwnMeetingPoint(t *testing.T) {
	s := localmailbox.New()
	s.SaysNobody = true
	var mu sync.Mutex
	var asked []string
	dead := false
	web := httptest.NewTLSServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		mu.Lock()
		asked = append(asked, r.URL.RequestURI())
		silent := dead
		dead = false
		mu.Unlock()
		if silent { // it takes the call, welcomes, and is never heard again
			c, err := websocket.Accept(w, r, nil)
			if err == nil {
				_ = c.Write(r.Context(), websocket.MessageText, []byte(`{"type":"welcome","welcome":{}}`))
				time.Sleep(3 * time.Second)
				_ = c.CloseNow()
			}
			return
		}
		s.ServeHTTP(w, r)
	}))
	defer web.Close()
	defer s.Cut()
	trusted := filepath.Join(t.TempDir(), "ca.pem")
	if err := os.WriteFile(trusted, pem.EncodeToMemory(&pem.Block{Type: "CERTIFICATE", Bytes: web.Certificate().Raw}), 0o600); err != nil {
		t.Fatal(err)
	}
	t.Setenv("SSL_CERT_FILE", trusted)
	t.Setenv("SSL_CERT_DIR", t.TempDir())
	url := "wss" + strings.TrimPrefix(web.URL, "https") + "/v1"
	defer func(a, b time.Duration) { mailbox.SignOfLife, mailbox.SignAnswer = a, b }(mailbox.SignOfLife, mailbox.SignAnswer)
	mailbox.SignOfLife, mailbox.SignAnswer = 100*time.Millisecond, 200*time.Millisecond

	a, err := mailbox.New(url, "aaaaaaaaaa", "", nil, logTo(t))
	if err != nil {
		t.Fatal(err)
	}
	n := number(t, a)
	_ = a.Add("pake", []byte("one"))
	time.Sleep(500 * time.Millisecond) // (several signs of life: it stays)
	b, _ := mailbox.New(url, "bbbbbbbbbb", n, nil, logTo(t))
	if e := next(t, b); string(e.Body) != "one" {
		t.Fatal(e)
	}
	from := time.Now()
	c, _ := mailbox.New(url, "cccccccccc", "7", nil, logTo(t))
	over(t, c, mailbox.ErrNobody, time.Second)
	t.Log("nobody after ", time.Since(from))
	mu.Lock()
	if got := strings.Join(asked, " "); got != "/v1 /v1?n="+n+" /v1?n=7" {
		t.Errorf("asked for %s", got)
	}
	dead = true
	asked = nil
	mu.Unlock()
	a.Close("happy")
	b.Close("happy")

	from = time.Now()
	d, _ := mailbox.New(url, "dddddddddd", "", nil, logTo(t))
	// (its number was asked for and never came: a second one would leave the first behind)
	over(t, d, mailbox.ErrUnreachable, 2*time.Second)
	if took := time.Since(from); took < 250*time.Millisecond {
		t.Errorf("given up after %v", took)
	}
}

func TestLimits(t *testing.T) {
	s := localmailbox.New()
	url := s.Start()
	defer s.Stop()
	a, _ := mailbox.New(url, "aaaaaaaaaa", "", nil, logTo(t))
	number(t, a)
	if err := a.Add("0", make([]byte, mailbox.MaxBody+1)); err != mailbox.ErrTooMuch {
		t.Fatal(err)
	}
	for i := 0; i < mailbox.MaxAdds; i++ {
		if err := a.Add(string(rune('0'+i)), []byte("x")); err != nil {
			t.Fatal(err)
		}
	}
	if err := a.Add("9", []byte("x")); err != mailbox.ErrTooMuch {
		t.Fatal(err)
	}
	a.Close("lonely")
	for _, bad := range []string{"", "http://example.org", "ws://user@example.org/v1", "wss://example.org/v1?x=1", "wss:///v1", "ws://example.org/" + strings.Repeat("a", 300)} {
		if _, err := mailbox.New(bad, "a", "", nil, nil); err == nil {
			t.Fatalf("%q was taken as an address", bad)
		}
	}
	for _, bad := range []string{"4 2", "x", "1234567", "-1"} {
		if _, err := mailbox.New(url, "a", bad, nil, nil); err == nil {
			t.Fatalf("%q was taken as a number", bad)
		}
	}
}

// A server that sends rubbish
func TestGarbageServer(t *testing.T) {
	defer mailbox.SetBackoff(time.Millisecond)()
	welcome := `{"type":"welcome","welcome":{}}`
	many := make([]string, 0, 200)
	for i := 0; i < 200; i++ {
		many = append(many, `{"type":"pong"}`)
	}
	for i, says := range [][]string{
		{"", "{", "[]", `"x"`, "null"}, {welcome, welcome}, {`{"type":"message","side":"x","phase":"pake","body":"zz"}`},
		{welcome, `{"type":"allocated","nameplate":"../../x"}`}, {welcome, `{"type":"claimed","mailbox":""}`},
		{welcome, `{"type":"allocated","nameplate":"1"}`, `{"type":"allocated","nameplate":"2"}`},
		{strings.Repeat("a", 100000)}, append([]string{welcome}, many...), {`{"type":"welcome","welcome":[1,2]}`},
		{welcome, `{"type":"error","error":"` + strings.Repeat("e", 3000) + `"}`},
	} {
		var lines sync.WaitGroup
		h := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			c, err := websocket.Accept(w, r, nil)
			if err != nil {
				return
			}
			lines.Add(1)
			defer lines.Done()
			for _, l := range says {
				if c.Write(context.Background(), websocket.MessageText, []byte(l)) != nil {
					return
				}
			}
			time.Sleep(50 * time.Millisecond)
			_ = c.CloseNow()
		}))
		a, err := mailbox.New("ws"+strings.TrimPrefix(h.URL, "http"), "aaaaaaaaaa", "", nil, func(f string, v ...any) {
			for _, x := range v {
				if s, ok := x.(string); ok && len(s) > 3100 {
					t.Error("a server's words go to the log without an end")
				}
			}
		})
		if err != nil {
			t.Fatal(err)
		}
		_ = a.Add("pake", []byte("one"))
		select {
		case <-a.Done():
		case <-time.After(10 * time.Second):
			t.Fatalf("garbage %d: still trying", i)
		}
		if err := a.Err(); err == nil || errors.Is(err, mailbox.ErrClosed) {
			t.Fatalf("garbage %d: %v", i, err)
		}
		h.Close()
	}
}

// ---- the same network ----

func lobby(t *testing.T) (*mailbox.Lobby, string) {
	t.Helper()
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	return mailbox.Listen(l, "aaaaaaaaaa", logTo(t)), "ws://" + l.Addr().String() + "/v1"
}

func TestSameNetwork(t *testing.T) {
	a, url := lobby(t)
	_ = a.Add("pake", []byte("one"))
	a.SetNumber("42")
	b, _ := mailbox.New(url, "bbbbbbbbbb", "42", nil, logTo(t))
	_ = b.Add("pake", []byte("two"))
	if e := next(t, b); string(e.Body) != "one" {
		t.Fatal(e)
	}
	if e := next(t, a); string(e.Body) != "two" || e.Side != "bbbbbbbbbb" {
		t.Fatal(e)
	}
	_ = a.Add("version", []byte("three"))
	if e := next(t, b); string(e.Body) != "three" {
		t.Fatal(e)
	}
	// A third one, and one with another number
	c, _ := mailbox.New(url, "cccccccccc", "42", nil, logTo(t))
	over(t, c, mailbox.ErrCrowded, 5*time.Second)
	d, _ := mailbox.New(url, "dddddddddd", "43", nil, logTo(t))
	over(t, d, mailbox.ErrRefused, 5*time.Second)
	b.Close("happy")
	a.Close("happy")
	over(t, b, mailbox.ErrClosed, time.Second)
}

// Web pages, strangers and rubbish at the same-network door
func TestLobbyDoor(t *testing.T) {
	a, url := lobby(t)
	defer a.Close("lonely")
	a.SetNumber("42")
	ctx, cancel := context.WithTimeout(context.Background(), 20*time.Second)
	defer cancel()
	if _, _, err := websocket.Dial(ctx, url, &websocket.DialOptions{HTTPHeader: http.Header{"Origin": {"https://example.org"}}}); err == nil {
		t.Fatal("a web page got in")
	}
	if r, err := http.Get("http" + strings.TrimSuffix(strings.TrimPrefix(url, "ws"), "/v1") + "/"); err != nil || r.StatusCode != 404 {
		t.Fatal(r, err)
	}
	bind := `{"type":"bind","id":"1","appid":"` + proof.AppID + `","side":"bbbbbbbbbb"}`
	for i, says := range [][]string{
		{"{"}, {`{"type":"claim","id":"1","nameplate":"42"}`}, {`{"type":"bind","id":"1","appid":"lothar.com/wormhole/text-or-file-xfer","side":"b"}`},
		{bind, `{"type":"add","id":"2","phase":"pake","body":"00"}`}, {bind, `{"type":"open","id":"2","mailbox":"here"}`},
		{bind, bind}, {bind, `{"type":"list","id":"2"}`}, {bind, `{"type":"allocate","id":"2"}`}, {strings.Repeat("x", 200000)},
	} {
		c, _, err := websocket.Dial(ctx, url, nil)
		if err != nil {
			t.Fatal(i, err)
		}
		for _, l := range says {
			_ = c.Write(ctx, websocket.MessageText, []byte(l))
		}
		for {
			_, raw, err := c.Read(ctx)
			if err != nil {
				break
			}
			var m map[string]any
			if json.Unmarshal(raw, &m) != nil || m["type"] == "message" || m["type"] == "claimed" {
				t.Fatalf("garbage %d got %s", i, raw)
			}
		}
	}
	select {
	case e := <-a.Events():
		t.Fatal("garbage came through: ", e)
	default:
	}
	// Too many at once
	var open []*websocket.Conn
	refused := 0
	for i := 0; i < 8; i++ {
		c, _, err := websocket.Dial(ctx, url, nil)
		if err != nil {
			refused++
			continue
		}
		open = append(open, c)
	}
	if refused < 3 {
		t.Fatalf("%d at once", len(open))
	}
	for _, c := range open {
		_ = c.CloseNow()
	}
}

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
