// SPDX-License-Identifier: GPL-3.0-or-later

//go:build friendtest

package main

import "zirah.local/friend/visit"

// A build for tests on one computer, never installed. Its address may be given
// with -ldflags "-X main.extra=127.0.0.1:53319".
var extra string

func init() { visit.Testing, visit.TestExtra = true, extra }
