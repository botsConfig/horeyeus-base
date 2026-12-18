package mesh

import (
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"sync"
	"time"
)

const (
	mailTTL          = 7 * 24 * time.Hour
	mailPerRecipient = 1 << 20
	mailItems        = 300
	mailTotal        = 64 << 20
)

// mailbox keeps sealed messages for offline nodes near us in the directory.
type mailbox struct {
	path  string
	mu    sync.Mutex
	boxes map[ID][]Mail
	total int
	dirty bool
}

func openMailbox(dir string) (*mailbox, error) {
	m := &mailbox{boxes: map[ID][]Mail{}}
	if dir == "" {
		return m, nil
	}
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return nil, err
	}
	m.path = filepath.Join(dir, "mailbox.json")
	if b, err := os.ReadFile(m.path); err == nil {
		var saved map[string][]Mail
		if json.Unmarshal(b, &saved) == nil {
			for k, v := range saved {
				if id, err := ParseID(k); err == nil {
					m.boxes[id] = v
					for _, it := range v {
						m.total += len(it.Box)
					}
				}
			}
		}
	}
	m.expire()
	return m, nil
}

func (m *mailbox) put(to ID, it Mail) error {
	m.mu.Lock()
	defer m.mu.Unlock()
	size := 0
	for _, x := range m.boxes[to] {
		size += len(x.Box)
	}
	if len(m.boxes[to]) >= mailItems || size+len(it.Box) > mailPerRecipient || m.total+len(it.Box) > mailTotal {
		return errors.New("mailbox full")
	}
	m.boxes[to] = append(m.boxes[to], it)
	m.total += len(it.Box)
	m.dirty = true
	go m.save()
	return nil
}

func (m *mailbox) take(id ID) []Mail {
	m.mu.Lock()
	defer m.mu.Unlock()
	items := m.boxes[id]
	delete(m.boxes, id)
	for _, it := range items {
		m.total -= len(it.Box)
	}
	if len(items) > 0 {
		m.dirty = true
		go m.save()
	}
	return items
}

func (m *mailbox) expire() {
	m.mu.Lock()
	cut := time.Now().Add(-mailTTL).Unix()
	for id, items := range m.boxes {
		kept := items[:0]
		for _, it := range items {
			if it.TS >= cut {
				kept = append(kept, it)
			} else {
				m.total -= len(it.Box)
				m.dirty = true
			}
		}
		if len(kept) == 0 {
			delete(m.boxes, id)
		} else {
			m.boxes[id] = kept
		}
	}
	m.mu.Unlock()
	m.save()
}

func (m *mailbox) save() {
	m.mu.Lock()
	defer m.mu.Unlock()
	if m.path == "" || !m.dirty {
		return
	}
	out := make(map[string][]Mail, len(m.boxes))
	for id, v := range m.boxes {
		out[id.String()] = v
	}
	b, err := json.Marshal(out)
	if err != nil {
		return
	}
	tmp := m.path + ".tmp"
	if os.WriteFile(tmp, b, 0o600) == nil && os.Rename(tmp, m.path) == nil {
		m.dirty = false
	}
}
