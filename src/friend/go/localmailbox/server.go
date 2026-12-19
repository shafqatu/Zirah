// SPDX-License-Identifier: GPL-3.0-or-later

// Package localmailbox is a mailbox server for Ferrix's own tests, speaking
// Magic Wormhole's protocol as its public server does (numbers, two sides to a
// mailbox, every message kept and sent again to who opens it, "crowded"). The
// tests never go to the public one. It keeps an account of everything asked of
// it, so that the tests can hold Ferrix to its promises.
package localmailbox

import (
	"context"
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strconv"
	"strings"
	"sync"

	"github.com/coder/websocket"
)

type message struct {
	Type          string          `json:"type"`
	ID            string          `json:"id,omitempty"`
	AppID         string          `json:"appid,omitempty"`
	Side          string          `json:"side,omitempty"`
	ClientVersion []string        `json:"client_version,omitempty"`
	Nameplate     string          `json:"nameplate,omitempty"`
	Mailbox       string          `json:"mailbox,omitempty"`
	Phase         string          `json:"phase,omitempty"`
	Body          string          `json:"body,omitempty"`
	Mood          string          `json:"mood,omitempty"`
	Error         string          `json:"error,omitempty"`
	Welcome       map[string]any  `json:"welcome,omitempty"`
	Nameplates    []nameplateName `json:"nameplates,omitempty"`
}
type nameplateName struct {
	ID string `json:"id"`
}

type box struct {
	messages []message
	sides    map[string]bool // side → still open
	open     map[*client]bool
}
type plate struct {
	mailbox string
	sides   map[string]bool
}
type client struct {
	conn *websocket.Conn
	mu   sync.Mutex
	app  string
	side string
	box  string
}

// Account is what the server saw.
type Account struct {
	Connections, Allocations, Opened, Closed, Adds int
	Bytes, LargestBody                             int
	Moods, Phases, Apps                            []string
	// Nothing left behind?
	Mailboxes, Nameplates int
}

// Server is one mailbox server.
type Server struct {
	mu     sync.Mutex
	plates map[string]*plate
	boxes  map[string]*box
	seen   Account
	next   int

	// For the tests: what the welcome carries, and connections to cut
	Welcome map[string]any
	// Refuse the next connections (HTTP 503)
	Down bool
	// Say at once that nobody has a number, as Ferrix's own meeting point does (../../meeting)
	SaysNobody bool
	// Change a message on its way (a server that can't be trusted)
	Meddle func(side, phase, body string) string

	http *httptest.Server
	live map[*client]bool
}

func New() *Server {
	return &Server{plates: map[string]*plate{}, boxes: map[string]*box{}, live: map[*client]bool{}, next: 41, Welcome: map[string]any{"motd": "a test server"}}
}

// Start serves on a port of 127.0.0.1 and gives the address.
func (s *Server) Start() string {
	s.http = httptest.NewServer(s)
	return "ws" + strings.TrimPrefix(s.http.URL, "http") + "/v1"
}
func (s *Server) Stop() { s.Cut(); s.http.CloseClientConnections(); s.http.Close() }

// Cut drops every connection, as a network does.
func (s *Server) Cut() {
	s.mu.Lock()
	live := make([]*client, 0, len(s.live))
	for c := range s.live {
		live = append(live, c)
	}
	s.mu.Unlock()
	for _, c := range live {
		_ = c.conn.CloseNow()
	}
}

func (s *Server) SetDown(down bool) { s.mu.Lock(); s.Down = down; s.mu.Unlock() }

func (s *Server) Account() Account {
	s.mu.Lock()
	defer s.mu.Unlock()
	a := s.seen
	a.Moods = append([]string(nil), a.Moods...)
	a.Phases = append([]string(nil), a.Phases...)
	a.Mailboxes, a.Nameplates = len(s.boxes), len(s.plates)
	return a
}

func (c *client) send(m message) {
	raw, _ := json.Marshal(m)
	c.mu.Lock()
	defer c.mu.Unlock()
	_ = c.conn.Write(context.Background(), websocket.MessageText, raw)
}

func (s *Server) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	s.mu.Lock()
	s.seen.Connections++
	down, welcome := s.Down, s.Welcome
	s.mu.Unlock()
	if down {
		http.Error(w, "down", http.StatusServiceUnavailable)
		return
	}
	conn, err := websocket.Accept(w, r, &websocket.AcceptOptions{InsecureSkipVerify: true})
	if err != nil {
		return
	}
	conn.SetReadLimit(1 << 20)
	c := &client{conn: conn}
	s.mu.Lock()
	s.live[c] = true
	s.mu.Unlock()
	defer func() {
		s.mu.Lock()
		delete(s.live, c)
		if b := s.boxes[c.box]; b != nil {
			delete(b.open, c)
		}
		s.mu.Unlock()
		_ = conn.CloseNow()
	}()
	c.send(message{Type: "welcome", Welcome: welcome})
	for {
		_, raw, err := conn.Read(context.Background())
		if err != nil {
			return
		}
		var m message
		if json.Unmarshal(raw, &m) != nil {
			return
		}
		s.mu.Lock()
		s.seen.Bytes += len(raw)
		out := s.handle(c, m)
		s.mu.Unlock()
		c.send(message{Type: "ack", ID: m.ID})
		for _, o := range out {
			o.to.send(o.m)
		}
	}
}

type post struct {
	to *client
	m  message
}

func (s *Server) claim(number, side string) (*plate, bool) {
	p := s.plates[number]
	if p == nil {
		s.next++
		id := fmt.Sprintf("box%04d", s.next*7)
		p = &plate{mailbox: id, sides: map[string]bool{}}
		s.plates[number] = p
		s.boxes[id] = &box{sides: map[string]bool{}, open: map[*client]bool{}}
		s.seen.Opened++
	}
	if !p.sides[side] && len(p.sides) >= 2 {
		return nil, false
	}
	p.sides[side] = true
	return p, true
}

func (s *Server) handle(c *client, m message) []post {
	fail := func(why string) []post { return []post{{c, message{Type: "error", Error: why}}} }
	if m.Type != "bind" && c.side == "" {
		return fail("must bind first")
	}
	switch m.Type {
	case "bind":
		c.app, c.side = m.AppID, m.Side
		s.seen.Apps = append(s.seen.Apps, m.AppID)
	case "allocate":
		s.seen.Allocations++
		n := 42
		for s.plates[strconv.Itoa(n)] != nil {
			n++
		}
		if _, ok := s.claim(strconv.Itoa(n), c.side); !ok {
			return fail("crowded")
		}
		return []post{{c, message{Type: "allocated", Nameplate: strconv.Itoa(n)}}}
	case "claim":
		if s.SaysNobody && s.plates[m.Nameplate] == nil {
			return fail("nobody")
		}
		p, ok := s.claim(m.Nameplate, c.side)
		if !ok {
			return fail("crowded")
		}
		return []post{{c, message{Type: "claimed", Mailbox: p.mailbox}}}
	case "release":
		if p := s.plates[m.Nameplate]; p != nil {
			p.sides[c.side] = false
			left := false
			for _, here := range p.sides {
				left = left || here
			}
			if !left {
				delete(s.plates, m.Nameplate)
			}
		}
		return []post{{c, message{Type: "released"}}}
	case "open":
		b := s.boxes[m.Mailbox]
		if b == nil {
			return fail("no such mailbox")
		}
		if _, known := b.sides[c.side]; !known && len(b.sides) >= 2 {
			return fail("crowded")
		}
		b.sides[c.side] = true
		b.open[c] = true
		c.box = m.Mailbox
		var out []post
		for _, old := range b.messages {
			out = append(out, post{c, old})
		}
		return out
	case "add":
		b := s.boxes[c.box]
		if b == nil {
			return fail("open first")
		}
		s.seen.Adds++
		s.seen.Phases = append(s.seen.Phases, m.Phase)
		s.seen.LargestBody = max(s.seen.LargestBody, len(m.Body))
		body := m.Body
		if s.Meddle != nil {
			body = s.Meddle(c.side, m.Phase, body)
		}
		msg := message{Type: "message", Side: c.side, Phase: m.Phase, Body: body}
		b.messages = append(b.messages, msg)
		var out []post
		for to := range b.open {
			out = append(out, post{to, msg})
		}
		return out
	case "close":
		id := m.Mailbox
		if id == "" {
			id = c.box
		}
		s.seen.Closed++
		s.seen.Moods = append(s.seen.Moods, m.Mood)
		if b := s.boxes[id]; b != nil {
			b.sides[c.side] = false
			delete(b.open, c)
			left := false
			for _, here := range b.sides {
				left = left || here
			}
			if !left {
				delete(s.boxes, id)
			}
		}
		c.box = ""
		return []post{{c, message{Type: "closed"}}}
	case "list":
		out := message{Type: "nameplates"}
		for n := range s.plates {
			out.Nameplates = append(out.Nameplates, nameplateName{n})
		}
		return []post{{c, out}}
	case "ping":
		return []post{{c, message{Type: "pong"}}}
	default:
		return fail("unknown type")
	}
	return nil
}
