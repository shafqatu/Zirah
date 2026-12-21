// SPDX-License-Identifier: GPL-3.0-or-later

// Package visit is one visit, from either side: the code proved over a mailbox,
// then a direct, locked connection between the two computers, with the screen
// one way and short messages both ways. zirah-friend-line runs it, with the
// internet but without the person's files or their screen; its parent (the
// desktop, or the window "Help a friend") talks to it over a pipe and takes
// what it says as a stranger's.
package visit

import (
	"bufio"
	"encoding/binary"
	"encoding/json"
	"errors"
	"io"
	"sync"
)

// A pipe between the line and its parent: a length (4 bytes, little end
// first, counting what follows), a kind, the rest.
const (
	KindJSON  = 'j'
	KindVideo = 'v' // 4 bytes of milliseconds, then one VP8 picture
	KindFile  = 'f' // the next bytes of the open file

	maxJSON  = 64 * 1024
	maxVideo = 4 << 20
	maxBytes = 64 * 1024
)

var errPipe = errors.New("not our pipe's")

type Pipe struct {
	r  *bufio.Reader
	mu sync.Mutex
	w  io.Writer
	// Closed when the parent is gone, whatever the pipe itself says
	gone chan struct{}
	once sync.Once
}

// Gone ends the visit as the pipe's end does.
func (p *Pipe) Gone() { p.once.Do(func() { close(p.gone) }) }

func NewPipe(r io.Reader, w io.Writer) *Pipe { return &Pipe{r: bufio.NewReaderSize(r, 1<<16), w: w, gone: make(chan struct{})} }

func (p *Pipe) Read() (byte, []byte, error) {
	var head [5]byte
	if _, err := io.ReadFull(p.r, head[:]); err != nil {
		return 0, nil, err
	}
	n := binary.LittleEndian.Uint32(head[:4])
	kind := head[4]
	most := map[byte]uint32{KindJSON: maxJSON, KindVideo: maxVideo, KindFile: maxBytes}[kind]
	if n < 1 || n-1 > most {
		return 0, nil, errPipe
	}
	body := make([]byte, n-1)
	if _, err := io.ReadFull(p.r, body); err != nil {
		return 0, nil, err
	}
	return kind, body, nil
}

func (p *Pipe) Write(kind byte, body []byte) error {
	head := make([]byte, 5, 5+len(body))
	binary.LittleEndian.PutUint32(head, uint32(len(body)+1))
	head[4] = kind
	p.mu.Lock()
	defer p.mu.Unlock()
	_, err := p.w.Write(append(head, body...))
	return err
}

func (p *Pipe) Say(v any) {
	raw, err := json.Marshal(v)
	if err == nil {
		_ = p.Write(KindJSON, raw)
	}
}
