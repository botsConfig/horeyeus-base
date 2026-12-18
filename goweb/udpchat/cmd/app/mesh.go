//go:build js && wasm

// Mesh mode (design/MESH.md): when the app talks to the local mesh node instead of a server,
// people are contacts you add by link, and rooms grow by invitation.

package main

import (
	"syscall/js"
)

const meshCSS = `
.dl-mesh{display:flex;gap:8px;flex-wrap:wrap;padding:0 8px 8px}
.dl-mesh .dl-btn{min-height:32px}
.dl-mesh-note{font-size:13px;color:var(--warn);padding:0 8px 8px}
.dl-pick{display:flex;flex-direction:column;gap:6px;margin:10px 0}
`

var (
	meshBar, meshNote, copyBtn                       js.Value
	contactBox, contactLink, contactName, contactErr js.Value
	inviteBox, invitePick, inviteBtn                 js.Value
)

func buildMesh(side js.Value) {
	st := el(doc.Get("head"), "style", "", "")
	st.Set("textContent", meshCSS)
	meshBar = el(side, "div", "dl-mesh", "")
	button(meshBar, "dl-btn", "+ Contact", func() {
		contactLink.Set("value", "")
		contactName.Set("value", "")
		contactErr.Set("textContent", "")
		contactBox.Set("hidden", false)
		contactLink.Call("focus")
	})
	copyBtn = button(meshBar, "dl-btn", "Copy my link", func() {
		cb := js.Global().Get("navigator").Get("clipboard")
		if cb.Truthy() {
			cb.Call("writeText", client.Link)
			copyBtn.Set("textContent", "Copied")
		} else {
			js.Global().Call("prompt", "Your Driftline link:", client.Link)
		}
	})
	meshNote = el(side, "div", "dl-mesh-note", "")

	contactBox = el(doc.Get("body"), "div", "dl-ring", "")
	contactBox.Set("hidden", true)
	card := el(contactBox, "div", "dl-card", "")
	el(card, "h1", "", "Add a contact")
	el(card, "p", "", "Paste their Driftline link (driftline://...) or ID (dl1...).")
	contactLink = input(card, "driftline://dl1...", 400)
	contactName = input(card, "Name to show (optional)", 64)
	contactErr = el(card, "div", "dl-error", "")
	row := el(card, "div", "dl-ring-btns", "")
	add := func() {
		link := contactLink.Get("value").String()
		if link == "" {
			contactErr.Set("textContent", "Paste a link first.")
			return
		}
		client.AddContact(link, contactName.Get("value").String())
		contactBox.Set("hidden", true)
		render()
	}
	onEnter(contactLink, add)
	button(row, "dl-btn dl-btn-primary", "Add", add)
	button(row, "dl-btn", "Cancel", func() { contactBox.Set("hidden", true) })

	inviteBox = el(doc.Get("body"), "div", "dl-ring", "")
	inviteBox.Set("hidden", true)
	ic := el(inviteBox, "div", "dl-card", "")
	el(ic, "h1", "", "Invite to this room")
	invitePick = el(ic, "div", "dl-pick", "")
	button(ic, "dl-btn", "Close", func() { inviteBox.Set("hidden", true) })
}

// buildMeshHead adds the room invite button once the chat header exists.
func buildMeshHead(head js.Value) {
	inviteBtn = button(head, "dl-btn", "Invite", func() {
		invitePick.Set("textContent", "")
		room := client.Current
		members := map[string]bool{}
		for _, m := range client.Rooms[room.Name] {
			members[m] = true
		}
		n := 0
		for name := range client.Users {
			if name == client.Name || members[name] {
				continue
			}
			who := name
			button(invitePick, "dl-btn", client.Label(name), func() {
				client.Invite(room.Name, who)
				inviteBox.Set("hidden", true)
			})
			n++
		}
		if n == 0 {
			el(invitePick, "p", "", "All your contacts are in this room. Add contacts first.")
		}
		inviteBox.Set("hidden", false)
	})
}

func renderMesh() {
	mesh := client.Mesh()
	meshBar.Set("hidden", !mesh)
	note := ""
	if mesh && client.Notice != "" {
		note = client.Notice
	}
	meshNote.Set("textContent", note)
	meshNote.Set("hidden", note == "")
	id := client.Current
	inviteBtn.Set("hidden", !mesh || !id.Room || !client.Joined(id.Name))
}
