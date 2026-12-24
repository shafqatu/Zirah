// SPDX-License-Identifier: GPL-3.0-or-later
package dtls

import (
	"context"
	"crypto"
	"crypto/ecdsa"
	"crypto/ed25519"
	stdelliptic "crypto/elliptic"
	"crypto/rand"
	"crypto/rsa"
	"crypto/x509"
	"encoding/asn1"
	"encoding/binary"
	"errors"
	"math/big"
	"testing"

	"github.com/pion/dtls/v2/internal/ciphersuite"
	"github.com/pion/dtls/v2/internal/ciphersuite/types"
	cryptosuite "github.com/pion/dtls/v2/pkg/crypto/ciphersuite"
	"github.com/pion/dtls/v2/pkg/crypto/elliptic"
	"github.com/pion/dtls/v2/pkg/crypto/hash"
	"github.com/pion/dtls/v2/pkg/crypto/prf"
	"github.com/pion/dtls/v2/pkg/crypto/signature"
	"github.com/pion/dtls/v2/pkg/protocol"
	"github.com/pion/dtls/v2/pkg/protocol/alert"
	"github.com/pion/dtls/v2/pkg/protocol/handshake"
	"github.com/pion/dtls/v2/pkg/protocol/recordlayer"
)

func zirahCert(t *testing.T, key crypto.Signer) [][]byte {
	t.Helper()
	tmpl := &x509.Certificate{SerialNumber: big.NewInt(1)}
	raw, err := x509.CreateCertificate(rand.Reader, tmpl, tmpl, key.Public(), key)
	if err != nil {
		t.Fatal(err)
	}
	return [][]byte{raw}
}

// Both places where the other side proves that a certificate is its own
func zirahBoth(message, sig []byte, h hash.Algorithm, s signature.Algorithm, cert [][]byte) [2]error {
	return [2]error{verifyKeySignature(message, sig, h, s, cert), verifyCertificateVerify(message, h, s, sig, cert)}
}

// Somebody on the way has the friend's certificate, but not its key: for a
// signature over nothing the certificate alone is enough (CVE-2026-135388)
func TestZirahForgedSignature(t *testing.T) {
	key, err := ecdsa.GenerateKey(stdelliptic.P256(), rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	cert := zirahCert(t, key)
	public, curve := key.PublicKey, stdelliptic.P256()
	v, err := rand.Int(rand.Reader, new(big.Int).Sub(curve.Params().N, big.NewInt(1)))
	if err != nil {
		t.Fatal(err)
	}
	v.Add(v, big.NewInt(1))
	x, _ := curve.ScalarMult(public.X, public.Y, v.Bytes()) //nolint:staticcheck
	r := new(big.Int).Mod(x, curve.Params().N)
	s := new(big.Int).Mul(r, new(big.Int).ModInverse(v, curve.Params().N))
	s.Mod(s, curve.Params().N)
	if !ecdsa.Verify(&public, nil, r, s) {
		t.Fatal("this isn't a signature over nothing: the test is wrong")
	}
	forged, err := asn1.Marshal(ecdsaSignature{r, s})
	if err != nil {
		t.Fatal(err)
	}
	for h := 0; h < 256; h++ {
		for _, sa := range []signature.Algorithm{0, signature.RSA, 2, signature.ECDSA, 4, 5, 6, signature.Ed25519, 8} {
			for _, err := range zirahBoth([]byte("the handshake"), forged, hash.Algorithm(h), sa, cert) {
				if err == nil {
					t.Fatalf("a forged signature passed as scheme %d/%d", h, sa)
				}
			}
		}
	}
}

func TestZirahSignatureKinds(t *testing.T) {
	ec, err := ecdsa.GenerateKey(stdelliptic.P256(), rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	rs, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		t.Fatal(err)
	}
	_, ed, err := ed25519.GenerateKey(rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	message := []byte("the handshake")
	for _, c := range []struct {
		name   string
		key    crypto.Signer
		hash   hash.Algorithm
		sig    signature.Algorithm
		signed hash.Algorithm
		good   bool
	}{
		{"ECDSA", ec, hash.SHA256, signature.ECDSA, hash.SHA256, true},
		{"ECDSA, SHA-384", ec, hash.SHA384, signature.ECDSA, hash.SHA384, true},
		{"RSA", rs, hash.SHA256, signature.RSA, hash.SHA256, true},
		{"Ed25519", ed, hash.Ed25519, signature.Ed25519, hash.Ed25519, true},
		{"ECDSA called RSA", ec, hash.SHA256, signature.RSA, hash.SHA256, false},
		{"RSA called ECDSA", rs, hash.SHA256, signature.ECDSA, hash.SHA256, false},
		{"Ed25519 called ECDSA", ed, hash.SHA256, signature.ECDSA, hash.Ed25519, false},
		{"Ed25519 with a hash", ed, hash.SHA256, signature.Ed25519, hash.Ed25519, false},
		{"ECDSA over nothing called Ed25519", ec, hash.Ed25519, signature.Ed25519, hash.None, false},
		{"ECDSA over nothing", ec, hash.Ed25519, signature.ECDSA, hash.None, false},
		{"RSA over nothing called Ed25519", rs, hash.Ed25519, signature.Ed25519, hash.None, false},
		{"RSA over nothing", rs, hash.None, signature.RSA, hash.None, false},
		{"RSA, unknown hash", rs, hash.Algorithm(255), signature.RSA, hash.None, false},
		{"ECDSA, SHA-1", ec, hash.SHA1, signature.ECDSA, hash.SHA1, false},
	} {
		digest := c.signed.Digest(message)
		if c.signed == hash.Ed25519 {
			digest = message
		}
		sig, err := c.key.Sign(rand.Reader, digest, c.signed.CryptoHash())
		if err != nil {
			t.Fatal(c.name, err)
		}
		cert := zirahCert(t, c.key)
		for i, err := range zirahBoth(message, sig, c.hash, c.sig, cert) {
			if c.good && err != nil {
				t.Errorf("%s (%d): refused: %v", c.name, i, err)
			}
			if !c.good && !errors.Is(err, errInvalidSignatureAlgorithm) {
				t.Errorf("%s (%d): not refused for its kind: %v", c.name, i, err)
			}
		}
		for i, err := range zirahBoth([]byte("another handshake"), sig, c.hash, c.sig, cert) {
			if err == nil {
				t.Errorf("%s (%d): passed for another handshake", c.name, i)
			}
		}
	}
}

type zirahConn struct{}

func (zirahConn) notify(context.Context, alert.Level, alert.Description) error { return nil }
func (zirahConn) writePackets(context.Context, []*packet) error                { return nil }
func (zirahConn) recvHandshake() <-chan chan struct{}                          { return nil }
func (zirahConn) setLocalEpoch(uint16)                                         {}
func (zirahConn) handleQueuedPackets(context.Context) error                    { return nil }
func (zirahConn) sessionKey() []byte                                           { return nil }

// The client's last word has to fit the whole handshake
func TestZirahClientFinished(t *testing.T) {
	for _, change := range []string{"", "one bit", "empty", "short", "long"} {
		pair, err := elliptic.GenerateKeypair(elliptic.X25519)
		if err != nil {
			t.Fatal(err)
		}
		state := &State{cipherSuite: &ciphersuite.TLSEcdheEcdsaWithAes128GcmSha256{}, localKeypair: pair}
		cache := newHandshakeCache()
		put := func(epoch, seq uint16, m handshake.Message) []byte {
			raw, err := (&handshake.Handshake{Header: handshake.Header{MessageSequence: seq}, Message: m}).Marshal()
			if err != nil {
				t.Fatal(err)
			}
			cache.push(raw, epoch, seq, m.Type(), true)
			return raw
		}
		transcript := put(0, 0, &handshake.MessageClientKeyExchange{PublicKey: pair.PublicKey})
		cfg := &handshakeConfig{clientAuth: NoClientCert}
		if flight, _, err := flight4Parse(context.Background(), zirahConn{}, state, cache, cfg); err != nil || flight != 0 {
			t.Fatal("before the last word:", flight, err)
		}
		good, err := prf.VerifyDataClient(state.masterSecret, transcript, state.cipherSuite.HashFunc())
		if err != nil {
			t.Fatal(err)
		}
		word := append([]byte{}, good...)
		switch change {
		case "one bit":
			word[0] ^= 1
		case "empty":
			word = nil
		case "short":
			word = word[:len(word)-1]
		case "long":
			word = append(word, 0)
		}
		put(1, 1, &handshake.MessageFinished{VerifyData: word})
		flight, _, err := flight4Parse(context.Background(), zirahConn{}, state, cache, cfg)
		if change == "" && (err != nil || flight != flight6) {
			t.Errorf("the right word was refused: %v", err)
		}
		if change != "" && (!errors.Is(err, errVerifyDataMismatch) || flight != 0) {
			t.Errorf("%s: passed (%v)", change, err)
		}
	}
}

// Each packet's nonce is its own number, so none can come twice (CVE-2026-26014)
func TestZirahNonces(t *testing.T) {
	key, iv := make([]byte, 16), []byte{1, 2, 3, 4}
	gcm, err := cryptosuite.NewGCM(key, iv, key, iv)
	if err != nil {
		t.Fatal(err)
	}
	ccm, err := cryptosuite.NewCCM(cryptosuite.CCMTagLength, key, iv, key, iv)
	if err != nil {
		t.Fatal(err)
	}
	for _, seq := range []uint64{0, 1, 77, recordlayer.MaxSequenceNumber} {
		pkt := &recordlayer.RecordLayer{
			Header:  recordlayer.Header{Epoch: 1, SequenceNumber: seq, Version: protocol.Version1_2},
			Content: &protocol.ApplicationData{Data: []byte("hello")},
		}
		raw, err := pkt.Marshal()
		if err != nil {
			t.Fatal(err)
		}
		for name, suite := range map[string]interface {
			Encrypt(*recordlayer.RecordLayer, []byte) ([]byte, error)
			Decrypt([]byte) ([]byte, error)
		}{"gcm": gcm, "ccm": ccm} {
			out, err := suite.Encrypt(pkt, append([]byte{}, raw...))
			if err != nil {
				t.Fatal(name, err)
			}
			if got := binary.BigEndian.Uint64(out[recordlayer.HeaderSize:]); got != 1<<48|seq {
				t.Errorf("%s: packet %d has the nonce %x", name, seq, got)
			}
			if back, err := suite.Decrypt(out); err != nil || string(back[recordlayer.HeaderSize:]) != "hello" {
				t.Errorf("%s: packet %d didn't open: %v", name, seq, err)
			}
		}
	}
}

func TestZirahHugeKeys(t *testing.T) {
	// (a made-up public key is enough: it's refused before it's used)
	n := new(big.Int).Lsh(big.NewInt(1), maxPeerRSAKeyBits)
	n.Add(n, big.NewInt(1))
	signer, err := ecdsa.GenerateKey(stdelliptic.P256(), rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	tmpl := &x509.Certificate{SerialNumber: big.NewInt(1)}
	raw, err := x509.CreateCertificate(rand.Reader, tmpl, tmpl, &rsa.PublicKey{N: n, E: 65537}, signer)
	if err != nil {
		t.Fatal(err)
	}
	for _, err := range zirahBoth([]byte("x"), []byte("x"), hash.SHA256, signature.RSA, [][]byte{raw}) {
		if !errors.Is(err, errPeerRSAKeyTooLarge) {
			t.Errorf("a huge key: %v", err)
		}
	}
	if _, err := loadCerts([][]byte{raw}); !errors.Is(err, errPeerRSAKeyTooLarge) {
		t.Errorf("a huge key in a chain: %v", err)
	}
}

func TestZirahServerKeyExchangeEndsAfterHint(t *testing.T) {
	// CVE-2026-54908: an ECDHE_PSK ServerKeyExchange whose PSK hint takes the whole message
	// was read one byte past its end (a panic that ends the program). Now it's refused.
	for _, body := range [][]byte{{0x00, 0x00}, {0x00, 0x02, 'h', 'i'}} {
		m := &handshake.MessageServerKeyExchange{KeyExchangeAlgorithm: types.KeyExchangeAlgorithmPsk | types.KeyExchangeAlgorithmEcdhe}
		if err := m.Unmarshal(body); err == nil {
			t.Errorf("a ServerKeyExchange of only a hint (%x) was taken", body)
		}
	}
}
