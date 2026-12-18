package mesh

import (
	"bytes"
	"encoding/json"
	"errors"
	"net/url"
	"os"
	"path/filepath"
	"slices"
	"sort"
	"strings"
	"sync"
	"time"

	"horeyeus/udpchat/internal/chat"
	"horeyeus/udpchat/internal/e2e"
	"horeyeus/udpchat/internal/wire"
)

// Facade lets an unchanged Driftline app use the mesh: it speaks the goudp chat protocol (the one
// a chat server speaks, see internal/chat) and maps it onto the node. Usernames are the first 32
// characters of node IDs ("dl1..."); messages stay sealed by the apps end to end, the facade only
// moves the boxes. Extensions for mesh-aware apps: "caps" has "mesh1", "welcome" carries the user's
// contact link in "text", users carry a display name in "display", and the app may send
// {"t":"contact","name":<link or id>,"text":<display name>} to add someone and
// {"t":"invite","room":<room>,"to":<username>} to add a contact to a room.
type Facade struct {
	node *Node
	dir  string

	mu        sync.Mutex
	out       func(raw []byte) // a message to the app
	outDG     func(b []byte)   // a call datagram to the app
	challenge *e2e.Challenge
	claimName string
	ready     bool
	book      book
	queue     []queuedMsg
	seq       uint64
	online    map[string]bool
}

type queuedMsg struct {
	seq uint64
	raw []byte
}

type contact struct {
	ID      ID     `json:"id"`
	Display string `json:"display,omitempty"`
	BoxPub  []byte `json:"box_pub,omitempty"`
}

type book struct {
	Contacts map[string]*contact        `json:"contacts"`
	Rooms    map[string]map[string]bool `json:"rooms"`
}

// envelope is what travels between facades; Box is sealed by the sending app.
type envelope struct {
	V       int      `json:"v"`
	ID      string   `json:"id,omitempty"`
	Room    string   `json:"room,omitempty"`
	Box     []byte   `json:"box,omitempty"`
	Members []string `json:"members,omitempty"`
	Display string   `json:"display,omitempty"` // the sender's name, a hint
}

// Short is the username of a node in the chat protocol.
func Short(id ID) string { return id.String()[:32] }

// Link is the contact link others use to add this node.
func (n *Node) Link() string {
	v := url.Values{}
	if n.cfg.Name != "" {
		v.Set("n", n.cfg.Name)
	}
	if a := n.Self().Addrs; len(a) > 0 {
		v.Set("a", strings.Join(a[:min(3, len(a))], ","))
	}
	s := "driftline://" + n.ID.ID.String()
	if q := v.Encode(); q != "" {
		s += "?" + q
	}
	return s
}

// ParseLink reads a contact link or a bare ID.
func ParseLink(s string) (ID, string, []string, error) {
	s = strings.TrimSpace(s)
	if !strings.HasPrefix(s, "driftline://") {
		id, err := ParseID(s)
		return id, "", nil, err
	}
	u, err := url.Parse(s)
	if err != nil {
		return ID{}, "", nil, errors.New("bad link")
	}
	id, err := ParseID(u.Host)
	if err != nil {
		return ID{}, "", nil, err
	}
	var addrs []string
	if a := u.Query().Get("a"); a != "" {
		addrs = strings.Split(a, ",")
	}
	return id, u.Query().Get("n"), addrs[:min(len(addrs), maxAddrs)], nil
}

func NewFacade(n *Node, dir string) *Facade {
	f := &Facade{node: n, dir: dir, online: map[string]bool{}}
	f.book = book{Contacts: map[string]*contact{}, Rooms: map[string]map[string]bool{}}
	if b, err := os.ReadFile(filepath.Join(dir, "mesh-book.json")); err == nil {
		json.Unmarshal(b, &f.book)
		if f.book.Contacts == nil {
			f.book.Contacts = map[string]*contact{}
		}
		if f.book.Rooms == nil {
			f.book.Rooms = map[string]map[string]bool{}
		}
	}
	n.SetHandlers(f.fromMesh, f.datagramFromMesh)
	go f.presence()
	return f
}

func (f *Facade) me() string { return Short(f.node.ID.ID) }

func (f *Facade) saveLocked() {
	b, err := json.Marshal(f.book)
	if err != nil || f.dir == "" {
		return
	}
	tmp := filepath.Join(f.dir, "mesh-book.json.tmp")
	if os.WriteFile(tmp, b, 0o600) == nil {
		os.Rename(tmp, filepath.Join(f.dir, "mesh-book.json"))
	}
}

// Attach connects an app; a later Attach replaces the earlier one.
func (f *Facade) Attach(out func([]byte), outDG func([]byte)) {
	f.mu.Lock()
	defer f.mu.Unlock()
	f.out, f.outDG, f.ready, f.challenge = out, outDG, false, nil
}

func (f *Facade) Detach() {
	f.mu.Lock()
	defer f.mu.Unlock()
	f.out, f.outDG, f.ready = nil, nil, false
}

func (f *Facade) sendLocked(m chat.Msg) {
	if f.out == nil {
		return
	}
	if b, err := json.Marshal(m); err == nil {
		f.out(b)
	}
}

func failMsg(code, text string) chat.Msg { return chat.Msg{T: "error", Code: code, Text: text} }

func (f *Facade) userInfoLocked(short string) chat.UserInfo {
	if short == f.me() {
		return chat.UserInfo{Name: short, Pub: f.node.ID.Box.PublicKey().Bytes(), Online: true}
	}
	c := f.book.Contacts[short]
	return chat.UserInfo{Name: short, Pub: c.BoxPub, Online: f.online[short]}
}

// usersLocked sends the user list: us and every contact whose key we know.
func (f *Facade) usersLocked(only ...string) {
	if !f.ready {
		return
	}
	names := only
	if len(names) == 0 {
		names = append(names, f.me())
		for s := range f.book.Contacts {
			names = append(names, s)
		}
	}
	var users []chat.UserInfo
	for _, s := range names {
		if s != f.me() && (f.book.Contacts[s] == nil || len(f.book.Contacts[s].BoxPub) != 32) {
			continue
		}
		users = append(users, f.userInfoLocked(s))
	}
	if len(users) > 0 {
		f.sendLocked(chat.Msg{T: "users", Users: users})
	}
	// Display names, for mesh-aware apps (a separate message so plain apps ignore it).
	for _, s := range names {
		if c := f.book.Contacts[s]; c != nil && c.Display != "" {
			f.sendLocked(chat.Msg{T: "display", Name: s, Text: c.Display})
		}
	}
}

func (f *Facade) roomLocked(room string) {
	var members []string
	for m := range f.book.Rooms[room] {
		members = append(members, m)
	}
	sort.Strings(members)
	f.sendLocked(chat.Msg{T: "room", Room: room, Members: members})
}

// FromApp handles one message from the app.
func (f *Facade) FromApp(raw []byte) {
	var m chat.Msg
	if json.Unmarshal(raw, &m) != nil {
		return
	}
	f.mu.Lock()
	defer f.mu.Unlock()
	switch m.T {
	case "hello":
		if !bytes.Equal(m.Pub, f.node.ID.Box.PublicKey().Bytes()) {
			f.sendLocked(failMsg("taken", "this app is not using the identity of this Driftline node"))
			return
		}
		ch, err := e2e.NewChallenge()
		if err != nil {
			return
		}
		f.challenge, f.claimName = ch, m.Name
		f.sendLocked(chat.Msg{T: "challenge", Eph: ch.Eph, Nonce: ch.Nonce})
		return
	case "auth":
		if f.challenge == nil || !f.challenge.Verify(f.node.ID.Box.PublicKey().Bytes(), f.claimName, m.Mac) {
			return
		}
		f.challenge, f.ready = nil, true
		f.sendLocked(chat.Msg{T: "welcome", Name: f.me(), Caps: []string{"call1", "mesh1"}, Text: f.node.Link()})
		f.usersLocked()
		for room := range f.book.Rooms {
			f.roomLocked(room)
		}
		for _, q := range f.queue {
			if f.out != nil {
				f.out(q.raw)
			}
		}
		return
	}
	if !f.ready {
		e := failMsg("auth", "not logged in")
		e.ID, e.To = m.ID, m.To
		f.sendLocked(e)
		return
	}
	switch m.T {
	case "got":
		f.queue = slices.DeleteFunc(f.queue, func(q queuedMsg) bool { return q.seq == m.Seq })
	case "contact":
		id, name, addrs, err := ParseLink(m.Name)
		if err != nil {
			f.sendLocked(failMsg("contact", err.Error()))
			return
		}
		if id == f.node.ID.ID {
			f.sendLocked(failMsg("contact", "that is your own ID"))
			return
		}
		display := strings.TrimSpace(m.Text)
		if display == "" {
			display = name
		}
		f.addContactLocked(id, display)
		go f.learnContact(id, addrs)
	case "join":
		if !chat.ValidName(m.Room) {
			return
		}
		if f.book.Rooms[m.Room] == nil {
			f.book.Rooms[m.Room] = map[string]bool{}
		}
		f.book.Rooms[m.Room][f.me()] = true
		f.saveLocked()
		f.roomLocked(m.Room)
		members := f.membersLocked(m.Room)
		env, _ := json.Marshal(envelope{V: 1, Room: m.Room, Members: members})
		for s, c := range f.book.Contacts {
			if f.book.Rooms[m.Room][s] {
				go f.node.Send(c.ID, "room", env)
			}
		}
	case "invite":
		c := f.book.Contacts[m.To]
		if c == nil || f.book.Rooms[m.Room] == nil || !f.book.Rooms[m.Room][f.me()] {
			f.sendLocked(failMsg("invite", "join the room and add the contact first"))
			return
		}
		f.book.Rooms[m.Room][m.To] = true
		f.saveLocked()
		f.roomLocked(m.Room)
		env, _ := json.Marshal(envelope{V: 1, Room: m.Room, Members: f.membersLocked(m.Room), Display: f.node.cfg.Name})
		for s, k := range f.book.Contacts { // the new member, and the others learn about them
			if f.book.Rooms[m.Room][s] {
				go f.node.Send(k.ID, "room", env)
			}
		}
	case "send":
		c := f.book.Contacts[m.To]
		if c == nil {
			e := failMsg("send", "unknown recipient")
			e.ID, e.To = m.ID, m.To
			f.sendLocked(e)
			return
		}
		env := envelope{V: 1, ID: m.ID, Room: m.Room, Box: m.Box, Display: f.node.cfg.Name}
		if m.Room != "" {
			env.Members = f.membersLocked(m.Room)
		}
		b, _ := json.Marshal(env)
		go func(id ID, msgID, to string) {
			how, err := f.node.Send(id, "chat", b)
			f.mu.Lock()
			defer f.mu.Unlock()
			if err != nil {
				e := failMsg("send", err.Error())
				e.ID, e.To = msgID, to
				f.sendLocked(e)
				return
			}
			_ = how
			f.sendLocked(chat.Msg{T: "ack", ID: msgID, To: to})
		}(c.ID, m.ID, m.To)
	case "signal":
		c := f.book.Contacts[m.To]
		if c == nil || len(m.Box) == 0 {
			return
		}
		b, _ := json.Marshal(envelope{V: 1, Box: m.Box})
		go func(id ID, to string) {
			if err := f.node.SendLive(id, "signal", b); err != nil {
				f.mu.Lock()
				e := failMsg("offline", to+" is offline")
				e.To = to
				f.sendLocked(e)
				f.mu.Unlock()
			}
		}(c.ID, m.To)
	}
}

func (f *Facade) membersLocked(room string) []string {
	var out []string
	for m := range f.book.Rooms[room] {
		out = append(out, m)
	}
	sort.Strings(out)
	return out
}

func (f *Facade) addContactLocked(id ID, display string) *contact {
	s := Short(id)
	c := f.book.Contacts[s]
	if c == nil {
		c = &contact{ID: id}
		f.book.Contacts[s] = c
	}
	if display != "" && len(display) <= maxNameLen {
		c.Display = display
	}
	f.saveLocked()
	return c
}

// learnContact finds a contact's record (box key, addresses) and tells the app.
func (f *Facade) learnContact(id ID, hints []string) {
	for _, a := range hints {
		if f.node.conn(id) != nil {
			break
		}
		f.node.dialAddr(a, &id)
	}
	r := f.node.Resolve(id)
	f.mu.Lock()
	defer f.mu.Unlock()
	c := f.book.Contacts[Short(id)]
	if c == nil {
		return
	}
	if r == nil {
		if len(c.BoxPub) != 32 {
			f.sendLocked(failMsg("contact", "not found in the network yet; it will be added when "+id.Short()+" is online"))
		}
		return
	}
	c.BoxPub = r.BoxPub
	if c.Display == "" {
		c.Display = r.Name
	}
	f.online[Short(id)] = f.node.conn(id) != nil || recent(r)
	f.saveLocked()
	f.usersLocked(Short(id))
}

func recent(r *Record) bool {
	return r.Expires-int64(recordTTL.Seconds())+int64((republish+5*time.Minute).Seconds()) > time.Now().Unix()
}

// presence refreshes contacts' online flags every 30 s.
func (f *Facade) presence() {
	t := time.NewTicker(30 * time.Second)
	defer t.Stop()
	for {
		select {
		case <-f.node.ctx.Done():
			return
		case <-t.C:
		}
		f.mu.Lock()
		var ids []ID
		for _, c := range f.book.Contacts {
			ids = append(ids, c.ID)
		}
		f.mu.Unlock()
		for _, id := range ids {
			r := f.node.Resolve(id)
			on := f.node.conn(id) != nil || (r != nil && recent(r))
			f.mu.Lock()
			s := Short(id)
			c := f.book.Contacts[s]
			changed := c != nil && f.online[s] != on
			f.online[s] = on
			if c != nil && r != nil && len(c.BoxPub) != 32 {
				c.BoxPub, changed = r.BoxPub, true
				f.saveLocked()
			}
			if changed {
				f.usersLocked(s)
			}
			f.mu.Unlock()
		}
	}
}

// fromMesh handles what other nodes send us.
func (f *Facade) fromMesh(from ID, kind string, raw []byte) {
	var env envelope
	if json.Unmarshal(raw, &env) != nil || env.V != 1 {
		return
	}
	s := Short(from)
	f.mu.Lock()
	c := f.book.Contacts[s]
	if c == nil {
		c = f.addContactLocked(from, env.Display) // anyone with your ID can write to you
	}
	if len(c.BoxPub) != 32 {
		f.mu.Unlock()
		f.learnContact(from, nil) // the app needs the sender's key to open the box
		f.mu.Lock()
	}
	defer f.mu.Unlock()
	if len(c.BoxPub) != 32 {
		return
	}
	f.online[s] = true
	if env.Room != "" && chat.ValidName(env.Room) {
		if f.book.Rooms[env.Room] == nil {
			f.book.Rooms[env.Room] = map[string]bool{f.me(): true}
		}
		f.book.Rooms[env.Room][s] = true
		for _, mem := range env.Members {
			if len(mem) == 32 && strings.HasPrefix(mem, "dl1") {
				f.book.Rooms[env.Room][mem] = true
			}
		}
		f.saveLocked()
		f.roomLocked(env.Room)
	}
	switch kind {
	case "chat":
		if len(env.Box) == 0 || len(env.ID) > chat.MaxID {
			return
		}
		f.seq++
		m := chat.Msg{T: "msg", Seq: f.seq, ID: env.ID, From: s, To: f.me(), Room: env.Room, Box: env.Box}
		b, err := json.Marshal(m)
		if err != nil || len(b) > wire.MaxMessage {
			return
		}
		if len(f.queue) < 2000 {
			f.queue = append(f.queue, queuedMsg{f.seq, b})
		}
		if f.ready && f.out != nil {
			f.out(b)
		}
	case "signal":
		if len(env.Box) > 0 {
			f.sendLocked(chat.Msg{T: "signal", From: s, Box: env.Box})
		}
	}
}

// Datagrams: call media. The node payload is "c" + what the app sent after the name.
func (f *Facade) DatagramFromApp(b []byte) {
	if len(b) < 3 || b[0] != wire.DatagramCall || int(b[1]) == 0 || 2+int(b[1]) >= len(b) {
		return
	}
	to := string(b[2 : 2+int(b[1])])
	f.mu.Lock()
	c := f.book.Contacts[to]
	f.mu.Unlock()
	if c != nil {
		f.node.SendDatagram(c.ID, append([]byte{'c'}, b[2+int(b[1]):]...))
	}
}

func (f *Facade) datagramFromMesh(from ID, p []byte) {
	if len(p) < 2 || p[0] != 'c' {
		return
	}
	s := Short(from)
	f.mu.Lock()
	out := f.outDG
	f.mu.Unlock()
	if out != nil {
		b := append([]byte{wire.DatagramCall, byte(len(s))}, s...)
		out(append(b, p[1:]...))
	}
}
