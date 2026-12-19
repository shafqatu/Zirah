// SPDX-License-Identifier: GPL-3.0-or-later

// Package mailbox is the meeting point, seen from a visitor: Magic Wormhole's
// mailbox protocol, with the promises Ferrix made to the people who run the
// public one (../../CONTRACT.md, "Good manners"):
//
//   - one mailbox for one call for help, made when a code is made and closed as
//     soon as the two computers have each other (or when it's cancelled, over,
//     tried wrongly; after a crash the parent has it closed: Tidy),
//   - a handful of small messages, never the screen, never the transit relay,
//   - an error in its welcome is its last word: no second try,
//   - a connection that drops is tried again later and later, a few times, then
//     given up.
package mailbox

import (
	"context"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"math/rand"
	"net/http"
	"net/url"
	"regexp"
	"strings"
	"sync"
	"time"

	"github.com/coder/websocket"
)

const (
	// What a server may send in one message, and how many messages in all
	maxMessage  = 64 * 1024
	maxMessages = 64
	// What this side may put in a mailbox
	MaxBody = 16 * 1024
	MaxAdds = 4
	// Tries at reaching the server, for one mailbox, from start to end
	MaxTries = 5
)

var (
	// ErrRefused: the server said no in its welcome, or to a request
	ErrRefused = errors.New("the meeting point isn't available")
	// ErrUnreachable: no answer, after a few tries
	ErrUnreachable = errors.New("the meeting point can't be reached")
	// ErrCrowded: two others are in this mailbox already
	ErrCrowded = errors.New("somebody else used this number already")
	// ErrNobody: there's no mailbox with this number (only Ferrix's own meeting point says so)
	ErrNobody  = errors.New("nobody waits with this number")
	ErrClosed  = errors.New("closed")
	ErrTooMuch = errors.New("more than belongs in a mailbox")
)

// Event is a message of the other side's.
type Event struct {
	Side, Phase string
	Body        []byte
}

// Place is where two sides leave each other messages: a mailbox on the meeting
// point, or on this computer for the same network (Lobby).
type Place interface {
	Add(phase string, body []byte) error
	Events() <-chan Event
	// Number that the other side needs; waits for it
	Number(ctx context.Context) (string, error)
	// Done is closed when the place is gone; Err says why
	Done() <-chan struct{}
	Err() error
	Close(mood string)
}

// How long one answer may take (see Trying)
const slowAnswer = 25 * time.Second

// How often a quiet connection says that it's there, and how long the answer may take
var SignOfLife, SignAnswer = 40 * time.Second, 15 * time.Second

// Waits before the second, third … try
var backoff = []time.Duration{2 * time.Second, 6 * time.Second, 15 * time.Second, 30 * time.Second}

type note struct {
	phase string
	body  []byte
	acked bool
}

// Box is a mailbox on the meeting point.
type Box struct {
	url, side string
	log       func(string, ...any)

	mu        sync.Mutex
	nameplate string
	id        string
	allocated bool // asked for a number already (never twice)
	released  bool // the number was given back, or that was asked for
	let       bool // …and the server said so
	notes     []*note
	seen      map[string]bool
	conn      *websocket.Conn
	err       error
	mood      string // set: closing
	wake      chan struct{}

	events   chan Event
	numbered chan struct{}
	open     chan struct{} // closed once the mailbox is open
	openOnce sync.Once
	done     chan struct{}
	onOpen   func(nameplate, mailbox string)
	cancel   context.CancelFunc
	tries    int
	once     bool
	trying   bool // a connection is there, or on its way
}

var plainNumber = regexp.MustCompile(`^[0-9]{1,6}$`)

// Address: is this a place a mailbox can be at?
func Address(s string) error {
	u, err := url.Parse(s)
	if err != nil {
		return err
	}
	if (u.Scheme != "wss" && u.Scheme != "ws") || u.Host == "" || u.User != nil || u.Fragment != "" || u.RawQuery != "" || len(s) > 200 {
		return errors.New("not a meeting point's address")
	}
	return nil
}

// New opens a mailbox on the server at address. With number "" it asks for a
// new number (the side that needs help); otherwise it goes to that one.
// onOpen hears the mailbox's name, so that it can be closed after a crash.
func New(address, side, number string, onOpen func(nameplate, mailbox string), log func(string, ...any)) (*Box, error) {
	if err := Address(address); err != nil {
		return nil, err
	}
	if number != "" && !plainNumber.MatchString(number) {
		return nil, errors.New("not a number")
	}
	if log == nil {
		log = func(string, ...any) {}
	}
	ctx, cancel := context.WithCancel(context.Background())
	b := &Box{url: address, side: side, log: log, nameplate: number, seen: map[string]bool{}, wake: make(chan struct{}, 1),
		events: make(chan Event, 16), numbered: make(chan struct{}), open: make(chan struct{}), done: make(chan struct{}), onOpen: onOpen, cancel: cancel}
	if number != "" {
		close(b.numbered)
	}
	go b.run(ctx)
	return b, nil
}

func (b *Box) Events() <-chan Event  { return b.events }
func (b *Box) Done() <-chan struct{} { return b.done }

// Open is closed once the mailbox is open: from then on the other side can come.
func (b *Box) Open() <-chan struct{} { return b.open }

func (b *Box) Err() error {
	b.mu.Lock()
	defer b.mu.Unlock()
	return b.err
}

func (b *Box) Number(ctx context.Context) (string, error) {
	select {
	case <-b.numbered:
		b.mu.Lock()
		defer b.mu.Unlock()
		return b.nameplate, nil
	case <-b.done:
		return "", b.Err()
	case <-ctx.Done():
		return "", ctx.Err()
	}
}

// Add leaves a message, now or as soon as the mailbox is open.
func (b *Box) Add(phase string, body []byte) error {
	b.mu.Lock()
	defer b.mu.Unlock()
	if b.mood != "" || b.err != nil {
		return ErrClosed
	}
	if len(body) > MaxBody || len(b.notes) >= MaxAdds {
		return ErrTooMuch
	}
	b.notes = append(b.notes, &note{phase: phase, body: body})
	b.poke()
	return nil
}

// Trying: the meeting point is being asked just now, and hasn't said no. It's a small server that
// many share; on a busy day an answer takes it 10 or 20 seconds (seen on 18 December 2026).
func (b *Box) Trying() bool { b.mu.Lock(); defer b.mu.Unlock(); return b.trying }

func (b *Box) setTrying(on bool) { b.mu.Lock(); b.trying = on; b.mu.Unlock() }

// OneTry: a computer on this network that doesn't answer isn't asked again.
func (b *Box) OneTry() { b.mu.Lock(); b.once = true; b.mu.Unlock() }

// Close empties and closes the mailbox, with Magic Wormhole's word for how it
// went: happy, lonely (nobody came), scary (a wrong code), errory.
func (b *Box) Close(mood string) {
	b.mu.Lock()
	if b.mood == "" {
		b.mood = mood
	}
	b.poke()
	b.mu.Unlock()
	select {
	case <-b.done:
	case <-time.After(4 * time.Second):
		b.cancel()
		<-b.done
	}
}

func (b *Box) poke() {
	select {
	case b.wake <- struct{}{}:
	default:
	}
}

func (b *Box) closing() bool {
	b.mu.Lock()
	defer b.mu.Unlock()
	return b.mood != ""
}

func (b *Box) run(ctx context.Context) {
	defer close(b.done)
	defer b.cancel()
	for {
		b.tries++
		b.setTrying(true)
		err := b.visit(ctx)
		b.setTrying(false)
		if err == nil || errors.Is(err, ErrRefused) || errors.Is(err, ErrCrowded) || errors.Is(err, ErrNobody) || errors.Is(err, ErrTooMuch) || ctx.Err() != nil {
			b.finish(err)
			return
		}
		b.log("meeting point: %v", err)
		b.mu.Lock()
		// Nothing of ours is there yet, and nothing is wanted there any more
		gone := b.mood != "" && (b.id == "" || b.tries > 2)
		// Asked for a number and cut off before the answer: a second one would
		// leave the first behind
		lost := (b.allocated && b.nameplate == "") || (b.once && b.id == "")
		b.mu.Unlock()
		if gone {
			b.finish(nil)
			return
		}
		if lost || b.tries >= MaxTries {
			b.finish(ErrUnreachable)
			return
		}
		wait := backoff[min(b.tries-1, len(backoff)-1)]
		wait += time.Duration(rand.Int63n(int64(wait)/4 + 1))
		if b.closing() {
			wait = 500 * time.Millisecond
		}
		timer := time.NewTimer(wait)
		for waiting := true; waiting; {
			select {
			case <-timer.C:
				waiting = false
			case <-b.wake:
				if b.closing() {
					timer.Stop()
					waiting = false
				}
			case <-ctx.Done():
				timer.Stop()
				waiting = false
			}
		}
	}
}

func (b *Box) finish(err error) {
	b.mu.Lock()
	defer b.mu.Unlock()
	if b.err == nil {
		if err == nil {
			err = ErrClosed
		}
		b.err = err
	}
}

type outgoing struct {
	Type          string   `json:"type"`
	ID            string   `json:"id"`
	AppID         string   `json:"appid,omitempty"`
	Side          string   `json:"side,omitempty"`
	ClientVersion []string `json:"client_version,omitempty"`
	Nameplate     string   `json:"nameplate,omitempty"`
	Mailbox       string   `json:"mailbox,omitempty"`
	Phase         string   `json:"phase,omitempty"`
	Body          string   `json:"body,omitempty"`
	Mood          string   `json:"mood,omitempty"`
}

type incoming struct {
	Type    string `json:"type"`
	Welcome struct {
		Error      string                     `json:"error"`
		Permission map[string]json.RawMessage `json:"permission-required"`
	} `json:"welcome"`
	Nameplate string `json:"nameplate"`
	Mailbox   string `json:"mailbox"`
	Side      string `json:"side"`
	Phase     string `json:"phase"`
	Body      string `json:"body"`
	Error     string `json:"error"`
}

// Appid is the application's name at the meeting point (proof.AppID).
var AppID string

// where: Ferrix's own meeting point (../../meeting) has places all over the world, and the
// number says which one has the mailbox. Its address is a locked one (wss); the public one's isn't.
func (b *Box) where() string {
	b.mu.Lock()
	defer b.mu.Unlock()
	if b.nameplate != "" && strings.HasPrefix(b.url, "wss:") {
		return b.url + "?n=" + b.nameplate
	}
	return b.url
}

// One connection, from the welcome to the end. nil: closed as wanted.
func (b *Box) visit(ctx context.Context) error {
	ctx, cancel := context.WithCancel(ctx)
	defer cancel()
	dialCtx, dialed := context.WithTimeout(ctx, slowAnswer)
	conn, _, err := websocket.Dial(dialCtx, b.where(), &websocket.DialOptions{
		CompressionMode: websocket.CompressionDisabled,
		// No cookies, no redirects to somewhere else, no proxy of the environment's
		HTTPClient: &http.Client{Transport: &http.Transport{}, CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }},
	})
	dialed()
	if err != nil {
		return fmt.Errorf("no connection: %w", err)
	}
	conn.SetReadLimit(maxMessage)
	defer conn.CloseNow()

	in := make(chan incoming)
	readErr := make(chan error, 1)
	go func() {
		for {
			_, raw, err := conn.Read(ctx)
			if err != nil {
				readErr <- err
				return
			}
			var m incoming
			if err := json.Unmarshal(raw, &m); err != nil {
				readErr <- fmt.Errorf("not a mailbox's message: %w", err)
				return
			}
			select {
			case in <- m:
			case <-ctx.Done():
				return
			}
		}
	}()
	count := 0
	send := func(m outgoing) error {
		count++
		m.ID = fmt.Sprintf("%04x", count)
		raw, err := json.Marshal(m)
		if err != nil {
			return err
		}
		wctx, done := context.WithTimeout(ctx, 10*time.Second)
		defer done()
		return conn.Write(wctx, websocket.MessageText, raw)
	}

	// Our own meeting point sleeps while somebody waits, and a home's router forgets a line on
	// which nothing is said: a sign of life now and then (the public server does it itself)
	if strings.HasPrefix(b.url, "wss:") {
		go func() {
			for {
				select {
				case <-ctx.Done():
					return
				case <-time.After(SignOfLife):
				}
				pctx, done := context.WithTimeout(ctx, SignAnswer)
				err := conn.Ping(pctx)
				done()
				if err != nil {
					_ = conn.CloseNow() // (the reader above says so)
					return
				}
			}
		}()
	}

	welcomed, opened := false, false
	closeSent, closed, releaseSent, released := false, false, false, false
	asked := time.NewTimer(slowAnswer) // the server's answer to what was asked last
	defer asked.Stop()
	waiting := true
	got := 0

	ask := func(m outgoing) error {
		waiting = true
		asked.Reset(slowAnswer)
		return send(m)
	}
	leave := func() error {
		for _, n := range b.notes {
			if n.acked || !opened {
				continue
			}
			n.acked = true
			if err := send(outgoing{Type: "add", Phase: n.phase, Body: hex.EncodeToString(n.body)}); err != nil {
				return err
			}
		}
		return nil
	}
	// What there is to say once the mailbox is open, or while it's closed
	say := func() error {
		b.mu.Lock()
		defer b.mu.Unlock()
		if !welcomed {
			if b.mood != "" && b.nameplate == "" {
				return ErrClosed
			}
			return nil
		}
		if b.mood != "" {
			if closeSent {
				return nil
			}
			if b.id == "" { // its name is on its way: without it, nothing can be closed
				return nil
			}
			// What was left last still goes (with it the other side learns that the
			// code was wrong, instead of waiting). Not after a change of mind: a
			// first note that arrives now would only use the code up
			if b.mood != "lonely" {
				if err := leave(); err != nil {
					return err
				}
			}
			closeSent = true
			if !b.let && !releaseSent {
				releaseSent = true
				b.released = true
				if err := send(outgoing{Type: "release", Nameplate: b.nameplate}); err != nil {
					return err
				}
			} else {
				released = true
			}
			return ask(outgoing{Type: "close", Mailbox: b.id, Mood: b.mood})
		}
		if !opened {
			return nil
		}
		return leave()
	}

	for {
		if closeSent && closed && (released || !releaseSent) {
			_ = conn.Close(websocket.StatusNormalClosure, "")
			return nil
		}
		select {
		case <-ctx.Done():
			return ctx.Err()
		case <-asked.C:
			if waiting {
				return errors.New("no answer")
			}
		case err := <-readErr:
			// Not delivered for sure: again with the next connection (the server
			// keeps one copy of each side's phase for us: seen)
			b.mu.Lock()
			for _, n := range b.notes {
				if !b.seen[b.side+"/"+n.phase] {
					n.acked = false
				}
			}
			b.mu.Unlock()
			return fmt.Errorf("cut off: %w", err)
		case <-b.wake:
			if err := say(); err != nil {
				if errors.Is(err, ErrClosed) {
					return nil
				}
				return err
			}
		case m := <-in:
			got++
			if got > maxMessages {
				return ErrTooMuch
			}
			switch m.Type {
			case "welcome":
				if welcomed {
					return errors.New("welcomed twice")
				}
				if m.Welcome.Error != "" {
					b.log("the meeting point says: %.200q", m.Welcome.Error)
					return ErrRefused
				}
				if len(m.Welcome.Permission) > 0 {
					if _, none := m.Welcome.Permission["none"]; !none {
						b.log("the meeting point wants a permission Ferrix doesn't have")
						return ErrRefused
					}
				}
				welcomed = true
				if err := send(outgoing{Type: "bind", AppID: AppID, Side: b.side, ClientVersion: []string{"ferrix-help", "1"}}); err != nil {
					return err
				}
				b.mu.Lock()
				number, id, over := b.nameplate, b.id, b.mood != ""
				wasReleased, again := b.released, b.released && !b.let && b.mood == ""

				if number == "" && !over {
					b.allocated = true
				}
				b.mu.Unlock()
				var err error
				switch {
				case over && number == "":
					return nil
				case number == "":
					err = ask(outgoing{Type: "allocate"})
				case id == "" || !wasReleased:
					err = ask(outgoing{Type: "claim", Nameplate: number})
				default:
					opened = true
					b.openOnce.Do(func() { close(b.open) })
					waiting = false
					err = send(outgoing{Type: "open", Mailbox: id})
				}
				if err != nil {
					return err
				}
				if opened {
					if again { // asked for on a connection that dropped
						releaseSent = true
						if err := send(outgoing{Type: "release", Nameplate: number}); err != nil {
							return err
						}
					}
					if err := say(); err != nil {
						return err
					}
				}
			case "allocated":
				if !plainNumber.MatchString(m.Nameplate) {
					return ErrRefused
				}
				b.mu.Lock()
				if b.nameplate != "" {
					b.mu.Unlock()
					return errors.New("a number nobody asked for")
				}
				b.nameplate = m.Nameplate
				b.mu.Unlock()
				close(b.numbered)
				// (also when it's cancelled meanwhile: the mailbox behind the number
				// has to be known to be closed)
				if err := ask(outgoing{Type: "claim", Nameplate: m.Nameplate}); err != nil {
					return err
				}
			case "claimed":
				if m.Mailbox == "" || len(m.Mailbox) > 100 {
					return ErrRefused
				}
				b.mu.Lock()
				first := b.id == ""
				if !first && b.id != m.Mailbox { // another mailbox under the same number: not ours
					b.mu.Unlock()
					return ErrCrowded
				}
				b.id = m.Mailbox
				number := b.nameplate
				b.mu.Unlock()
				if first && b.onOpen != nil {
					b.onOpen(number, m.Mailbox)
				}
				waiting = false
				opened = true
				b.openOnce.Do(func() { close(b.open) })
				if err := send(outgoing{Type: "open", Mailbox: m.Mailbox}); err != nil {
					return err
				}
				if err := say(); err != nil {
					return err
				}
			case "message":
				if !opened || len(m.Side) > 64 || len(m.Phase) > 32 || m.Side == "" {
					continue
				}
				key := m.Side + "/" + m.Phase
				b.mu.Lock()
				known := b.seen[key]
				b.seen[key] = true
				b.mu.Unlock()
				if known || m.Side == b.side {
					continue
				}
				body, err := hex.DecodeString(m.Body)
				if err != nil || len(body) > 2*MaxBody {
					body = nil // (the proof fails on it)
				}
				// Somebody is here: the number isn't needed any more
				b.mu.Lock()
				release := !b.released && b.mood == ""
				if release {
					b.released = true
				}
				number := b.nameplate
				b.mu.Unlock()
				if release {
					releaseSent = true
					if err := send(outgoing{Type: "release", Nameplate: number}); err != nil {
						return err
					}
				}
				select {
				case b.events <- Event{Side: m.Side, Phase: m.Phase, Body: body}:
				default:
					return ErrTooMuch
				}
			case "released":
				released = true
				b.mu.Lock()
				b.let = true
				b.mu.Unlock()
				waiting = waiting && closeSent && !closed
			case "closed":
				closed = true
				waiting = false
			case "error":
				b.log("the meeting point says: %.200q", m.Error)
				if b.closing() {
					return nil
				}
				switch m.Error {
				case "crowded":
					return ErrCrowded
				case "nobody":
					return ErrNobody
				}
				return ErrRefused
			case "ack", "pong", "nameplates":
			default:
				// (newer servers may say more; nothing here needs it)
			}
		}
	}
}

// Tidy closes a mailbox that a crashed program left open.
func Tidy(address, side, nameplate, mailbox string, log func(string, ...any)) error {
	if err := Address(address); err != nil {
		return err
	}
	if !plainNumber.MatchString(nameplate) || mailbox == "" || len(mailbox) > 100 || len(side) > 64 {
		return errors.New("not a mailbox")
	}
	if log == nil {
		log = func(string, ...any) {}
	}
	ctx, cancel := context.WithCancel(context.Background())
	b := &Box{url: address, side: side, log: log, nameplate: nameplate, id: mailbox, seen: map[string]bool{}, wake: make(chan struct{}, 1),
		events: make(chan Event, 16), numbered: make(chan struct{}), open: make(chan struct{}), done: make(chan struct{}), cancel: cancel, mood: "errory", tries: 1,
		// Straight to the mailbox: claiming the number again could open a new one
		released: true}
	close(b.numbered)
	b.poke()
	go b.run(ctx)
	select {
	case <-b.done:
	case <-time.After(20 * time.Second):
		cancel()
		<-b.done
	}
	if err := b.Err(); !errors.Is(err, ErrClosed) {
		return err
	}
	return nil
}
