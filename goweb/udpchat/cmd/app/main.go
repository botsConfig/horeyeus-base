//go:build js && wasm

// The chat UI, "Driftline" (see design/DESIGN.md). It talks only to
// window.horeyeusUDP and builds its own DOM. All text that a user controls goes
// in through textContent.
package main

import (
	"encoding/base64"
	"slices"
	"strconv"
	"strings"
	"syscall/js"
	"time"

	"horeyeus/udpchat/design"
	"horeyeus/udpchat/internal/chat"
)

// The design has no way back from a chat on narrow screens.
const extraCSS = `.dl-back{display:none}@media (max-width:720px){.dl-back{display:block}}`

var (
	doc    = js.Global().Get("document")
	udp    = js.Global().Get("horeyeusUDP")
	client *chat.Client

	app, status, statusText, meText, addRoom, list       js.Value
	pane, placeholder, head, avatar, name, safety        js.Value
	members, verified, verify, alert, alertText          js.Value
	msgs, form, textIn, sendBtn                          js.Value
	gate, gateTitle, gateHint, gateIn, gateErr, gateStop js.Value

	chatShown bool // pane holds the chat, not the placeholder
	roomGate  bool // the gate asks for a room
	gateMode  string
	shown     chat.ChatID
	lastCount int
)

// el appends a new element; class and text may be empty.
func el(parent js.Value, tag, class, text string) js.Value {
	e := doc.Call("createElement", tag)
	if class != "" {
		e.Set("className", class)
	}
	if text != "" {
		e.Set("textContent", text)
	}
	parent.Call("appendChild", e)
	return e
}

func button(parent js.Value, class, text string, f func()) js.Value {
	b := el(parent, "button", class, text)
	b.Call("setAttribute", "type", "button")
	if f != nil {
		on(b, "click", func(js.Value) { f() })
	}
	return b
}

func on(target js.Value, event string, f func(ev js.Value)) {
	target.Call("addEventListener", event, js.FuncOf(func(_ js.Value, args []js.Value) any {
		f(args[0])
		return nil
	}))
}

func onEnter(input js.Value, f func()) {
	on(input, "keydown", func(ev js.Value) {
		if ev.Get("key").String() == "Enter" && !ev.Get("isComposing").Bool() {
			ev.Call("preventDefault")
			f()
		}
	})
}

func input(parent js.Value, placeholder string, max int) js.Value {
	e := el(parent, "input", "dl-input", "")
	e.Set("placeholder", placeholder)
	e.Set("maxLength", max)
	return e
}

func report(err error) {
	if err != nil {
		client.Notice = err.Error()
		render()
	}
}

func submitGate() {
	v := gateIn.Get("value").String()
	if client.NeedName {
		report(client.Register(v))
		return
	}
	if err := client.Join(v); err != nil {
		report(err)
		return
	}
	closeGate()
	textIn.Call("focus")
}

func closeGate() {
	roomGate = false
	client.Notice = ""
	render()
}

func sendText() {
	if !client.Ready || client.Current.Name == "" {
		return
	}
	client.Notice = ""
	if err := client.SendText(client.Current, strings.TrimSpace(textIn.Get("value").String())); err != nil {
		report(err)
		return
	}
	textIn.Set("value", "")
}

// closest returns the element of the event that matches selector, or null.
func closest(ev js.Value, selector string) js.Value {
	return ev.Get("target").Call("closest", selector)
}

func build() {
	body := doc.Get("body")
	body.Set("textContent", "")
	el(doc.Get("head"), "style", "", design.CSS+extraCSS)

	app = el(body, "div", "dl-app", "")
	status = el(app, "div", "dl-status", "")
	el(status, "span", "dl-dot", "")
	statusText = el(status, "span", "dl-status-text", "")
	meText = el(status, "span", "dl-me", "")

	side := el(app, "aside", "dl-side", "")
	top := el(side, "div", "dl-side-head", "")
	el(top, "span", "dl-brand", "Driftline")
	addRoom = button(top, "dl-btn dl-btn-primary", "+ Room", func() {
		roomGate, client.Notice = true, ""
		render()
	})
	buildMesh(side)
	list = el(side, "div", "dl-list", "")
	on(list, "click", func(ev js.Value) {
		item := closest(ev, ".dl-item")
		if item.IsNull() {
			return
		}
		kind, n, _ := strings.Cut(item.Call("getAttribute", "data-id").String(), ":")
		client.Notice = ""
		if kind == "r" && !client.Joined(n) {
			report(client.Join(n))
		} else {
			client.Open(chat.ChatID{Room: kind == "r", Name: n})
		}
		textIn.Call("focus")
	})

	pane = el(app, "main", "dl-chat", "")
	placeholder = el(pane, "div", "dl-placeholder", "Pick a person or room")
	head = el(pane, "header", "dl-chat-head", "")
	button(head, "dl-btn dl-back", "Back", func() {
		client.Current = chat.ChatID{}
		render()
	})
	avatar = el(head, "span", "dl-avatar", "")
	title := el(head, "div", "dl-chat-title", "")
	name = el(title, "span", "dl-name", "")
	members = el(title, "span", "dl-sub", "")
	safety = el(title, "span", "dl-safety", "")
	verified = el(title, "span", "dl-verified", " Verified")
	verify = button(head, "dl-btn", "Verify", func() { client.Verify(client.Current.Name) })
	buildCalls(head)
	buildMeshHead(head)
	verify.Set("title", "Click once you have compared the safety number with your contact")
	alert = el(pane, "div", "dl-alert", "")
	el(alert, "strong", "", "Key changed")
	alertText = el(alert, "span", "", "")
	button(alert, "dl-btn", "Accept new key", func() {
		client.AcceptKey(client.Current.Name)
		textIn.Call("focus")
	})
	msgs = el(pane, "div", "dl-msgs", "")
	on(msgs, "click", func(ev js.Value) {
		m := closest(ev, ".is-failed")
		ch := client.Chats[client.Current]
		if m.IsNull() || ch == nil {
			return
		}
		i, err := strconv.Atoi(m.Call("getAttribute", "data-i").String())
		if err == nil && i >= 0 && i < len(ch.Messages) {
			client.Retry(ch.Messages[i])
		}
	})
	form = el(pane, "form", "dl-compose", "")
	on(form, "submit", func(ev js.Value) { ev.Call("preventDefault") })
	textIn = input(form, "Write a message...", chat.MaxText)
	onEnter(textIn, sendText)
	sendBtn = button(form, "dl-btn dl-btn-primary", "Send", sendText)
	pane.Call("replaceChildren", placeholder)

	gate = el(body, "div", "dl-gate", "")
	card := el(gate, "div", "dl-card", "")
	gateTitle = el(card, "h1", "", "")
	gateHint = el(card, "p", "", "")
	gateIn = input(card, "", 32)
	onEnter(gateIn, submitGate)
	gateErr = el(card, "div", "dl-error", "")
	button(card, "dl-btn dl-btn-primary", "Continue", submitGate)
	gateStop = button(card, "dl-btn", "Cancel", closeGate)
	on(gate, "keydown", func(ev js.Value) {
		if ev.Get("key").String() == "Escape" && !client.NeedName {
			closeGate()
		}
	})
	gate.Set("hidden", true)
}

func class(base string, flags ...string) string {
	for _, f := range flags {
		if f != "" {
			base += " " + f
		}
	}
	return base
}

func when(cond bool, s string) string {
	if cond {
		return s
	}
	return ""
}

func initial(s string) string {
	if s == "" {
		return ""
	}
	return strings.ToUpper(s[:1]) // names are ASCII
}

func lastText(id chat.ChatID) string {
	ch := client.Chats[id]
	if ch == nil {
		return ""
	}
	for i := len(ch.Messages) - 1; i >= 0; i-- {
		if m := ch.Messages[i]; !m.Warning {
			return when(m.Mine, "You: ") + m.Text
		}
	}
	return ""
}

func item(id chat.ChatID, sub string, classes ...string) {
	kind := "u:"
	if id.Room {
		kind = "r:"
	}
	classes = append(classes, when(id == client.Current, "is-active"))
	e := button(list, class("dl-item", classes...), "", nil)
	e.Call("setAttribute", "data-id", kind+id.Name)
	if id.Room {
		el(e, "span", "dl-avatar is-room", "#")
	} else {
		el(el(e, "span", "dl-avatar", initial(client.Label(id.Name))), "span", "dl-presence", "")
	}
	text := el(e, "span", "dl-item-main", "")
	label := id.Name
	if !id.Room {
		label = client.Label(id.Name)
	}
	el(text, "span", "dl-name", label)
	el(text, "span", "dl-sub", sub)
	unread := 0
	if ch := client.Chats[id]; ch != nil {
		unread = ch.Unread
	}
	el(e, "span", "dl-badge", strconv.Itoa(unread)).Set("hidden", unread == 0)
}

func renderList() {
	list.Set("textContent", "")
	var people, rooms []string
	for n := range client.Users {
		if n != client.Name {
			people = append(people, n)
		}
	}
	for r := range client.Rooms {
		rooms = append(rooms, r)
	}
	slices.Sort(people)
	slices.Sort(rooms)

	el(list, "div", "dl-section", "People")
	for _, n := range people {
		u := client.Users[n]
		id := chat.ChatID{Name: n}
		sub := lastText(id)
		switch {
		case u.KeyChanged:
			sub = "Key changed"
		case sub == "" && u.Online:
			sub = "online"
		case sub == "":
			sub = "offline"
		}
		presence := "is-offline"
		if u.Online {
			presence = "is-online"
		}
		item(id, sub, presence, when(u.KeyChanged, "has-warning"))
	}
	if len(people) == 0 {
		el(list, "div", "dl-empty", "No one else online yet")
	}

	el(list, "div", "dl-section", "Rooms")
	for _, r := range rooms {
		sub := strconv.Itoa(len(client.Rooms[r])) + " members"
		if !client.Joined(r) {
			sub += " - click to join"
		}
		item(chat.ChatID{Room: true, Name: r}, sub)
	}
	if len(rooms) == 0 {
		el(list, "div", "dl-empty", "No rooms. Create one.")
	}
}

func day(t time.Time) string {
	if t.Format("2006-01-02") == time.Now().Format("2006-01-02") {
		return "Today"
	}
	return t.Format("2 Jan 2006")
}

func renderChat() {
	id := client.Current
	if open := id.Name != ""; open != chatShown {
		if open {
			pane.Call("replaceChildren", head, alert, msgs, form)
		} else {
			pane.Call("replaceChildren", placeholder)
		}
		chatShown = open
	}
	app.Set("className", class("dl-app", when(chatShown, "is-chat-open")))
	if !chatShown {
		return
	}

	u := client.Users[id.Name]
	dm := !id.Room && u != nil
	changed := dm && u.KeyChanged
	if id.Room {
		avatar.Set("className", "dl-avatar is-room")
		avatar.Set("textContent", "#")
		name.Set("textContent", id.Name)
		m := client.Rooms[id.Name]
		members.Set("textContent", strconv.Itoa(len(m))+" members: "+strings.Join(m, ", "))
		safety.Set("textContent", "")
	} else {
		avatar.Set("className", "dl-avatar")
		avatar.Set("textContent", initial(id.Name))
		state := " - offline"
		if dm && u.Online {
			state = " - online"
		}
		name.Set("textContent", client.Label(id.Name)+state)
		members.Set("textContent", "")
		safety.Set("textContent", "Safety number "+client.SafetyNumber(id.Name))
	}
	members.Set("hidden", !id.Room)
	safety.Set("hidden", !dm)
	verified.Set("hidden", !dm || changed || !u.Verified)
	verify.Set("hidden", !dm || changed || u.Verified)
	alert.Set("hidden", !changed)
	alertText.Set("textContent", "The server now announces another key for "+id.Name+". Compare the safety number before accepting it.")
	blocked := !client.Ready || changed
	textIn.Set("disabled", blocked)
	sendBtn.Set("disabled", blocked)

	msgs.Set("textContent", "")
	ch := client.Chats[id]
	last, said := "", false
	if ch != nil {
		for i, m := range ch.Messages {
			if d := day(m.Time); d != last {
				el(msgs, "div", "dl-day", d)
				last = d
			}
			if m.Warning {
				el(msgs, "div", "dl-sys", m.Text)
				continue
			}
			said = true
			b := el(msgs, "div", class("dl-msg", when(m.Mine, "is-mine"), when(m.Failed, "is-failed"), when(!m.Failed && m.Pending > 0, "is-pending")), "")
			b.Call("setAttribute", "data-i", strconv.Itoa(i))
			if id.Room && !m.Mine {
				el(b, "span", "dl-author", client.Label(m.From))
			}
			el(b, "span", "dl-text", m.Text)
			at := m.Time.Format("15:04")
			if m.Failed {
				at += " - not delivered, click to retry"
			}
			el(b, "span", "dl-meta", at)
		}
	}
	if !said {
		el(msgs, "div", "dl-sys", "Messages are end-to-end encrypted. Say hi.")
	}
	if !client.Connected {
		el(msgs, "div", "dl-sys", "Reconnecting...")
	}
}

func renderStatus() {
	state, text := "is-connected", "Connected"
	switch {
	case !client.Connected:
		state, text = "is-disconnected", "Disconnected - retrying..."
	case client.Elsewhere:
		state, text = "is-disconnected", "Signed in from another window"
	case !client.Ready && !client.NeedName:
		state, text = "is-connecting", "Connecting..."
	}
	if client.Notice != "" && !client.NeedName && !client.Elsewhere {
		text += " - " + client.Notice
	}
	if client.StoreWarning != "" {
		text += " - " + client.StoreWarning
	}
	status.Set("className", class("dl-status", state))
	statusText.Set("textContent", text)
	meText.Set("textContent", when(client.Name != "", "you: "+client.Name))
	addRoom.Set("disabled", !client.Ready)
}

func renderGate() {
	mode := ""
	switch {
	case client.NeedName:
		mode, roomGate = "name", false
	case roomGate:
		mode = "room"
	}
	gate.Set("hidden", mode == "")
	gateErr.Set("textContent", client.Notice)
	if mode == gateMode {
		return
	}
	gateMode = mode
	if mode == "" {
		return
	}
	title, hint, placeholder := "Pick a username", "1-32 of a-z 0-9 _ . -", "Username"
	if mode == "room" {
		title, placeholder = "Create or join a room", "Room name"
	}
	gateTitle.Set("textContent", title)
	gateHint.Set("textContent", hint)
	gateIn.Set("placeholder", placeholder)
	gateIn.Set("value", "")
	gateStop.Set("hidden", mode == "name")
	gateIn.Call("focus")
}

func render() {
	// Follow new messages, but leave a reader who scrolled up where he is.
	top := msgs.Get("scrollTop").Int()
	atEnd := msgs.Get("scrollHeight").Int()-top-msgs.Get("clientHeight").Int() < 40

	renderStatus()
	renderGate()
	renderList()
	renderChat()
	renderCall()
	renderMesh()

	count := 0
	if ch := client.Chats[client.Current]; ch != nil {
		count = len(ch.Messages)
	}
	mine := count > lastCount && client.Chats[client.Current].Messages[count-1].Mine
	if atEnd || mine || shown != client.Current {
		msgs.Set("scrollTop", msgs.Get("scrollHeight"))
	} else {
		msgs.Set("scrollTop", top)
	}
	shown, lastCount = client.Current, count
}

var pendingDM string // chat name from a "#dm=" link, until that chat is opened

func main() {
	seed, err := base64.StdEncoding.DecodeString(udp.Get("identity").String())
	if err == nil {
		client, err = chat.New(seed, func(b []byte) {
			udp.Call("send", base64.StdEncoding.EncodeToString(b))
		})
	}
	if err != nil {
		doc.Get("body").Set("textContent", "Bad identity: "+err.Error())
		return
	}
	// Both are optional: without them contact keys last only for this run.
	if udp.Get("save").Type() == js.TypeFunction {
		client.Save = func(b []byte) { udp.Call("save", base64.StdEncoding.EncodeToString(b)) }
	}
	if data := udp.Get("data"); data.Type() == js.TypeString {
		blob, err := base64.StdEncoding.DecodeString(data.String())
		if err == nil {
			err = client.Load(blob)
		}
		if err != nil && client.StoreWarning == "" {
			client.StoreWarning = "Saved contact keys are unreadable: compare safety numbers again."
		}
	}
	build()
	// A "#dm=<name>" link: open that direct chat as soon as we are signed in and the server knows the user.
	if v := udp.Get("openChat"); v.Type() == js.TypeString {
		pendingDM = strings.ToLower(v.String())
	}
	client.OnChange = func() {
		if pendingDM != "" && client.Ready && pendingDM != client.Name && client.Users[pendingDM] != nil {
			id := chat.ChatID{Name: pendingDM}
			pendingDM = "" // before Open: it calls OnChange again
			client.Open(id)
			return
		}
		render()
	}
	udp.Set("onstate", js.FuncOf(func(_ js.Value, args []js.Value) any {
		state := args[0].String()
		if state == "connected" {
			client.Connect()
		} else {
			client.Disconnect(strings.TrimPrefix(state, "disconnected "))
		}
		return nil
	}))
	udp.Set("onmessage", js.FuncOf(func(_ js.Value, args []js.Value) any {
		if b, err := base64.StdEncoding.DecodeString(args[0].String()); err == nil {
			client.Handle(b)
		}
		return nil
	}))
	// The app is only started once the helper has connected.
	client.Connect()
	select {}
}
