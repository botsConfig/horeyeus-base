# Driftline mesh — no servers (protocol "dlmesh/1")

Every app is a node. There is no host: nodes find each other through a distributed directory
(Kademlia-style), talk over QUIC, keep messages for friends who are offline, and relay for peers
that cannot be reached. Implementation: Go `internal/mesh`, binary `cmd/driftline-node` (desktop app
runs it as a child process; Android and the browser panel run it like `horeyeus-udp`).

Decisions (owner, 2026-12-18): full mesh; direct connections (peers can see your IP, the app says
so); reachability via UPnP/NAT-PMP, IPv6, hole punching and opt-in peer relays; on Android the node
runs as a foreground service with a notification.

## Identity and addresses
- One 32-byte seed per user (`mesh-identity`), from which: Ed25519 signing key (HKDF "dlmesh sign v1")
  and X25519 message key (HKDF "goudp identity v1", the same derivation as `e2e.Identity`).
- **Node ID** = SHA-256(Ed25519 public key), 32 bytes. Written as `dl1` + base32 (lowercase, no padding).
- A **contact link**: `driftline://<node id>?n=<name>&a=<addr>,<addr>...` — the addresses are a hint
  for the first connection; the directory has the current ones.
- TLS: each node's QUIC certificate is self-signed with its Ed25519 key. Both sides present one;
  each side checks that SHA-256(peer SPKI public key) equals the node ID it expects (or learns it).

## Transport
QUIC (ALPN `dlmesh/1`) on one UDP socket per node, used for both dialing and listening (so hole
punching works). Requests are RPCs: open a bidi stream, write one frame (4-byte length, JSON),
read one frame back. Call media uses QUIC datagrams on the same connection (format of CALLS.md).

## Records (the directory)
Signed contact record, stored at the K=8 nodes closest (XOR) to the node ID:

    {"id","sign_pub","box_pub","name","addrs":["ip:port"...],"relays":["<node id>"...],
     "seq": n, "expires": unix, "sig": Ed25519(SHA-256 of the record without sig)}

`seq` only grows; a node keeps the highest valid one. Nodes republish every 30 min; records expire
after 2 h. `name` is a display name, not unique and not trusted.

## RPCs
| op | request → reply |
|---|---|
| hello | {record} → {record, seen: "ip:port"} (the caller's address as seen: STUN for free) |
| find | {target} → {records: [K closest known]} |
| store | {record} → {ok} |
| get | {id} → {record} |
| deliver | {from, box, kind} → {ok} — a message for this node, sealed with e2e.Seal |
| mail_put | {to, box, from, ts} → {ok} — keep for an offline node (TTL 7 d, 1 MiB per recipient) |
| mail_get | {id, ts, sig} → {items} — the owner proves it is `id` (signature over "mail_get"‖ts) |
| relay | {to} → stream is spliced to `to` if this node relays and is connected to it |
| punch | {to, addr} → asks `to` (connected here) to send packets to addr now (hole punching) |

## Delivery of a message
1. Connected to the friend already, or the record's addresses answer → `deliver`.
2. Else ask a relay listed in the friend's record (`relay`), or a peer that is connected to both
   (`punch`, then dial again).
3. Else `mail_put` at the K nodes closest to the friend's ID; the friend runs `mail_get` on start
   and every few minutes. Mail is end-to-end sealed; mailbox nodes see sizes and IDs only.

Messages carry ids; receivers drop repeats (same message via several paths).

## Rooms
A room is a list of member IDs kept by its members; messages are sealed and sent to each member
separately (fine for small groups).

## Reachability
On start: UPnP IGD AddPortMapping, else NAT-PMP, for the node's UDP port; every global IPv6 address
of the device; plus the address peers report in `hello`. Nodes that turn out reachable and allow it
(`relay` on, desktop default) list themselves as relays for up to 8 unreachable peers.

## Bootstrap
A new node needs one live peer: the addresses in a contact link, any peer on the LAN (UDP broadcast
on port 47474, "dlmesh hello"), or an optional bootstrap list. No permanent node is required.
