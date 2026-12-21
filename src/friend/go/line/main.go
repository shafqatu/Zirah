// SPDX-License-Identifier: GPL-3.0-or-later

// zirah-friend-line: the line between two computers while a friend helps
// ("Get help from a friend", ../../CONTRACT.md). One visit, then it ends.
//
// Started behind zirah-seal's walls (spec "friend") by the desktop or by the
// window "Help a friend", which talk to it over its standard input and output:
// it has the network, and nothing else of the person's.
package main

import (
	"fmt"
	"os"
	"os/signal"
	"runtime"
	"syscall"
	"time"

	"zirah.local/friend/visit"
)

func main() {
	pipe := visit.NewPipe(os.Stdin, os.Stdout)
	// When the parent goes down the line ends with it: it closes its mailbox and hangs up,
	// which takes a moment, and then it's gone, done or not. The pipe's end says so as
	// well; the kernel's word (PR_SET_PDEATHSIG, kept by this thread, which stays) doesn't
	// depend on who else might hold that pipe. Writing to a parent that's gone is an error
	// like any other, not the end in the middle of hanging up.
	runtime.LockOSThread()
	signal.Ignore(syscall.SIGPIPE)
	term := make(chan os.Signal, 1)
	signal.Notify(term, syscall.SIGTERM)
	_, _, _ = syscall.RawSyscall(syscall.SYS_PRCTL, syscall.PR_SET_PDEATHSIG, uintptr(syscall.SIGTERM), 0)
	go func() {
		<-term
		pipe.Gone()
		time.Sleep(3 * time.Second)
		os.Exit(0)
	}()
	visit.Run(pipe, func(f string, v ...any) {
		fmt.Fprintf(os.Stderr, "zirah-friend-line: "+f+"\n", v...)
	})
}
