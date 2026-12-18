//go:build js && wasm

// Voice and video calls in the app (protocol: design/CALLS.md). Call state and
// encryption are Go (internal/call); capture and playback use what every
// WebView has: getUserMedia, one ScriptProcessor node for audio in and out,
// and a canvas that makes JPEG frames. Media datagrams go through
// window.horeyeusUDP.dgram / ondgram.

package main

import (
	"encoding/base64"
	"encoding/binary"
	"math"
	"strconv"
	"syscall/js"
	"time"

	"horeyeus/udpchat/internal/call"
	"horeyeus/udpchat/internal/chat"
)

const callCSS = `
.dl-call{display:flex;flex-direction:column;gap:8px;padding:10px 16px;background:var(--panel2);border-bottom:1px solid var(--line)}
.dl-call-row{display:flex;align-items:center;gap:10px;flex-wrap:wrap}
.dl-call-title{font-weight:600;flex:1;min-width:0}
.dl-call-note{font-size:13px;color:var(--warn)}
.dl-call-stage{position:relative;height:min(42vh,420px);background:var(--bg);border-radius:12px;overflow:hidden}
.dl-call-remote{width:100%;height:100%;object-fit:contain}
.dl-call-local{position:absolute;right:10px;bottom:10px;width:min(22%,220px);border-radius:8px;border:1px solid var(--line);background:#000}
.dl-call-wait{position:absolute;inset:0;display:grid;place-items:center;color:var(--muted);font-size:14px}
.dl-btn-bad{background:#a83c58;border-color:#a83c58;color:#fff;font-weight:600}
.dl-ring{position:fixed;inset:0;display:grid;place-items:center;background:rgba(10,6,20,.6);z-index:20}
.dl-ring[hidden],.dl-call[hidden],.dl-call [hidden],.dl-mesh[hidden],.dl-mesh-note[hidden],.dl-btn[hidden]{display:none!important}
.dl-ring .dl-card{text-align:center;border-color:var(--accent)}
.dl-ring-btns{display:flex;gap:8px;justify-content:center;flex-wrap:wrap;margin-top:12px}
`

type callState struct {
	peer, id          string
	phase             string // "out", "in", "active"
	video, peerVideo  bool
	muted             bool
	since             time.Time
	myKey, peerKey    []byte
	send, recv        *call.Media
	seq               uint64
	stream, ctx, node js.Value // media stream, AudioContext, ScriptProcessor
	videoEl, canvas   js.Value
	stopVideo         chan struct{}
	audioIndex        uint32
	enc               resampler
	play              []float32
	playing           bool
	nextIndex         uint32
	haveNext          bool
	asm               assembler
	note              string
}

var (
	cur                                     *callState
	callBar, callTitle, callNote, callStage js.Value
	remoteImg, localVid, waitText           js.Value
	muteBtn, camBtn, hangBtn                js.Value
	ring, ringName, ringKind, ringVideo     js.Value
	callBtn, videoBtn                       js.Value
	callFuncs                               []js.Func
)

func mediaOK() bool {
	md := js.Global().Get("navigator").Get("mediaDevices")
	return md.Truthy() && md.Get("getUserMedia").Truthy()
}

// buildCalls adds the call bar, the ringing dialog and the head buttons.
func buildCalls(headEl js.Value) {
	st := el(doc.Get("head"), "style", "", "")
	st.Set("textContent", callCSS)

	callBtn = button(headEl, "dl-btn", "Call", func() { startCall(false) })
	videoBtn = button(headEl, "dl-btn", "Video", func() { startCall(true) })

	callBar = doc.Call("createElement", "div")
	callBar.Set("className", "dl-call")
	callBar.Set("hidden", true)
	row := el(callBar, "div", "dl-call-row", "")
	callTitle = el(row, "span", "dl-call-title", "")
	muteBtn = button(row, "dl-btn", "Mute", toggleMute)
	camBtn = button(row, "dl-btn", "Camera on", toggleCamera)
	hangBtn = button(row, "dl-btn dl-btn-bad", "Hang up", func() { hangup("") })
	callNote = el(callBar, "div", "dl-call-note", "")
	callStage = el(callBar, "div", "dl-call-stage", "")
	remoteImg = el(callStage, "canvas", "dl-call-remote", "")
	waitText = el(callStage, "div", "dl-call-wait", "")
	localVid = el(callStage, "video", "dl-call-local", "")
	localVid.Set("muted", true)
	localVid.Set("autoplay", true)
	localVid.Call("setAttribute", "playsinline", "")

	ring = el(doc.Get("body"), "div", "dl-ring", "")
	ring.Set("hidden", true)
	card := el(ring, "div", "dl-card", "")
	ringName = el(card, "h1", "", "")
	ringKind = el(card, "p", "", "")
	btns := el(card, "div", "dl-ring-btns", "")
	button(btns, "dl-btn dl-btn-primary", "Answer", func() { accept(false) })
	ringVideo = button(btns, "dl-btn dl-btn-primary", "Answer with video", func() { accept(true) })
	button(btns, "dl-btn dl-btn-bad", "Decline", func() { hangup("") })

	client.OnSignal = onSignal
	client.OnOffline = func(name string) {
		if cur != nil && cur.peer == name {
			end(name + " is offline")
		}
	}
	udp.Set("ondgram", js.FuncOf(func(_ js.Value, args []js.Value) any {
		if b, err := base64.StdEncoding.DecodeString(args[0].String()); err == nil {
			onDatagram(b)
		}
		return nil
	}))
	go func() { // unanswered calls end by themselves; the call timer
		for range time.Tick(time.Second) {
			if cur != nil && cur.phase != "active" && time.Since(cur.since) > 45*time.Second {
				hangup("no answer")
			}
			if cur != nil {
				renderCall()
			}
		}
	}()
}

// renderCall updates the call UI; render() calls it too.
func renderCall() {
	id := client.Current
	u := client.Users[id.Name]
	dm := id.Name != "" && !id.Room && u != nil
	can := client.CanCall() && dm && u.Online && !u.KeyChanged && cur == nil && udp.Get("dgram").Truthy()
	for _, b := range []js.Value{callBtn, videoBtn} {
		b.Set("hidden", !dm || !client.CanCall())
		b.Set("disabled", !can)
	}
	videoBtn.Set("hidden", !dm || !client.CanCall() || !mediaOK())
	if !mediaOK() {
		callBtn.Set("title", "This window has no microphone access: you will hear the other side only")
	}

	ring.Set("hidden", cur == nil || cur.phase != "in")
	if cur != nil && cur.phase == "in" {
		ringName.Set("textContent", cur.peer)
		ringKind.Set("textContent", map[bool]string{true: "Video call", false: "Voice call"}[cur.video])
		ringVideo.Set("hidden", !cur.video || !mediaOK())
	}
	show := cur != nil && cur.phase != "in"
	callBar.Set("hidden", !show)
	if !show {
		return
	}
	if callBar.Get("parentNode").IsNull() || !callBar.Get("parentNode").Equal(pane) {
		pane.Call("insertBefore", callBar, pane.Get("firstChild"))
	}
	if cur.phase == "out" {
		callTitle.Set("textContent", "Calling "+cur.peer+"...")
	} else {
		s := int(time.Since(cur.since).Seconds())
		callTitle.Set("textContent", cur.peer+" - "+strconv.Itoa(s/60)+":"+pad2(s%60)+" - end-to-end encrypted")
	}
	active := cur.phase == "active"
	muteBtn.Set("hidden", !active)
	camBtn.Set("hidden", !active || !mediaOK())
	muteBtn.Set("textContent", map[bool]string{true: "Unmute", false: "Mute"}[cur.muted])
	camBtn.Set("textContent", map[bool]string{true: "Camera off", false: "Camera on"}[cur.video])
	hangBtn.Set("textContent", map[bool]string{true: "Hang up", false: "Cancel"}[active])
	callNote.Set("textContent", cur.note)
	callNote.Set("hidden", cur.note == "")
	callStage.Set("hidden", !active || (!cur.video && !cur.peerVideo))
	localVid.Set("hidden", !cur.video)
	remoteImg.Set("hidden", !cur.peerVideo)
	waitText.Set("textContent", map[bool]string{true: "", false: "Camera off"}[cur.peerVideo])
}

func pad2(n int) string {
	if n < 10 {
		return "0" + strconv.Itoa(n)
	}
	return strconv.Itoa(n)
}

func signal(to string, s call.Signal) {
	peer := client.PeerKey(to)
	if peer == nil {
		return
	}
	s.TS = time.Now().Unix()
	if b, err := call.SealSignal(client.Priv(), peer, client.Name, to, s); err == nil {
		client.SendSignal(to, b)
	}
}

func startCall(video bool) {
	id := client.Current
	if cur != nil || id.Room || client.PeerKey(id.Name) == nil || !client.CanCall() {
		return
	}
	video = video && mediaOK()
	cur = &callState{peer: id.Name, id: call.NewID(), phase: "out", video: video, since: time.Now(), myKey: call.NewKey()}
	// Made inside the click: WebViews only let audio start from a user gesture.
	cur.ctx = newAudioContext()
	signal(cur.peer, call.Signal{ID: cur.id, Op: call.OpInvite, Video: video, Key: cur.myKey})
	render()
}

func accept(video bool) {
	if cur == nil || cur.phase != "in" {
		return
	}
	cur.video = video && mediaOK()
	signal(cur.peer, call.Signal{ID: cur.id, Op: call.OpAccept, Video: cur.video, Key: cur.myKey})
	activate()
}

func hangup(why string) {
	if cur == nil {
		return
	}
	op := call.OpHangup
	if cur.phase == "in" {
		op = call.OpDecline
	}
	signal(cur.peer, call.Signal{ID: cur.id, Op: op})
	end(why)
}

func end(why string) {
	c := cur
	if c == nil {
		return
	}
	cur = nil
	stopMedia(c)
	var text string
	switch c.phase {
	case "active":
		s := int(time.Since(c.since).Seconds())
		text = "Call ended (" + strconv.Itoa(s/60) + ":" + pad2(s%60) + ")"
	case "out":
		text = "Call not answered"
	default:
		text = "Missed call from " + c.peer
	}
	if why != "" && c.phase != "in" {
		text += ": " + why
	}
	client.Note(c.peer, text)
	render()
}

func onSignal(from string, box []byte) {
	peer := client.PeerKey(from)
	if peer == nil {
		return
	}
	s, err := call.OpenSignal(client.Priv(), peer, from, client.Name, box)
	if err != nil {
		return
	}
	same := cur != nil && cur.peer == from && cur.id == s.ID
	switch s.Op {
	case call.OpInvite:
		if _, err := call.Tag(s.ID); err != nil || len(s.Key) != 32 || same {
			return
		}
		if cur != nil {
			signal(from, call.Signal{ID: s.ID, Op: call.OpBusy})
			client.Note(from, "Missed call from "+from+" (you were in another call)")
			return
		}
		cur = &callState{peer: from, id: s.ID, phase: "in", video: s.Video, peerVideo: s.Video, since: time.Now(),
			myKey: call.NewKey(), peerKey: s.Key}
		signal(from, call.Signal{ID: s.ID, Op: call.OpRinging})
	case call.OpAccept:
		if !same || cur.phase != "out" || len(s.Key) != 32 {
			return
		}
		cur.peerKey, cur.peerVideo = s.Key, s.Video
		activate()
	case call.OpDecline, call.OpBusy, call.OpHangup:
		if !same {
			return
		}
		why := ""
		if s.Op == call.OpDecline {
			why = from + " declined"
		} else if s.Op == call.OpBusy {
			why = from + " is in another call"
		}
		end(why)
		return
	case call.OpMedia:
		if same {
			cur.peerVideo = s.Video
		}
	}
	render()
}

func activate() {
	c := cur
	var err error
	if c.send, err = call.NewMedia(c.id, c.myKey); err == nil {
		c.recv, err = call.NewMedia(c.id, c.peerKey)
	}
	if err != nil {
		end("bad call keys")
		return
	}
	c.phase, c.since, c.seq = "active", time.Now(), 1
	startAudio(c)
	render()
}

func toggleMute() {
	if cur != nil {
		cur.muted = !cur.muted
		renderCall()
	}
}

func toggleCamera() {
	c := cur
	if c == nil || c.phase != "active" {
		return
	}
	c.video = !c.video
	signal(c.peer, call.Signal{ID: c.id, Op: call.OpMedia, Video: c.video})
	if c.video {
		startCamera(c)
	} else {
		stopCamera(c)
	}
	renderCall()
}

func keep(f js.Func) js.Func {
	callFuncs = append(callFuncs, f)
	return f
}

func releaseFuncs() {
	for _, f := range callFuncs {
		f.Release()
	}
	callFuncs = nil
}

// startAudio opens the AudioContext for playback at once (so we hear the other side even
// without a microphone), then asks for the microphone (and camera, for video calls).
func newAudioContext() js.Value {
	ac := js.Global().Get("AudioContext")
	if !ac.Truthy() {
		ac = js.Global().Get("webkitAudioContext")
	}
	if !ac.Truthy() {
		return js.Undefined()
	}
	ctx := ac.New()
	ctx.Call("resume")
	return ctx
}

func startAudio(c *callState) {
	if !c.ctx.Truthy() {
		c.ctx = newAudioContext() // the callee: accept() runs inside the Answer click
	}
	if !c.ctx.Truthy() {
		c.note = "This window cannot play audio."
		return
	}
	c.ctx.Call("resume")
	rate := c.ctx.Get("sampleRate").Float()
	c.enc = resampler{step: rate / call.AudioRate}
	c.node = c.ctx.Call("createScriptProcessor", 1024, 1, 1)
	outStep := call.AudioRate / rate
	var phase float64
	var a, b float32
	buf := make([]byte, 4096)
	c.node.Set("onaudioprocess", keep(js.FuncOf(func(_ js.Value, args []js.Value) any {
		ev := args[0]
		if cur != c {
			return nil
		}
		in := ev.Get("inputBuffer").Call("getChannelData", 0)
		n := in.Get("length").Int()
		if len(buf) < n*4 {
			buf = make([]byte, n*4)
		}
		if c.stream.Truthy() {
			u8 := js.Global().Get("Uint8Array").New(in.Get("buffer"), in.Get("byteOffset"), n*4)
			js.CopyBytesToGo(buf, u8)
			for i := 0; i < n; i++ {
				v := math.Float32frombits(binary.LittleEndian.Uint32(buf[i*4:]))
				if c.muted {
					v = 0
				}
				c.encode(v)
			}
		}
		out := ev.Get("outputBuffer").Call("getChannelData", 0)
		for i := 0; i < n; i++ {
			phase += outStep
			for phase >= 1 {
				phase--
				a, b = b, c.pop()
			}
			binary.LittleEndian.PutUint32(buf[i*4:], math.Float32bits(a+(b-a)*float32(phase)))
		}
		js.CopyBytesToJS(js.Global().Get("Uint8Array").New(out.Get("buffer"), out.Get("byteOffset"), n*4), buf[:n*4])
		return nil
	})))
	c.node.Call("connect", c.ctx.Get("destination"))
	if !mediaOK() {
		c.note = "No microphone access in this window: you can listen only."
		return
	}
	constraints := map[string]any{
		"audio": map[string]any{"echoCancellation": true, "noiseSuppression": true, "autoGainControl": true},
		"video": false,
	}
	if c.video {
		constraints["video"] = map[string]any{"width": 320, "height": 240, "frameRate": 12}
	}
	ok := keep(js.FuncOf(func(_ js.Value, args []js.Value) any {
		if cur != c {
			args[0].Call("getTracks").Call("forEach", js.FuncOf(func(_ js.Value, t []js.Value) any { t[0].Call("stop"); return nil }))
			return nil
		}
		c.stream = args[0]
		c.ctx.Call("createMediaStreamSource", c.stream).Call("connect", c.node)
		if c.video {
			startCamera(c)
		}
		renderCall()
		return nil
	}))
	fail := keep(js.FuncOf(func(_ js.Value, args []js.Value) any {
		if cur == c {
			c.note = "Microphone or camera refused: " + args[0].Get("message").String() + ". You can still listen."
			c.video = false
			renderCall()
		}
		return nil
	}))
	js.Global().Get("navigator").Get("mediaDevices").Call("getUserMedia", js.ValueOf(constraints)).Call("then", ok, fail)
}

func (c *callState) encode(v float32) {
	if s, ok := c.enc.feed(v); ok {
		c.enc.frame = append(c.enc.frame, call.Linear16ToULaw(int16(max(-1, min(1, s))*32767)))
		if len(c.enc.frame) == call.AudioFrame {
			p := call.AudioPacket(c.audioIndex, c.enc.frame)
			c.audioIndex += call.AudioFrame
			c.enc.frame = c.enc.frame[:0]
			c.sendMedia(p)
		}
	}
}

func (c *callState) sendMedia(p []byte) {
	c.seq++
	udp.Call("dgram", base64.StdEncoding.EncodeToString(call.Datagram(c.peer, c.send.Seal(c.seq, p))))
}

// pop is the next 16 kHz sample to play, after a 60 ms jitter buffer.
func (c *callState) pop() float32 {
	if !c.playing {
		if len(c.play) < 960 {
			return 0
		}
		c.playing = true
	}
	if len(c.play) == 0 {
		c.playing = false
		return 0
	}
	v := c.play[0]
	c.play = c.play[1:]
	return v
}

func onDatagram(b []byte) {
	c := cur
	from, payload, ok := call.ParseDatagram(b)
	if c == nil || !ok || from != c.peer || c.phase != "active" {
		return
	}
	_, plain, err := c.recv.Open(payload)
	if err != nil || len(plain) < 2 {
		return
	}
	switch plain[0] {
	case call.KindAudio:
		if len(plain) < 6 {
			return
		}
		idx := binary.BigEndian.Uint32(plain[1:5])
		if c.haveNext {
			ahead := idx - c.nextIndex
			if ahead >= 1<<31 {
				return // late
			}
			if ahead > 0 && ahead <= 3*call.AudioFrame {
				for i := uint32(0); i < ahead; i++ {
					c.play = append(c.play, 0)
				}
			}
		}
		for _, u := range plain[5:] {
			c.play = append(c.play, float32(call.ULawToLinear16(u))/32768)
		}
		c.nextIndex, c.haveNext = idx+uint32(len(plain)-5), true
		if len(c.play) > 8000 {
			c.play = c.play[len(c.play)-960:]
		}
	case call.KindVideo:
		if jpeg := c.asm.push(plain); jpeg != nil {
			showFrame(jpeg)
		}
	}
}

func showFrame(jpeg []byte) {
	u8 := js.Global().Get("Uint8Array").New(len(jpeg))
	js.CopyBytesToJS(u8, jpeg)
	blob := js.Global().Get("Blob").New([]any{u8}, map[string]any{"type": "image/jpeg"})
	var done js.Func
	done = js.FuncOf(func(_ js.Value, args []js.Value) any {
		bmp := args[0]
		remoteImg.Set("width", bmp.Get("width"))
		remoteImg.Set("height", bmp.Get("height"))
		remoteImg.Call("getContext", "2d").Call("drawImage", bmp, 0, 0)
		bmp.Call("close")
		done.Release()
		return nil
	})
	js.Global().Call("createImageBitmap", blob).Call("then", done)
}

func startCamera(c *callState) {
	if c.stopVideo != nil {
		return
	}
	if !c.stream.Truthy() || c.stream.Call("getVideoTracks").Get("length").Int() == 0 {
		// The call started as voice: ask for the camera now.
		ok := keep(js.FuncOf(func(_ js.Value, args []js.Value) any {
			if cur != c || !c.video {
				args[0].Call("getTracks").Call("forEach", js.FuncOf(func(_ js.Value, t []js.Value) any { t[0].Call("stop"); return nil }))
				return nil
			}
			track := args[0].Call("getVideoTracks").Index(0)
			if c.stream.Truthy() {
				c.stream.Call("addTrack", track)
			} else {
				c.stream = args[0]
			}
			startCamera(c)
			return nil
		}))
		fail := keep(js.FuncOf(func(_ js.Value, args []js.Value) any {
			c.video = false
			c.note = "Camera refused: " + args[0].Get("message").String()
			signal(c.peer, call.Signal{ID: c.id, Op: call.OpMedia, Video: false})
			renderCall()
			return nil
		}))
		v := map[string]any{"video": map[string]any{"width": 320, "height": 240, "frameRate": 12}}
		js.Global().Get("navigator").Get("mediaDevices").Call("getUserMedia", js.ValueOf(v)).Call("then", ok, fail)
		return
	}
	localVid.Set("srcObject", c.stream)
	c.canvas = doc.Call("createElement", "canvas")
	c.canvas.Set("width", 320)
	c.canvas.Set("height", 240)
	g := c.canvas.Call("getContext", "2d")
	stop := make(chan struct{})
	c.stopVideo = stop
	var frame uint32
	quality := 0.55
	busy := false
	onBuf := keep(js.FuncOf(func(_ js.Value, args []js.Value) any {
		busy = false
		if cur != c {
			return nil
		}
		ab := args[0]
		u8 := js.Global().Get("Uint8Array").New(ab)
		jpeg := make([]byte, u8.Get("length").Int())
		js.CopyBytesToGo(jpeg, u8)
		if len(jpeg) > call.VideoFragment*20 && quality > 0.25 {
			quality -= 0.05
		} else if len(jpeg) < call.VideoFragment*10 && quality < 0.7 {
			quality += 0.01
		}
		frame++
		for _, p := range call.VideoPackets(frame, 320, 240, jpeg) {
			c.sendMedia(p)
		}
		return nil
	}))
	onBlob := keep(js.FuncOf(func(_ js.Value, args []js.Value) any {
		if args[0].IsNull() {
			busy = false
			return nil
		}
		args[0].Call("arrayBuffer").Call("then", onBuf)
		return nil
	}))
	go func() {
		t := time.NewTicker(time.Second / 12)
		defer t.Stop()
		for {
			select {
			case <-stop:
				return
			case <-t.C:
				if busy || localVid.Get("readyState").Int() < 2 {
					continue
				}
				busy = true
				g.Call("drawImage", localVid, 0, 0, 320, 240)
				c.canvas.Call("toBlob", onBlob, "image/jpeg", quality)
			}
		}
	}()
}

func stopCamera(c *callState) {
	if c.stopVideo != nil {
		close(c.stopVideo)
		c.stopVideo = nil
	}
	if c.stream.Truthy() {
		tracks := c.stream.Call("getVideoTracks")
		for i := 0; i < tracks.Get("length").Int(); i++ {
			t := tracks.Index(i)
			t.Call("stop")
			c.stream.Call("removeTrack", t)
		}
	}
	localVid.Set("srcObject", js.Null())
}

func stopMedia(c *callState) {
	stopCamera(c)
	if c.stream.Truthy() {
		tracks := c.stream.Call("getTracks")
		for i := 0; i < tracks.Get("length").Int(); i++ {
			tracks.Index(i).Call("stop")
		}
	}
	if c.node.Truthy() {
		c.node.Set("onaudioprocess", js.Null())
		c.node.Call("disconnect")
	}
	if c.ctx.Truthy() {
		c.ctx.Call("close")
	}
	// The callbacks stay: a promise may still resolve; they check cur and do nothing.
	remoteImg.Set("width", 0)
}

// resampler turns device-rate samples into 16 kHz by averaging (a box low-pass).
type resampler struct {
	step, acc float64
	sum       float32
	n         int
	frame     []byte
}

func (r *resampler) feed(v float32) (float32, bool) {
	r.sum += v
	r.n++
	r.acc++
	if r.acc < r.step {
		return 0, false
	}
	r.acc -= r.step
	out := r.sum / float32(r.n)
	r.sum, r.n = 0, 0
	return out, true
}

// assembler collects the fragments of the newest video frame.
type assembler struct {
	frame uint32
	parts [][]byte
	shown uint32
	any   bool
}

func (a *assembler) push(p []byte) []byte {
	if len(p) < 12 {
		return nil
	}
	frame := binary.BigEndian.Uint32(p[1:5])
	i, n := int(p[5]), int(p[6])
	if n == 0 || n > call.MaxFragments || i >= n || (a.any && frame-a.shown-1 >= 1<<30) {
		return nil
	}
	if frame != a.frame || len(a.parts) != n {
		a.frame, a.parts = frame, make([][]byte, n)
	}
	a.parts[i] = append([]byte(nil), p[11:]...)
	for _, part := range a.parts {
		if part == nil {
			return nil
		}
	}
	var out []byte
	for _, part := range a.parts {
		out = append(out, part...)
	}
	a.shown, a.any, a.parts = frame, true, nil
	return out
}

var _ = chat.ChatID{}
