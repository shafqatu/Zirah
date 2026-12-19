// SPDX-License-Identifier: GPL-3.0-or-later

// The help page's proof (website/help/proof.js) is the desktop's, written again in
// JavaScript. This holds the two together, for src/friend/tests/page.mjs; it's never installed.
//
//	twin vectors N    N tries at a code with numbers that aren't random, as JSON: what
//	                  each side says, to be found again by the page (tests/proof.json)
//	twin talk         plays the other side: a line {"code","side","start"} in, its own
//	                  {"side","start","note"} out; then {"note"} in, {"text","ok"} out
package main

import (
	"bufio"
	"crypto/rand"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"os"
	"strconv"

	"ferrix.local/friend/proof"
)

// numbers is a row of bytes that's always the same for the same name, and keeps what was read
type numbers struct {
	seed string
	n    uint64
	left []byte
	read []byte
}

func (r *numbers) Read(b []byte) (int, error) {
	for i := range b {
		if len(r.left) == 0 {
			h := sha256.Sum256(binary.BigEndian.AppendUint64([]byte(r.seed), r.n))
			r.left, r.n = h[:], r.n+1
		}
		b[i], r.left = r.left[0], r.left[1:]
	}
	r.read = append(r.read, b...)
	return len(b), nil
}

type half struct {
	Random string `json:"random"` // in the order it's used: the side's name, its secret number, the note's
	Side   string `json:"side"`
	Start  string `json:"start"`
	Note   string `json:"note"` // "version", sealed
}

type vector struct {
	Code string `json:"code"`
	Text string `json:"text"`
	A    half   `json:"a"`
	B    half   `json:"b"`
}

func must(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, "twin:", err)
		os.Exit(1)
	}
}

func vectors(n int) {
	real := rand.Reader
	defer func() { rand.Reader = real }()
	codes := []string{"42-teapot-lantern-anchor", "7-bowtie-teddybear-icecream", "999999-a-b-c"}
	out := make([]vector, n)
	for i := range out {
		v := &out[i]
		v.Code = codes[i%len(codes)]
		if i >= len(codes) {
			v.Code = strconv.Itoa(i) + v.Code[len(strconv.Itoa(i%10)):]
		}
		v.Text = fmt.Sprintf(`{"n":%d,"s":"سلام %d ☂"}`, i, i*i)
		var ex [2]*proof.Exchange
		var from [2]*numbers
		for k, h := range []*half{&v.A, &v.B} {
			from[k] = &numbers{seed: fmt.Sprint(i, "ab"[k:k+1])}
			rand.Reader = from[k]
			h.Side = proof.NewSide()
			ex[k] = proof.New(v.Code, h.Side)
			h.Start = hex.EncodeToString(ex[k].Start())
		}
		start := [2][]byte{ex[0].Start(), ex[1].Start()}
		for k, h := range []*half{&v.A, &v.B} {
			must(ex[k].Finish(start[1-k]))
			rand.Reader = from[k]
			note, err := ex[k].Seal("version", []byte(v.Text))
			must(err)
			h.Note, h.Random = hex.EncodeToString(note), hex.EncodeToString(from[k].read)
		}
	}
	e := json.NewEncoder(os.Stdout)
	e.SetEscapeHTML(false)
	for i := range out {
		must(e.Encode(out[i]))
	}
}

func talk() {
	in := bufio.NewScanner(os.Stdin)
	in.Buffer(nil, 1<<20)
	out := json.NewEncoder(os.Stdout)
	var ex *proof.Exchange
	other := ""
	for in.Scan() {
		var m struct{ Code, Side, Start, Note string }
		must(json.Unmarshal(in.Bytes(), &m))
		if m.Note != "" {
			note, err := hex.DecodeString(m.Note)
			must(err)
			text, err := ex.Open(other, "0", note)
			must(out.Encode(map[string]any{"text": string(text), "ok": err == nil}))
			continue
		}
		start, err := hex.DecodeString(m.Start)
		must(err)
		side := proof.NewSide()
		ex, other = proof.New(m.Code, side), m.Side
		mine := ex.Start()
		must(ex.Finish(start))
		note, err := ex.Seal("version", []byte("hello from Go"))
		must(err)
		must(out.Encode(map[string]string{"side": side, "start": hex.EncodeToString(mine), "note": hex.EncodeToString(note)}))
	}
}

func main() {
	if len(os.Args) == 3 && os.Args[1] == "vectors" {
		n, err := strconv.Atoi(os.Args[2])
		must(err)
		vectors(n)
	} else if len(os.Args) == 2 && os.Args[1] == "talk" {
		talk()
	} else {
		fmt.Fprintln(os.Stderr, "usage: twin vectors N | talk")
		os.Exit(2)
	}
}
