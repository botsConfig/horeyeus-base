# Driftline - UI design (udpchat)

Working name "Driftline" (original; rename freely, only `.dl-brand` text changes).
Desktop-first, collapses to one column under 720px. Dark palette as CSS variables in `:root` of `style.css`; embed that file verbatim (e.g. `//go:embed`, inject into a `<style>`). No fonts, images or network.

## Layout
```
+--------------------------------------------------------------+
| (o) Connected · goudp://host:port              you: alice    |  .dl-status 28px
+-------------------+------------------------------------------+
| Driftline  [+Room]| [B] bob  · online                        |  .dl-chat-head
| PEOPLE            |     safety 3812 0937 4410 ...  [Verify]  |
| (B) bob       (2) | ! bob's key changed. [Review]            |  .dl-alert (only if changed)
| (C) carol  offline|                                          |
| ROOMS             |   [hi there        12:04]                |  .dl-msgs
| [#] general   (5) |                    [hello! 12:05]        |
|                   +------------------------------------------+
|                   | [ Write a message...           ] [Send]  |  .dl-compose 44px
+-------------------+------------------------------------------+
   300px sidebar              flexible chat pane
```

## DOM (all user text via textContent)
```
div.dl-app                       (+ .is-chat-open on narrow screens when a chat is shown)
  div.dl-status.is-connected|is-connecting|is-disconnected
    span.dl-dot  span.dl-status-text  span.dl-me
  aside.dl-side
    div.dl-side-head  span.dl-brand  button.dl-btn.dl-btn-primary "+ Room"
    div.dl-list
      div.dl-section "People"
      button.dl-item.is-online|is-offline[.is-active][.has-warning]  data-id
        span.dl-avatar > (initial) + span.dl-presence
        span.dl-item-main > span.dl-name + span.dl-sub (last msg / "offline" / "Key changed")
        span.dl-badge (unread; hidden attr when 0)
      div.dl-section "Rooms"
      button.dl-item  > span.dl-avatar.is-room "#" ...same children, sub = "N members"
      div.dl-empty     (when a section has no entries)
  main.dl-chat
    header.dl-chat-head
      span.dl-avatar  div.dl-chat-title > span.dl-name + span.dl-safety | span.dl-verified
      button.dl-btn "Verify"   (DMs only; rooms show member count in .dl-sub)
    div.dl-alert[hidden]  > strong "Key changed" + span text + button.dl-btn "Accept new key"
    div.dl-msgs
      div.dl-day "Today"
      div.dl-msg[.is-mine][.is-pending|.is-failed]
        span.dl-author (rooms, others only)  span.dl-text  span.dl-meta "12:05"
      div.dl-sys  (system lines: joined, key changed, reconnecting)
    form.dl-compose  input.dl-input  button.dl-btn.dl-btn-primary "Send"
    (no chat selected: replace head/msgs/compose with div.dl-placeholder)
div.dl-gate  > div.dl-card  h1, p, input.dl-input, div.dl-error, button.dl-btn-primary
   (used for username pick and for "Create / join room"; hidden attr to close)
```

## States
- First run: `.dl-gate` visible, "Pick a username", Enter submits; errors in `.dl-error` (taken, invalid).
- Empty: no people -> `.dl-empty` "No one else online yet"; no rooms -> "No rooms. Create one."; no chat selected -> `.dl-placeholder` "Pick a person or room"; empty chat -> `.dl-sys` "Messages are end-to-end encrypted. Say hi."
- Connecting / disconnected: status bar class changes; text "Connecting...", "Disconnected - retrying in 3s". While disconnected: input and Send `disabled`, sent messages stay `.is-pending`, failed ones `.is-failed` (click to retry).
- Key changed: contact row gets `.has-warning` with sub "Key changed"; chat shows `.dl-alert` and a `.dl-sys` line in history; `.dl-safety` shows the NEW number; sending stays blocked (input disabled) until "Accept new key". Verified contacts show `.dl-verified` "Verified" instead of the Verify button.
- Unread: `.dl-badge` with count, `hidden` at 0; cleared on opening the chat.
- Enter sends, Shift+Enter not needed (single-line input). Auto-scroll to bottom only if already near bottom.

## Rules
Touch/click targets >= 36px in sidebar header, 44px in composer, rows 48px. Min text 13px. Safety number in groups of 4-5 digits, monospace. Contrast: text #e6e9ef on #0f1218/#161b24 well above 4.5:1; muted #8b95a7 ~6:1.
