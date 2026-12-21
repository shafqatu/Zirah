// SPDX-License-Identifier: GPL-3.0-or-later

// A mailbox server to try Zirah's help with, on a test machine: never installed.
//
//	serve ADDRESS:PORT
package main

import (
	"fmt"
	"net/http"
	"os"

	"zirah.local/friend/localmailbox"
)

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: serve ADDRESS:PORT")
		os.Exit(2)
	}
	fmt.Fprintln(os.Stderr, http.ListenAndServe(os.Args[1], localmailbox.New()))
	os.Exit(1)
}
