// SPDX-License-Identifier: GPL-3.0-or-later
package stun

import "testing"

// Addresses cut short are errors, not the end of the program (CVE-2026-54909)
func TestZirahShortAddresses(t *testing.T) {
	for n := 0; n <= 20; n++ {
		m := New()
		m.TransactionID = NewTransactionID()
		v := make([]byte, n)
		if n > 1 {
			v[1] = 1 // IPv4
		}
		m.Add(AttrXORMappedAddress, v)
		m.Add(AttrMappedAddress, v)
		var x XORMappedAddress
		var plain MappedAddress
		errX, errPlain := x.GetFrom(m), plain.GetFrom(m)
		if n <= 4 && (errX == nil || errPlain == nil) {
			t.Errorf("%d bytes passed for an address", n)
		}
		if n == 8 && (errX != nil || errPlain != nil) {
			t.Errorf("a whole address was refused: %v, %v", errX, errPlain)
		}
	}
}
