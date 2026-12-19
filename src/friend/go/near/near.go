// SPDX-License-Identifier: GPL-3.0-or-later

// Package near finds the computer that asks for help on the same network, by
// its number, with the usual way devices on a home network find each other
// (multicast DNS, RFC 6762, port 5353, which Ferrix's firewall lets in).
//
// The computer that asks for help never announces itself: it answers, while
// its code lives, and only somebody who asks for its very number. The number
// is no secret (the meeting point knows it too); the three pictures are never
// said.
package near

import (
	"context"
	"errors"
	"net"
	"net/netip"
	"strconv"
	"sync"
	"syscall"
	"time"

	"golang.org/x/net/dns/dnsmessage"
	"golang.org/x/net/ipv4"
)

const (
	service   = "._ferrix-help._tcp.local."
	maxPacket = 1500
	maxFound  = 4
)

var group = &net.UDPAddr{IP: net.IPv4(224, 0, 0, 251), Port: 5353}

// Name that stands for a number
func name(number string) string { return "n" + number + service }

// Beside Avahi and others on the same port
func open() (*ipv4.PacketConn, net.PacketConn, []net.Interface, error) {
	lc := net.ListenConfig{Control: func(_, _ string, c syscall.RawConn) error {
		var err error
		cerr := c.Control(func(fd uintptr) {
			if err = syscall.SetsockoptInt(int(fd), syscall.SOL_SOCKET, syscall.SO_REUSEADDR, 1); err == nil {
				err = syscall.SetsockoptInt(int(fd), syscall.SOL_SOCKET, 0xf /* SO_REUSEPORT */, 1)
			}
		})
		return errors.Join(cerr, err)
	}}
	c, err := lc.ListenPacket(context.Background(), "udp4", "224.0.0.251:5353")
	if err != nil {
		return nil, nil, nil, err
	}
	p := ipv4.NewPacketConn(c)
	all, err := net.Interfaces()
	var on []net.Interface
	for _, i := range all {
		if i.Flags&net.FlagUp == 0 || i.Flags&net.FlagMulticast == 0 || i.Flags&net.FlagPointToPoint != 0 {
			continue
		}
		if p.JoinGroup(&i, &net.UDPAddr{IP: group.IP}) == nil {
			on = append(on, i)
		}
	}
	if len(on) == 0 {
		_ = c.Close()
		return nil, nil, nil, errors.Join(errors.New("no network"), err)
	}
	_ = p.SetControlMessage(ipv4.FlagInterface, true)
	_ = p.SetMulticastTTL(255)
	_ = p.SetMulticastLoopback(true)
	return p, c, on, nil
}

func send(p *ipv4.PacketConn, i *net.Interface, raw []byte) {
	_, _ = p.WriteTo(raw, &ipv4.ControlMessage{IfIndex: i.Index}, group)
}

// asks: is this packet a question for this number?
func asks(raw []byte, number string) bool {
	var d dnsmessage.Parser
	h, err := d.Start(raw)
	if err != nil || h.Response {
		return false
	}
	for n := 0; n < 16; n++ {
		q, err := d.Question()
		if err != nil {
			return false
		}
		if q.Type == dnsmessage.TypeSRV && q.Name.String() == name(number) {
			return true
		}
	}
	return false
}

func question(number string) []byte {
	n, err := dnsmessage.NewName(name(number))
	if err != nil {
		return nil
	}
	raw, _ := (&dnsmessage.Message{Questions: []dnsmessage.Question{{Name: n, Type: dnsmessage.TypeSRV, Class: dnsmessage.ClassINET}}}).Pack()
	return raw
}

func answer(number string, port int) []byte {
	n, err := dnsmessage.NewName(name(number))
	if err != nil {
		return nil
	}
	raw, _ := (&dnsmessage.Message{Header: dnsmessage.Header{Response: true, Authoritative: true}, Answers: []dnsmessage.Resource{{
		Header: dnsmessage.ResourceHeader{Name: n, Class: dnsmessage.ClassINET, TTL: 1}, Body: &dnsmessage.SRVResource{Port: uint16(port), Target: n},
	}}}).Pack()
	return raw
}

// answered: the port, if this packet answers for this number
func answered(raw []byte, number string) int {
	var d dnsmessage.Parser
	h, err := d.Start(raw)
	if err != nil || !h.Response || d.SkipAllQuestions() != nil {
		return 0
	}
	for n := 0; n < 16; n++ {
		r, err := d.AnswerHeader()
		if err != nil {
			return 0
		}
		if r.Type != dnsmessage.TypeSRV || r.Name.String() != name(number) {
			if d.SkipAnswer() != nil {
				return 0
			}
			continue
		}
		s, err := d.SRVResource()
		if err != nil {
			return 0
		}
		return int(s.Port)
	}
	return 0
}

// Answer answers for a number until ctx ends.
func Answer(ctx context.Context, number string, port int) error {
	p, c, on, err := open()
	if err != nil {
		return err
	}
	go func() { <-ctx.Done(); _ = c.Close() }()
	reply := answer(number, port)
	last := map[int]time.Time{}
	buf := make([]byte, maxPacket)
	for {
		n, cm, _, err := p.ReadFrom(buf)
		if err != nil {
			if ctx.Err() != nil {
				return nil
			}
			return err
		}
		if !asks(buf[:n], number) {
			continue
		}
		for i := range on {
			if cm != nil && cm.IfIndex != 0 && on[i].Index != cm.IfIndex {
				continue
			}
			if now := time.Now(); now.Sub(last[on[i].Index]) > 200*time.Millisecond {
				last[on[i].Index] = now
				send(p, &on[i], reply)
			}
		}
	}
}

// Find asks this network for a number; the answers' addresses, soonest first.
func Find(ctx context.Context, number string) []string {
	p, c, on, err := open()
	if err != nil {
		return nil
	}
	ctx, cancel := context.WithTimeout(ctx, 1200*time.Millisecond)
	defer cancel()
	go func() { <-ctx.Done(); _ = c.Close() }()
	ask := question(number)
	go func() {
		for _, wait := range []time.Duration{0, 250 * time.Millisecond, 400 * time.Millisecond} {
			select {
			case <-ctx.Done():
				return
			case <-time.After(wait):
			}
			for i := range on {
				send(p, &on[i], ask)
			}
		}
	}()
	var found []string
	var once sync.Once
	buf := make([]byte, maxPacket)
	for len(found) < maxFound {
		n, _, from, err := p.ReadFrom(buf)
		if err != nil {
			break
		}
		port := answered(buf[:n], number)
		u, ok := from.(*net.UDPAddr)
		if port == 0 || !ok || u.Port != 5353 {
			continue
		}
		address := netip.AddrPortFrom(u.AddrPort().Addr().Unmap(), uint16(port)).String()
		known := false
		for _, f := range found {
			known = known || f == address
		}
		if known {
			continue
		}
		found = append(found, address)
		// One is enough; a moment more for a second way to the same computer
		once.Do(func() { time.AfterFunc(250*time.Millisecond, cancel) })
	}
	return found
}

// Local says whether an address is one of a home network's (RFC 1918 and
// link-local), for what's shown to the person.
func Local(address string) bool {
	host, port, err := net.SplitHostPort(address)
	if err != nil {
		return false
	}
	if n, err := strconv.Atoi(port); err != nil || n < 1 || n > 65535 {
		return false
	}
	a, err := netip.ParseAddr(host)
	return err == nil && (a.IsPrivate() || a.IsLinkLocalUnicast() || a.IsLoopback())
}
