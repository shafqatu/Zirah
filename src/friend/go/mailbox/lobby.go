// SPDX-License-Identifier: GPL-3.0-or-later
package mailbox

import (
	"context"
	"encoding/hex"
	"encoding/json"
	"net"
	"net/http"
	"sync"
	"time"

	"github.com/coder/websocket"
)

// Lobby is a mailbox on this computer, for a friend on the same network: it
// speaks the same protocol as the meeting point and has exactly one number and
// one mailbox, with this side in it already. Nothing leaves the network.
type Lobby struct {
	side   string
	log    func(string, ...any)
	server *http.Server

	mu     sync.Mutex
	number string
	notes  []Event // both sides', in order
	other  string  // the one side let in
	conn   *websocket.Conn
	here   int
	mood   string

	events   chan Event
	numbered chan struct{}
	done     chan struct{}
	once     sync.Once
}

const (
	lobbyBox     = "here"
	lobbyGuests  = 4  // connections at once
	lobbyMost    = 40 // messages a connection may send
	lobbyPatient = 20 * time.Second
)

// Listen opens the lobby. The number comes later (SetNumber): the meeting
// point's, or one of this computer's own.
func Listen(l net.Listener, side string, log func(string, ...any)) *Lobby {
	if log == nil {
		log = func(string, ...any) {}
	}
	b := &Lobby{side: side, log: log, events: make(chan Event, 16), numbered: make(chan struct{}), done: make(chan struct{})}
	b.server = &http.Server{Handler: b, ReadHeaderTimeout: 5 * time.Second, MaxHeaderBytes: 8192}
	go func() { _ = b.server.Serve(l) }()
	return b
}

func (b *Lobby) SetNumber(n string) {
	b.mu.Lock()
	defer b.mu.Unlock()
	if b.number == "" && n != "" {
		b.number = n
		close(b.numbered)
	}
}

func (b *Lobby) Events() <-chan Event  { return b.events }
func (b *Lobby) Done() <-chan struct{} { return b.done }
func (b *Lobby) Err() error            { return ErrClosed }
func (b *Lobby) Number(ctx context.Context) (string, error) {
	select {
	case <-b.numbered:
		return b.number, nil
	case <-ctx.Done():
		return "", ctx.Err()
	}
}

func (b *Lobby) Add(phase string, body []byte) error {
	b.mu.Lock()
	if b.mood != "" {
		b.mu.Unlock()
		return ErrClosed
	}
	if len(body) > MaxBody {
		b.mu.Unlock()
		return ErrTooMuch
	}
	e := Event{Side: b.side, Phase: phase, Body: body}
	b.notes = append(b.notes, e)
	conn := b.conn
	b.mu.Unlock()
	if conn != nil {
		b.say(conn, message(e))
	}
	return nil
}

func (b *Lobby) Close(mood string) {
	b.once.Do(func() {
		b.mu.Lock()
		b.mood = mood
		conn := b.conn
		b.mu.Unlock()
		if conn != nil {
			// What was said last still arrives
			_ = conn.Close(websocket.StatusNormalClosure, "")
		}
		ctx, cancel := context.WithTimeout(context.Background(), time.Second)
		_ = b.server.Shutdown(ctx)
		cancel()
		_ = b.server.Close()
		close(b.done)
	})
}

type reply struct {
	Type      string          `json:"type"`
	ID        string          `json:"id,omitempty"`
	Welcome   *struct{}       `json:"welcome,omitempty"`
	Nameplate string          `json:"nameplate,omitempty"`
	Mailbox   string          `json:"mailbox,omitempty"`
	Side      string          `json:"side,omitempty"`
	Phase     string          `json:"phase,omitempty"`
	Body      string          `json:"body,omitempty"`
	Error     string          `json:"error,omitempty"`
	Orig      json.RawMessage `json:"-"`
}

func message(e Event) reply {
	return reply{Type: "message", Side: e.Side, Phase: e.Phase, Body: hex.EncodeToString(e.Body)}
}

func (b *Lobby) say(conn *websocket.Conn, m reply) {
	raw, _ := json.Marshal(m)
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	_ = conn.Write(ctx, websocket.MessageText, raw)
}

func (b *Lobby) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	// Zirah's own program on the friend's computer sends no Origin; a web page
	// in somebody's browser does, and has no business here
	if r.URL.Path != "/v1" || r.Header.Get("Origin") != "" {
		http.NotFound(w, r)
		return
	}
	b.mu.Lock()
	full := b.here >= lobbyGuests || b.mood != ""
	if !full {
		b.here++
	}
	b.mu.Unlock()
	if full {
		http.Error(w, "full", http.StatusServiceUnavailable)
		return
	}
	defer func() { b.mu.Lock(); b.here--; b.mu.Unlock() }()
	conn, err := websocket.Accept(w, r, &websocket.AcceptOptions{CompressionMode: websocket.CompressionDisabled})
	if err != nil {
		return
	}
	defer conn.CloseNow()
	conn.SetReadLimit(3 * MaxBody)
	b.say(conn, reply{Type: "welcome", Welcome: &struct{}{}})
	side, opened := "", false
	for n := 0; n < lobbyMost; n++ {
		ctx, cancel := context.WithCancel(context.Background())
		if !opened { // (not for ever without saying who)
			cancel()
			ctx, cancel = context.WithTimeout(context.Background(), lobbyPatient)
		}
		_, raw, err := conn.Read(ctx)
		cancel()
		if err != nil {
			return
		}
		var m outgoing
		if json.Unmarshal(raw, &m) != nil || len(m.ID) > 32 {
			return
		}
		b.say(conn, reply{Type: "ack", ID: m.ID})
		fail := func(why string) { b.say(conn, reply{Type: "error", Error: why}) }
		if m.Type != "bind" && side == "" {
			fail("must bind first")
			return
		}
		switch m.Type {
		case "bind":
			if side != "" || m.AppID != AppID || m.Side == "" || len(m.Side) > 64 || m.Side == b.side {
				fail("not for you")
				return
			}
			side = m.Side
		case "claim":
			b.mu.Lock()
			right := b.number != "" && m.Nameplate == b.number
			taken := b.other != "" && b.other != side
			if right && !taken {
				b.other = side
			}
			b.mu.Unlock()
			if !right {
				fail("no such number")
				return
			}
			if taken {
				fail("crowded")
				return
			}
			b.say(conn, reply{Type: "claimed", Mailbox: lobbyBox})
		case "open":
			b.mu.Lock()
			mine := b.other == side && m.Mailbox == lobbyBox
			var old []Event
			if mine {
				old = append(old, b.notes...)
				b.conn = conn
				opened = true
			}
			b.mu.Unlock()
			if !mine {
				fail("crowded")
				return
			}
			for _, e := range old {
				b.say(conn, message(e))
			}
		case "add":
			body, err := hex.DecodeString(m.Body)
			if !opened || err != nil || len(body) > MaxBody || len(m.Phase) > 32 {
				fail("not that")
				return
			}
			e := Event{Side: side, Phase: m.Phase, Body: body}
			b.mu.Lock()
			for _, have := range b.notes { // sent again after a new connection
				if have.Side == e.Side && have.Phase == e.Phase {
					body = nil
				}
			}
			if body != nil {
				b.notes = append(b.notes, e)
			}
			over := b.mood != ""
			b.mu.Unlock()
			b.say(conn, message(e))
			if body != nil && !over {
				select {
				case b.events <- e:
				default:
					return
				}
			}
		case "release":
			b.say(conn, reply{Type: "released"})
		case "close":
			b.say(conn, reply{Type: "closed"})
		case "ping":
			b.say(conn, reply{Type: "pong"})
		default:
			fail("not here")
			return
		}
	}
}
