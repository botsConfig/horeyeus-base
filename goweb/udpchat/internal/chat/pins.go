package chat

import (
	"encoding/base64"
	"encoding/json"
	"errors"
	"strings"
	"time"
)

// MaxData is the largest blob the helper keeps for the app.
const MaxData = 1 << 20

// pin is the key trusted for a contact.
type pin struct {
	pub      []byte
	verified bool
}

// store is the saved form: name -> base64 key, with "!" after a verified one.
type store struct {
	V    int               `json:"v"`
	Pins map[string]string `json:"pins"`
}

// Load restores the pins of an earlier run; call it before Connect.
func (c *Client) Load(blob []byte) error {
	if len(blob) == 0 {
		return nil
	}
	pins := map[string]pin{}
	var s store
	err := json.Unmarshal(blob, &s)
	if err == nil && s.V != 1 {
		err = errors.New("unknown version")
	}
	for name, v := range s.Pins {
		text, verified := strings.CutSuffix(v, "!")
		pub, derr := base64.RawStdEncoding.DecodeString(text)
		if derr != nil || len(pub) != 32 {
			err = errors.New("damaged key")
			break
		}
		pins[name] = pin{pub, verified}
	}
	if err != nil {
		c.StoreWarning = "Saved contact keys are unreadable: compare safety numbers again."
		return err
	}
	c.pins = pins
	return nil
}

func (c *Client) persist() {
	if c.Save == nil {
		return
	}
	s := store{V: 1, Pins: make(map[string]string, len(c.pins))}
	for name, p := range c.pins {
		v := base64.RawStdEncoding.EncodeToString(p.pub)
		if p.verified {
			v += "!"
		}
		s.Pins[name] = v
	}
	b, err := json.Marshal(s)
	if err != nil || len(b) > MaxData {
		c.StoreWarning = "Too many contacts: their keys are no longer saved."
		return
	}
	c.Save(b)
}

func (c *Client) system(name, text string) {
	ch := c.chat(ChatID{Name: name})
	ch.Messages = append(ch.Messages, &Message{Text: text, Time: time.Now(), Warning: true})
}

// Verify records that the user compared the safety number of a contact.
func (c *Client) Verify(name string) {
	u := c.Users[name]
	if u == nil || u.KeyChanged {
		return
	}
	u.Verified = true
	c.pins[name] = pin{u.Pub, true}
	c.persist()
	c.changed()
}

// AcceptKey trusts the changed key of a contact from now on.
func (c *Client) AcceptKey(name string) {
	u := c.Users[name]
	if u == nil || !u.KeyChanged {
		return
	}
	u.Pub, u.NewPub, u.KeyChanged, u.Verified = u.NewPub, nil, false, false
	c.pins[name] = pin{pub: u.Pub}
	c.system(name, "New key accepted for "+name+".")
	c.persist()
	c.changed()
}
