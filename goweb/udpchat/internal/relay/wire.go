// Package relay carries goudp:// (QUIC) traffic through a HorEYEuS relay on one UDP port, for two jobs:
//
//   - forward: a client (horeyeus-udp) sends its packets to the relay with the chat server's address in
//     a header; the relay sends them on from its own address, so the chat server never sees the user's
//     IP. Replies come back the same way.
//   - tunnel: a chat server behind a home router registers with the relay, proving that it holds the
//     key in its fingerprint, and gets a public port on the relay that always belongs to that key.
//     Clients connect to relay-ip:port; the relay passes each datagram to the server with the
//     client's address in a header.
//
// The relay only moves UDP datagrams. QUIC with the pinned server key runs end to end through it, so
// it can neither read nor change a conversation.
package relay

import (
	"encoding/binary"
	"errors"
	"net"
	"net/netip"
)

const (
	magic0, magic1, version = 'D', 'R', 1

	tFwd   = 1 // + addr + payload: client <-> relay, addr = chat server
	tHello = 2 // server -> relay: asks for a nonce
	tNonce = 3 // relay -> server: + 32-byte nonce
	tProve = 4 // server -> relay: + nonce + u16 len + SPKI + ECDSA signature
	tReady = 5 // relay -> server: + u16 public port
	tTun   = 6 // + addr + payload: server <-> relay, addr = remote client
	tKeep  = 7 // server -> relay keepalive, echoed back
	tDeny  = 8 // relay -> sender: + reason

	headerLen = 4
	addrLen   = 18
	// Packet sizes QUIC uses through the relay: small enough that payload + header fit any path.
	PacketSize  = 1200
	maxDatagram = 2048
)

var proveContext = []byte("horeyeus-driftline-relay-register-v1")

func header(t byte) []byte { return []byte{magic0, magic1, version, t} }

func putAddr(b []byte, a netip.AddrPort) []byte {
	ip := a.Addr().As16()
	b = append(b, ip[:]...)
	return binary.BigEndian.AppendUint16(b, a.Port())
}

func getAddr(b []byte) (netip.AddrPort, bool) {
	if len(b) < addrLen {
		return netip.AddrPort{}, false
	}
	ip := netip.AddrFrom16([16]byte(b[:16])).Unmap()
	return netip.AddrPortFrom(ip, binary.BigEndian.Uint16(b[16:18])), true
}

// parse splits a relay datagram into its type and body.
func parse(b []byte) (byte, []byte, bool) {
	if len(b) < headerLen || b[0] != magic0 || b[1] != magic1 || b[2] != version {
		return 0, nil, false
	}
	return b[3], b[headerLen:], true
}

func addrPortOf(a net.Addr) (netip.AddrPort, error) {
	switch v := a.(type) {
	case *net.UDPAddr:
		ap := v.AddrPort()
		return netip.AddrPortFrom(ap.Addr().Unmap(), ap.Port()), nil
	default:
		ap, err := netip.ParseAddrPort(a.String())
		if err != nil {
			return netip.AddrPort{}, errors.New("relay: not a UDP address")
		}
		return netip.AddrPortFrom(ap.Addr().Unmap(), ap.Port()), nil
	}
}

// Public reports whether ip may be a relay target: no loopback, private, link-local, multicast or
// unspecified addresses, so the relay cannot be used to reach networks behind it.
func Public(ip netip.Addr) bool {
	ip = ip.Unmap()
	return ip.IsValid() && ip.IsGlobalUnicast() && !ip.IsPrivate() && !ip.IsLoopback() && !ip.IsLinkLocalUnicast() &&
		!cgnat.Contains(ip)
}

var cgnat = netip.MustParsePrefix("100.64.0.0/10") // carrier-grade NAT, also not ours to reach
