# Driftline calls — protocol v1 ("call1")

Voice and video calls between two users of one goudp:// server. Media goes through the server
(and the relay, if used), so callers never learn each other's IP. The server sees who calls whom and
how much, never what is said or shown. Implementations: Go `internal/call` (browser panel and
Android app), Rust `driftline-desktop/src/call.rs`. Keep them byte-compatible; `TestVectors` pins it.

## Capability
`welcome` carries `"caps":["call1"]` on servers that forward calls. Clients hide the call
buttons on servers without it.

## Signals
Client → server: `{"t":"signal","to":NAME,"box":B64}`. Server → callee: `{"t":"signal","from":NAME,"box":B64}`.
Forwarded only while the callee is online, never queued; otherwise the caller gets
`{"t":"error","code":"offline","to":NAME}`. Max 20 signals/s per connection.

`box` = e2e.Seal(sender, recipient, from, to, room="#call", JSON). The room "#call" is not a valid
room name, so a signal never opens as a chat message or the other way round.

JSON: `{"v":1,"id":<base64url 16 bytes>,"op":OP,"video":bool,"key":<base64 32 bytes>,"ts":unix}`

| op | meaning |
|---|---|
| invite | caller starts; `key` = caller's media key, `video` = wants video |
| ringing | callee's client shows the call |
| accept | callee answers; `key` = callee's media key |
| decline / busy | callee refuses / is in another call |
| hangup | either side ends (also cancels an unanswered invite) |
| media | sender turned its video on/off (`video`) |

An invite unanswered for 45 s ends as a missed call. One call at a time per client.

## Media
QUIC datagrams (RFC 9221). Client → server: `0x01, len(to), to, payload`; server → client:
`0x01, len(from), from, payload`. At most 1150 bytes; 4 Mbit/s per connection; excess is dropped.

payload = tag (first 4 bytes of the call id) ‖ seq (u64 BE, never repeats per key) ‖
AES-256-GCM(key = sender's media key, nonce = tag ‖ seq, AD = "goudp media v1", plaintext).

Plaintext, first byte = kind:
- 1 audio: u32 index of the first sample, then 320 G.711 mu-law samples (16 kHz mono, 20 ms).
- 2 video: u32 frame, u8 fragment, u8 count (≤ 64), u16 width, u16 height, ≤ 900 bytes of one JPEG.
  Receivers show a frame once all fragments arrived; frames older than the newest shown are dropped.

v1 codecs are the ones every client can make without platform codecs (WebViews without WebCodecs).
Later versions may negotiate Opus/VP8 in the invite.
