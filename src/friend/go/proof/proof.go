// SPDX-License-Identifier: GPL-3.0-or-later

// Package proof is how two computers show each other that they know the same
// code without telling it to anyone in between: SPAKE2 as Magic Wormhole does
// it (its symmetric form on Ed25519, the same keys for each message, the same
// sealed boxes), so nothing here is of Zirah's own making. The help page on
// Zirah's website runs this very code in the browser.
//
// One Exchange is one try. It can be finished once: a code that met a wrong
// one is dead, whoever sent it.
package proof

import (
	"crypto/rand"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"io"

	"golang.org/x/crypto/hkdf"
	"golang.org/x/crypto/nacl/secretbox"
	"salsa.debian.org/vasudev/gospake2"
)

// AppID names Zirah's help to the meeting point: only programs with the same
// one meet there. It is part of the proof too.
const AppID = "shafqatu.github.io/Zirah/help-v1"

// The largest sealed note that is opened (a connection's details are 2 to 6 KB)
const MaxNote = 24 * 1024

var (
	ErrWrong = errors.New("the other side doesn't know this code")
	ErrUsed  = errors.New("this code was tried already")
	ErrEarly = errors.New("nothing was proved yet")
)

// Exchange is one try at a code.
type Exchange struct {
	side  string
	spake *gospake2.SPAKE2
	start string
	key   []byte
	done  bool
}

type pakeBody struct {
	V1 string `json:"pake_v1"`
}

// NewSide is a name for one side of one try: ten random hex digits, nothing
// about the computer or the person.
func NewSide() string {
	b := make([]byte, 5)
	if _, err := io.ReadFull(rand.Reader, b); err != nil {
		panic(err)
	}
	return hex.EncodeToString(b)
}

// New starts a try at the whole code ("42-teapot-lantern-anchor").
func New(code, side string) *Exchange {
	e := &Exchange{side: side}
	s := gospake2.SPAKE2Symmetric(gospake2.NewPassword(code), gospake2.NewIdentityS(AppID))
	e.spake = &s
	out, _ := json.Marshal(pakeBody{V1: hex.EncodeToString(s.Start())})
	e.start = string(out)
	return e
}

// Side is this side's name.
func (e *Exchange) Side() string { return e.side }

// Start is the "pake" message for the other side. It tells nothing of the code.
func (e *Exchange) Start() []byte { return []byte(e.start) }

// Finish takes the other side's "pake" message. It can be called once. No
// error here doesn't mean the code was right: the first note that opens does.
func (e *Exchange) Finish(body []byte) error {
	if e.done {
		return ErrUsed
	}
	e.done = true
	if len(body) > 1024 {
		return ErrWrong
	}
	var in pakeBody
	if err := json.Unmarshal(body, &in); err != nil {
		return ErrWrong
	}
	msg, err := hex.DecodeString(in.V1)
	if err != nil || len(msg) != 33 {
		return ErrWrong
	}
	key, err := finish(e.spake, msg)
	e.spake = nil
	if err != nil {
		return ErrWrong
	}
	e.key = key
	return nil
}

// A message that isn't a point on the curve must not stop the program
func finish(s *gospake2.SPAKE2, msg []byte) (key []byte, err error) {
	defer func() {
		if recover() != nil {
			key, err = nil, ErrWrong
		}
	}()
	return s.Finish(msg)
}

func (e *Exchange) phaseKey(side, phase string) *[32]byte {
	s, p := sha256.Sum256([]byte(side)), sha256.Sum256([]byte(phase))
	purpose := append([]byte("wormhole:phase:"), s[:]...)
	purpose = append(purpose, p[:]...)
	var out [32]byte
	if _, err := io.ReadFull(hkdf.New(sha256.New, e.key, nil, purpose), out[:]); err != nil {
		panic(err)
	}
	return &out
}

// Seal locks a note of this side's for the other one.
func (e *Exchange) Seal(phase string, plain []byte) ([]byte, error) {
	if e.key == nil {
		return nil, ErrEarly
	}
	var nonce [24]byte
	if _, err := io.ReadFull(rand.Reader, nonce[:]); err != nil {
		return nil, err
	}
	return secretbox.Seal(nonce[:], plain, &nonce, e.phaseKey(e.side, phase)), nil
}

// Open opens a note of the other side's. ErrWrong means that the other side
// doesn't know the code, or that someone in between changed something.
func (e *Exchange) Open(side, phase string, box []byte) ([]byte, error) {
	if e.key == nil {
		return nil, ErrEarly
	}
	if len(box) < 24+secretbox.Overhead || len(box) > MaxNote || side == e.side {
		return nil, ErrWrong
	}
	var nonce [24]byte
	copy(nonce[:], box)
	plain, ok := secretbox.Open(nil, box[24:], &nonce, e.phaseKey(side, phase))
	if !ok {
		return nil, ErrWrong
	}
	return plain, nil
}

// Forget drops the keys.
func (e *Exchange) Forget() {
	for i := range e.key {
		e.key[i] = 0
	}
	e.key, e.spake, e.done = nil, nil, true
}
