package mesh

import (
	"encoding/binary"
	"encoding/json"
	"errors"
	"io"
)

const maxFrame = 256 << 10

// Msg is every RPC request and reply.
type Msg struct {
	Op      string   `json:"op"`
	Err     string   `json:"err,omitempty"`
	Record  *Record  `json:"record,omitempty"`
	Records []Record `json:"records,omitempty"`
	Seen    string   `json:"seen,omitempty"`
	Target  *ID      `json:"target,omitempty"`
	From    *ID      `json:"from,omitempty"`
	To      *ID      `json:"to,omitempty"`
	Box     []byte   `json:"box,omitempty"`
	Kind    string   `json:"kind,omitempty"`
	TS      int64    `json:"ts,omitempty"`
	Sig     []byte   `json:"sig,omitempty"`
	Addr    string   `json:"addr,omitempty"`
	Items   []Mail   `json:"items,omitempty"`
	Inner   *Msg     `json:"inner,omitempty"`
}

// Mail is a sealed message kept for an offline node.
type Mail struct {
	From ID     `json:"from"`
	Kind string `json:"kind"`
	Box  []byte `json:"box"`
	TS   int64  `json:"ts"`
}

func writeMsg(w io.Writer, m *Msg) error {
	b, err := json.Marshal(m)
	if err != nil {
		return err
	}
	if len(b) > maxFrame {
		return errors.New("message too large")
	}
	var hdr [4]byte
	binary.BigEndian.PutUint32(hdr[:], uint32(len(b)))
	if _, err := w.Write(hdr[:]); err != nil {
		return err
	}
	_, err = w.Write(b)
	return err
}

func readMsg(r io.Reader) (*Msg, error) {
	var hdr [4]byte
	if _, err := io.ReadFull(r, hdr[:]); err != nil {
		return nil, err
	}
	n := binary.BigEndian.Uint32(hdr[:])
	if n == 0 || n > maxFrame {
		return nil, errors.New("frame size out of range")
	}
	b := make([]byte, n)
	if _, err := io.ReadFull(r, b); err != nil {
		return nil, err
	}
	var m Msg
	if err := json.Unmarshal(b, &m); err != nil {
		return nil, err
	}
	return &m, nil
}
