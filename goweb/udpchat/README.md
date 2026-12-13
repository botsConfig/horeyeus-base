# udpchat

An encrypted chat over QUIC/UDP. No HTTP anywhere.

- `chatd` ships the chat app to clients and relays messages.
- `horeyeus-udp` is the native helper the browser spawns.
- `app.wasm` is the chat UI, run by the browser.

## Run

    ./build.sh
    ./out/chatd -listen 127.0.0.1:4433 -app out/app.wasm -data ~/.local/share/chatd
    # prints goudp://127.0.0.1:4433/<FP>
    ./out/horeyeus-udp 'goudp://127.0.0.1:4433/<FP>' ~/.local/share/horeyeus-udp

The host given to `-listen` is the one printed in the URL, so listen on the
address clients will use. `<FP>` is base64url (no padding) SHA-256 of the
server certificate's SubjectPublicKeyInfo. `-data` holds `key.pem` (the server
identity; keep it, or every URL changes) and `names.json` (username bindings).

Tests: `go vet ./... && GOOS=js GOARCH=wasm go vet ./cmd/app && go test ./...`

## Helper line protocol

Lines end in `\n`. Base64 is standard, with padding.

stdout

| line | meaning |
|---|---|
| `ID <seed>` | first line, once: the 32-byte identity seed for this server |
| `DATA <blob>` | once, after `ID` and before `APP`, only if a saved blob exists |
| `APP <app.wasm>` | once, after the SHA-256 check. One very long line (limit 64 MiB of app) |
| `STATE connected` | each time a connection is up |
| `STATE disconnected <reason>` | each time it is lost or could not be made; the helper retries with backoff |
| `MSG <payload>` | a message from the server |
| `ERR <text>` | fatal (bad URL, wrong server key, bad app, bad input); exit status is non-zero |

stdin: `MSG <payload>` (at most 64 KiB decoded) and `SAVE <blob>` (at most
1 MiB decoded), which atomically replaces `<state-dir>/<FP>.data` (0600). The
helper does not look inside the blob. EOF makes the helper flush, close and
exit 0. A `MSG` sent while disconnected is dropped; the app keeps what
the server has not acknowledged and sends it again after reconnecting.

The identity is kept in `<state-dir>/identity-<FP>` (file 0600, dir 0700). The
helper sets the mode of `<state-dir>`, so give it a directory of its own.

## Browser contract

Before starting `app.wasm`, the browser provides

    window.horeyeusUDP = {
      identity: "<seed from the ID line>",
      send(base64),      // write "MSG <base64>" to the helper
      data: "<blob>",    // from the DATA line, "" if there was none
      save(base64),      // write "SAVE <base64>" to the helper
      onmessage: null,   // the app assigns; call with the payload of each MSG
      onstate: null,     // the app assigns; call with the text after "STATE "
    }

- Run `app.wasm` with `wasm_exec.js` from the Go version that built it
  (`build.sh` copies it to `out/`).
- Set `identity` and `data` before starting the app, after the first
  `STATE connected`. Without `save` the app runs but forgets contact keys.
- Buffer messages, in order, until `onmessage` is assigned. Do the same for
  states, or at least deliver the latest one when `onstate` is assigned.
- The app needs a document with a `head` and an empty `body` that fills the window.
- Give the page no network access. The app needs none.

## Contact keys

The app pins the first key it sees for each contact and saves the pins, with
accepted and verified ones, through `save`. If the server later announces
another key, the chat shows a warning, nothing is sent to or accepted from that
contact (messages that arrive meanwhile are discarded), and only "Accept new
key" changes the pin. "Verify" records that you compared the safety number.

## Encryption

Each user's X25519 key is derived (HKDF) from the identity seed. Messages are
AES-256-GCM with a random nonce, under a key derived from the X25519 secret of
the two users; sender, recipient and room are authenticated. Room messages are
encrypted once per member. A username is bound to the first identity that proves
it holds the matching private key. Each contact has a safety number (a hash of
both public keys); compare it over another channel.

## What the encryption does NOT protect

- **The server operator ships the app code.** A malicious or compromised server
  can send an app that leaks keys or plaintext. That defeats end-to-end
  encryption completely.
- **The first key seen is trusted.** A server can hand out its own key for a
  contact unless you compare safety numbers. If the saved pins are lost, or the
  browser offers no `save`, keys are trusted afresh.
- **No forward secrecy at the message layer.** Whoever gets an identity seed can
  decrypt every recorded message to or from that user.
- **Metadata.** The server sees who talks to whom, when, how long the messages
  are, room names and membership, usernames and IP addresses.
- **Delivery.** The server can drop, delay or reorder messages, replay old ones
  to a restarted app, and lie about who is online or in a room (a member it adds
  to a room receives what you send there).
- The identity seed is stored unencrypted on disk.

## Limits

64 KiB per message (4096 bytes of text), 64 MiB app, 1000 clients, 10000
usernames, 1000 rooms. Waiting messages: 500 or 4 MiB per user, 256 MiB in
total, kept in memory: they and the rooms are lost when `chatd` restarts.
There is no history: apart from contact keys, the app forgets everything when
it closes. Anyone who has
the URL can connect and register.
