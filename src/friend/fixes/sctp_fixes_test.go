// SPDX-License-Identifier: GPL-3.0-or-later
package sctp

import "testing"

// What's lost goes again soon, not after 3 seconds, and not before the other side can have answered
func TestFerrixSoonAgain(t *testing.T) {
	m := newRTOManager()
	if rto := m.getRTO(); rto != 500 {
		t.Errorf("the first wait is %v ms", rto)
	}
	for i := 0; i < 20; i++ {
		m.setNewRTT(20)
	}
	if rto := m.getRTO(); rto < 2*float64(ackInterval.Milliseconds()) || rto > 500 {
		t.Errorf("a near computer is given %v ms", rto)
	}
	for i := 0; i < 50; i++ {
		m.setNewRTT(900) // by satellite
	}
	if rto := m.getRTO(); rto < 900 {
		t.Errorf("a far one is given %v ms", rto)
	}
	if a, b := calculateNextTimeout(500, 0), calculateNextTimeout(500, 3); a != 500 || b != 4000 {
		t.Errorf("waits of %v and %v ms", a, b)
	}
}
