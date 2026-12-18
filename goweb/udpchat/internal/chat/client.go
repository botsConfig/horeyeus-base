package chat

import (
	"bytes"
	"crypto/ecdh"
	"crypto/rand"
	"encoding/json"
	"errors"
	"slices"
	"strings"
	"time"

	"horeyeus/udpchat/internal/e2e"
)

// ChatID names a direct conversation or a room.
type ChatID struct {
	Room bool
	Name string
}

type User struct {
	Name     string
	Pub      []byte // the trusted key: pinned on first sight
	Online   bool
	Verified bool // the user compared the safety number
	// KeyChanged is set when the server announces another key, NewPub, for
	// this name. Nothing is sent to or accepted from such a contact until
	// AcceptKey.
	KeyChanged bool
	NewPub     []byte
}

type Message struct {
	From    string
	Text    string
	Time    time.Time
	Mine    bool
	Warning bool
	Pending int // recipients the server has not accepted it for yet
	Failed  bool

	id     string
	room   string
	failed []string // recipients to retry
}

type Chat struct {
	Messages []*Message
	Unread   int
}

type body struct {
	ID   string `json:"id"`
	TS   int64  `json:"ts"`
	Text string `json:"text"`
}

type pending struct {
	msg  Msg
	note *Message
}

// Client is the app state. It is not safe for concurrent use.
type Client struct {
	Name      string
	Connected bool
	Ready     bool // logged in
	NeedName  bool // this identity has no username yet
	Notice    string
	Users     map[string]*User
	Rooms     map[string][]string // room -> members
	Chats     map[ChatID]*Chat
	Current   ChatID
	OnChange  func()
	// Save, if set, keeps a blob for Load in a later run.
	Save         func([]byte)
	StoreWarning string
	Elsewhere    bool // this identity signed in from another window
	// Caps is what the server supports beyond chat ("call1": calls).
	Caps []string
	// OnSignal, if set, gets sealed call signals (see internal/call).
	OnSignal func(from string, box []byte)
	// OnOffline, if set, learns that a signal could not reach name.
	OnOffline func(name string)
	// Mesh (no server, design/MESH.md): display names by username and our contact link.
	Display map[string]string
	Link    string

	priv   *ecdh.PrivateKey
	send   func([]byte)
	want   string // username being claimed
	joined map[string]bool
	outbox []pending
	seen   map[string]bool
	pins   map[string]pin
}

func New(seed []byte, send func([]byte)) (*Client, error) {
	priv, err := e2e.Identity(seed)
	if err != nil {
		return nil, err
	}
	return &Client{
		priv: priv, send: send,
		Users: map[string]*User{}, Rooms: map[string][]string{}, Chats: map[ChatID]*Chat{},
		joined: map[string]bool{}, seen: map[string]bool{}, pins: map[string]pin{},
	}, nil
}

func (c *Client) put(m Msg) {
	b, err := json.Marshal(m)
	if err == nil {
		c.send(b)
	}
}

func (c *Client) changed() {
	if c.OnChange != nil {
		c.OnChange()
	}
}

func (c *Client) hello() {
	name := c.Name
	if name == "" {
		name = c.want
	}
	c.put(Msg{T: "hello", Name: name, Pub: c.priv.PublicKey().Bytes()})
}

// Connect is called at start and every time the link comes back.
func (c *Client) Connect() {
	c.Connected, c.Ready, c.Elsewhere = true, false, false
	c.hello()
	c.changed()
}

func (c *Client) Disconnect(reason string) {
	c.Connected, c.Ready = false, false
	c.Notice = "disconnected: " + reason
	for _, u := range c.Users {
		u.Online = false
	}
	c.changed()
}

// Register claims a username for this identity.
func (c *Client) Register(name string) error {
	name = strings.ToLower(strings.TrimSpace(name))
	if !ValidName(name) {
		return errors.New("use 1-32 of a-z 0-9 _ . -")
	}
	c.want, c.Notice = name, ""
	c.hello()
	c.changed()
	return nil
}

// Join creates the room if needed and joins it.
func (c *Client) Join(room string) error {
	room = strings.ToLower(strings.TrimSpace(room))
	if !ValidName(room) {
		return errors.New("use 1-32 of a-z 0-9 _ . -")
	}
	c.joined[room] = true
	if c.Ready {
		c.put(Msg{T: "join", Room: room})
	}
	c.Open(ChatID{Room: true, Name: room})
	return nil
}

func (c *Client) Joined(room string) bool { return c.joined[room] }

func (c *Client) chat(id ChatID) *Chat {
	ch := c.Chats[id]
	if ch == nil {
		ch = &Chat{}
		c.Chats[id] = ch
	}
	return ch
}

// Open makes a conversation current and clears its unread count.
func (c *Client) Open(id ChatID) {
	c.Current = id
	c.chat(id).Unread = 0
	c.changed()
}

// SafetyNumber for a contact, "" if unknown. After a key change it is the
// number for the new key, the one to compare before accepting it.
func (c *Client) SafetyNumber(name string) string {
	u := c.Users[name]
	if u == nil {
		return ""
	}
	pub := u.Pub
	if u.KeyChanged {
		pub = u.NewPub
	}
	return e2e.SafetyNumber(c.priv.PublicKey().Bytes(), pub)
}

// seal encrypts a message of ours for one recipient.
func (c *Client) seal(note *Message, u *User) (pending, error) {
	plain, err := json.Marshal(body{ID: note.id, TS: note.Time.Unix(), Text: note.Text})
	if err != nil {
		return pending{}, err
	}
	box, err := e2e.Seal(c.priv, u.Pub, c.Name, u.Name, note.room, plain)
	if err != nil {
		return pending{}, err
	}
	return pending{Msg{T: "send", ID: note.id, To: u.Name, Room: note.room, Box: box}, note}, nil
}

// Retry sends a failed message again to those who did not get it.
func (c *Client) Retry(note *Message) {
	if !c.Ready {
		return
	}
	var kept []string
	for _, name := range note.failed {
		u := c.Users[name]
		if u == nil || u.KeyChanged {
			kept = append(kept, name)
			continue
		}
		p, err := c.seal(note, u)
		if err != nil {
			kept = append(kept, name)
			continue
		}
		note.Pending++
		c.outbox = append(c.outbox, p)
		c.put(p.msg)
	}
	note.failed, note.Failed = kept, len(kept) > 0
	c.changed()
}

// SendText encrypts text once per recipient and queues it.
func (c *Client) SendText(to ChatID, text string) error {
	if c.Name == "" {
		return errors.New("pick a username first")
	}
	if text == "" {
		return nil
	}
	if len(text) > MaxText {
		return errors.New("message too long")
	}
	var recipients []string
	room := ""
	if to.Room {
		if !c.joined[to.Name] {
			return errors.New("join the room first")
		}
		room = to.Name
		recipients = c.Rooms[room]
	} else {
		u := c.Users[to.Name]
		if u == nil {
			return errors.New("unknown contact")
		}
		if u.KeyChanged {
			return errors.New("refused: the key of " + to.Name + " changed")
		}
		recipients = []string{to.Name}
	}

	now := time.Now()
	note := &Message{From: c.Name, Text: text, Time: now, Mine: true, id: rand.Text(), room: room}
	var queued []pending
	var refused []string
	for _, name := range recipients {
		if name == c.Name {
			continue
		}
		u := c.Users[name]
		if u == nil || u.KeyChanged {
			refused = append(refused, name)
			continue
		}
		p, err := c.seal(note, u)
		if err != nil {
			return err
		}
		queued = append(queued, p)
	}
	note.Pending = len(queued)
	ch := c.chat(to)
	ch.Messages = append(ch.Messages, note)
	if len(refused) > 0 {
		ch.Messages = append(ch.Messages, &Message{Text: "Not sent to " + strings.Join(refused, ", ") + ": key changed or unknown.", Time: now, Warning: true})
	}
	c.outbox = append(c.outbox, queued...)
	if c.Ready {
		for _, p := range queued {
			c.put(p.msg)
		}
	}
	c.changed()
	return nil
}

func (c *Client) settle(id, to string, failed bool) {
	c.outbox = slices.DeleteFunc(c.outbox, func(p pending) bool {
		if p.msg.ID != id || p.msg.To != to {
			return false
		}
		p.note.Pending--
		if failed {
			p.note.Failed = true
			p.note.failed = append(p.note.failed, to)
		}
		return true
	})
}

// Handle processes one message from the server.
func (c *Client) Handle(raw []byte) {
	var m Msg
	if json.Unmarshal(raw, &m) != nil {
		return
	}
	switch m.T {
	case "challenge":
		name := c.Name
		if name == "" {
			name = c.want
		}
		mac, err := e2e.Prove(c.priv, name, m.Eph, m.Nonce)
		if err != nil {
			return
		}
		c.put(Msg{T: "auth", Mac: mac})
		return
	case "signal":
		if c.OnSignal != nil && len(m.Box) > 0 {
			c.OnSignal(m.From, m.Box)
		}
		return
	case "display":
		if ValidName(m.Name) && m.Text != "" {
			if c.Display == nil {
				c.Display = map[string]string{}
			}
			c.Display[m.Name] = strings.Map(func(r rune) rune {
				if r < 0x20 || r == 0x7f {
					return -1
				}
				return r
			}, m.Text)
		}
	case "welcome":
		c.Caps = m.Caps
		c.Link = ""
		if slices.Contains(m.Caps, "mesh1") {
			c.Link = m.Text
		}
		c.Name, c.Ready, c.NeedName, c.Notice = m.Name, true, false, ""
		clear(c.Rooms)
		for _, u := range c.Users {
			u.Online = false
		}
		for room := range c.joined {
			c.put(Msg{T: "join", Room: room})
		}
		for _, p := range c.outbox {
			c.put(p.msg)
		}
	case "users":
		dirty := false
		for _, i := range m.Users {
			dirty = c.user(i) || dirty
		}
		if dirty {
			c.persist()
		}
	case "room":
		if old := c.Rooms[m.Room]; old != nil && c.joined[m.Room] {
			ch := c.chat(ChatID{Room: true, Name: m.Room})
			for _, n := range m.Members {
				if n != c.Name && !slices.Contains(old, n) {
					ch.Messages = append(ch.Messages, &Message{Text: n + " joined.", Time: time.Now(), Warning: true})
				}
			}
		}
		c.Rooms[m.Room] = m.Members
		if slices.Contains(m.Members, c.Name) {
			c.joined[m.Room] = true
		}
	case "msg":
		c.receive(m)
		c.put(Msg{T: "got", Seq: m.Seq})
	case "ack":
		c.settle(m.ID, m.To, false)
	case "error":
		if m.Code == "offline" && m.ID == "" {
			if c.OnOffline != nil {
				c.OnOffline(m.To)
			}
			return
		}
		c.settle(m.ID, m.To, true)
		c.Notice = m.Text
		switch m.Code {
		case "noname":
			c.NeedName = true
			c.Notice = ""
		case "taken":
			c.NeedName, c.want = true, ""
		case "replaced":
			c.Ready, c.Elsewhere = false, true
		}
	default:
		return
	}
	c.changed()
}

// user records what the server says about a contact and reports whether a new
// key was pinned.
func (c *Client) user(i UserInfo) (pinned bool) {
	if len(i.Pub) != 32 || !ValidName(i.Name) {
		return false
	}
	u := c.Users[i.Name]
	if u == nil {
		p, ok := c.pins[i.Name]
		if !ok && i.Name != c.Name {
			p = pin{pub: i.Pub}
			c.pins[i.Name] = p
			pinned = true
		} else if !ok {
			p = pin{pub: i.Pub}
		}
		u = &User{Name: i.Name, Pub: p.pub, Verified: p.verified}
		c.Users[i.Name] = u
	}
	u.Online = i.Online
	switch {
	case bytes.Equal(u.Pub, i.Pub):
		u.KeyChanged, u.NewPub = false, nil
	case !bytes.Equal(u.NewPub, i.Pub):
		u.KeyChanged, u.NewPub = true, i.Pub
		c.system(i.Name, "WARNING: the key of "+i.Name+" changed. Messages to and from this contact are refused until you accept the new key.")
		// What is still waiting was sealed for the old key.
		var drop []pending
		for _, p := range c.outbox {
			if p.msg.To == i.Name {
				drop = append(drop, p)
			}
		}
		for _, p := range drop {
			c.settle(p.msg.ID, p.msg.To, true)
		}
	}
	return pinned
}

func (c *Client) receive(m Msg) {
	id := ChatID{Name: m.From}
	if m.Room != "" {
		id = ChatID{Room: true, Name: m.Room}
	}
	add := func(msg *Message) {
		ch := c.chat(id)
		ch.Messages = append(ch.Messages, msg)
		if c.Current != id {
			ch.Unread++
		}
	}
	reject := func(why string) {
		add(&Message{From: m.From, Text: "Message from " + m.From + " rejected: " + why + ".", Time: time.Now(), Warning: true})
	}
	u := c.Users[m.From]
	switch {
	case u == nil:
		reject("unknown sender")
		return
	case u.KeyChanged:
		reject("the sender's key changed")
		return
	}
	plain, err := e2e.Open(c.priv, u.Pub, m.From, c.Name, m.Room, m.Box)
	var b body
	if err != nil || json.Unmarshal(plain, &b) != nil {
		reject("it could not be verified")
		return
	}
	key := m.From + "\x00" + m.Room + "\x00" + b.ID
	if c.seen[key] {
		return
	}
	c.seen[key] = true
	add(&Message{From: m.From, Text: b.Text, Time: time.Unix(b.TS, 0)})
}

// Priv is the identity key, for the call layer.
func (c *Client) Priv() *ecdh.PrivateKey { return c.priv }

// PeerKey is the trusted key of a contact, nil if unknown or changed.
func (c *Client) PeerKey(name string) []byte {
	u := c.Users[name]
	if u == nil || u.KeyChanged {
		return nil
	}
	return u.Pub
}

// CanCall reports whether this server carries calls.
func (c *Client) CanCall() bool { return c.Ready && slices.Contains(c.Caps, "call1") }

// SendSignal sends a sealed call signal; it reaches to only if they are online.
func (c *Client) SendSignal(to string, box []byte) { c.put(Msg{T: "signal", To: to, Box: box}) }

// Note adds a line to a direct conversation (missed call, call ended).
func (c *Client) Note(name, text string) {
	id := ChatID{Name: name}
	ch := c.chat(id)
	ch.Messages = append(ch.Messages, &Message{Text: text, Time: time.Now(), Warning: true})
	if c.Current != id {
		ch.Unread++
	}
	c.changed()
}

// Mesh reports whether the app talks to the local mesh node instead of a server.
func (c *Client) Mesh() bool { return slices.Contains(c.Caps, "mesh1") }

// Label is the name to show: the display name on the mesh, else the username.
func (c *Client) Label(name string) string {
	if d := c.Display[name]; d != "" && strings.HasPrefix(name, "dl1") {
		return d + " (" + name[:9] + ")"
	}
	return name
}

// AddContact adds someone on the mesh from their link or ID.
func (c *Client) AddContact(link, display string) {
	c.Notice = ""
	c.put(Msg{T: "contact", Name: strings.TrimSpace(link), Text: strings.TrimSpace(display)})
}

// Invite adds a contact to a room on the mesh.
func (c *Client) Invite(room, to string) { c.put(Msg{T: "invite", Room: room, To: to}) }
