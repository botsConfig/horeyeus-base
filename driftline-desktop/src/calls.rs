//! Voice and video calls for the desktop app: the call state machine (signals
//! through chat::Client) and the media devices (cpal audio, nokhwa camera).
//! Protocol: goweb/udpchat/design/CALLS.md.

use crate::call::{self, Media, Signal, VideoAssembler};
use crate::chat::Client;
use crate::net::DatagramTx;
use cpal::traits::{DeviceTrait, HostTrait, StreamTrait};
use eframe::egui;
use std::collections::VecDeque;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

pub const RING_TIMEOUT: Duration = Duration::from_secs(45);
const VIDEO_W: u32 = 320;
const VIDEO_H: u32 = 240;
const VIDEO_FPS: u64 = 12;

#[derive(Clone, Debug, PartialEq)]
pub enum Phase {
    /// We invited `peer`.
    Outgoing,
    /// `peer` invited us.
    Incoming,
    Active,
}

pub struct Call {
    pub peer: String,
    pub id: String,
    pub phase: Phase,
    /// Video was asked for in the invite / we send video now.
    pub video: bool,
    pub peer_video: bool,
    pub since: Instant,
    pub muted: bool,
    my_key: Vec<u8>,
    peer_key: Option<Vec<u8>>,
    io: Option<CallIo>,
}

/// Images for the UI, filled by media threads.
#[derive(Default)]
pub struct Frames {
    pub remote: Option<(u32, egui::ColorImage)>, // (serial, image)
    pub local: Option<(u32, egui::ColorImage)>,
    /// Why the camera could not be used, if it failed.
    pub camera_error: Option<String>,
}

pub struct Calls {
    pub call: Option<Call>,
    pub frames: Arc<Mutex<Frames>>,
    /// A short message for the UI (device errors, declined...).
    pub notice: String,
    serial: u32,
    asm: VideoAssembler,
    ring: Option<Ringer>,
}

fn now() -> i64 {
    chrono::Utc::now().timestamp()
}

impl Calls {
    pub fn new() -> Self {
        Calls { call: None, frames: Arc::default(), notice: String::new(), serial: 0, asm: VideoAssembler::default(), ring: None }
    }

    fn signal(&self, c: &mut Client, to: &str, s: Signal) {
        let Some(peer) = c.peer_key(to) else { return };
        if let Ok(b) = call::seal_signal(c.identity(), &peer, &c.name.clone(), to, s) {
            c.send_signal(to, b);
        }
    }

    pub fn start(&mut self, c: &mut Client, peer: &str, video: bool) {
        if self.call.is_some() || !c.can_call() || c.peer_key(peer).is_none() {
            return;
        }
        let id = call::new_id();
        let key = call::new_key();
        let s = Signal { id: id.clone(), op: "invite".into(), video, key: Some(key.clone()), ts: now(), ..Default::default() };
        self.signal(c, peer, s);
        self.notice.clear();
        self.call = Some(Call {
            peer: peer.into(),
            id,
            phase: Phase::Outgoing,
            video,
            peer_video: false,
            since: Instant::now(),
            muted: false,
            my_key: key,
            peer_key: None,
            io: None,
        });
    }

    pub fn accept(&mut self, c: &mut Client, video: bool, ctx: &egui::Context, tx: &DatagramTx) {
        let Some(call) = self.call.as_mut().filter(|k| k.phase == Phase::Incoming) else { return };
        call.video = video;
        let s = Signal { id: call.id.clone(), op: "accept".into(), video, key: Some(call.my_key.clone()), ts: now(), ..Default::default() };
        let peer = call.peer.clone();
        self.signal(c, &peer, s);
        self.activate(ctx, tx);
    }

    pub fn hangup(&mut self, c: &mut Client, why: &str) {
        let Some(call) = self.call.take() else { return };
        let op = if call.phase == Phase::Incoming { "decline" } else { "hangup" };
        self.signal(c, &call.peer, Signal { id: call.id.clone(), op: op.into(), ts: now(), ..Default::default() });
        self.ended(c, call, why);
    }

    pub fn toggle_mute(&mut self) {
        if let Some(call) = &mut self.call {
            call.muted = !call.muted;
            if let Some(io) = &call.io {
                io.muted.store(call.muted, Ordering::Relaxed);
            }
        }
    }

    pub fn toggle_video(&mut self, c: &mut Client, ctx: &egui::Context, tx: &DatagramTx) {
        let Some(call) = self.call.as_mut().filter(|k| k.phase == Phase::Active) else { return };
        call.video = !call.video;
        let s = Signal { id: call.id.clone(), op: "media".into(), video: call.video, ts: now(), ..Default::default() };
        let (peer, on) = (call.peer.clone(), call.video);
        if let Some(io) = &mut call.io {
            if on {
                io.start_camera(ctx, tx, &mut self.notice);
            } else {
                io.stop_camera();
                self.frames.lock().unwrap().local = None;
            }
        }
        self.signal(c, &peer, s);
    }

    fn ended(&mut self, c: &mut Client, call: Call, why: &str) {
        let len = call.since.elapsed().as_secs();
        let text = match call.phase {
            Phase::Active => format!("Call ended ({}:{:02}){}", len / 60, len % 60, if why.is_empty() { String::new() } else { format!(": {why}") }),
            Phase::Outgoing => format!("Call not answered{}", if why.is_empty() { String::new() } else { format!(": {why}") }),
            Phase::Incoming => format!("Missed call from {}", call.peer),
        };
        c.note(&call.peer, text);
        drop(call); // stops the media threads and devices
        self.ring = None;
        *self.frames.lock().unwrap() = Frames::default();
        self.asm = VideoAssembler::default();
    }

    fn activate(&mut self, ctx: &egui::Context, tx: &DatagramTx) {
        self.ring = None;
        let frames = self.frames.clone();
        let Some(call) = &mut self.call else { return };
        let (Some(send), Some(recv)) =
            (Media::new(&call.id, &call.my_key), call.peer_key.as_deref().and_then(|k| Media::new(&call.id, k)))
        else {
            return;
        };
        call.phase = Phase::Active;
        call.since = Instant::now();
        let mut io = CallIo::new(call.peer.clone(), send, recv, frames);
        if let Err(e) = io.start_audio(tx) {
            self.notice = format!("Audio: {e}");
        }
        if call.video {
            io.start_camera(ctx, tx, &mut self.notice);
        }
        call.io = Some(io);
    }

    /// Handles signals and offline notices the chat client collected; call every frame.
    pub fn pump(&mut self, c: &mut Client, ctx: &egui::Context, tx: &DatagramTx) {
        for name in std::mem::take(&mut c.offline) {
            if self.call.as_ref().is_some_and(|k| k.peer == name) {
                let call = self.call.take().unwrap();
                self.ended(c, call, &format!("{name} is offline"));
            }
        }
        for (from, sealed) in std::mem::take(&mut c.signals) {
            let Some(peer) = c.peer_key(&from) else { continue }; // unknown or changed key: ignored
            let me = c.name.clone();
            let Ok(s) = call::open_signal(c.identity(), &peer, &from, &me, &sealed) else { continue };
            self.on_signal(c, &from, s, ctx, tx);
        }
        // Unanswered calls end by themselves.
        if let Some(k) = &self.call {
            if k.phase != Phase::Active && k.since.elapsed() > RING_TIMEOUT {
                self.hangup(c, "no answer");
            }
        }
        if let Some(k) = &self.call {
            if k.phase != Phase::Active {
                ctx.request_repaint_after(Duration::from_secs(1));
            }
        }
    }

    fn on_signal(&mut self, c: &mut Client, from: &str, s: Signal, ctx: &egui::Context, tx: &DatagramTx) {
        let same = self.call.as_ref().is_some_and(|k| k.peer == from && k.id == s.id);
        match s.op.as_str() {
            "invite" => {
                if s.key.is_none() || call::tag(&s.id).is_none() {
                    return;
                }
                if self.call.is_some() && !same {
                    self.signal(c, from, Signal { id: s.id, op: "busy".into(), ts: now(), ..Default::default() });
                    c.note(from, format!("Missed call from {from} (you were in another call)"));
                    return;
                }
                if same {
                    return; // repeated invite
                }
                self.signal(c, from, Signal { id: s.id.clone(), op: "ringing".into(), ts: now(), ..Default::default() });
                self.call = Some(Call {
                    peer: from.into(),
                    id: s.id,
                    phase: Phase::Incoming,
                    video: s.video,
                    peer_video: s.video,
                    since: Instant::now(),
                    muted: false,
                    my_key: call::new_key(),
                    peer_key: s.key,
                    io: None,
                });
                self.ring = Ringer::start(true).ok();
                ctx.request_repaint();
            }
            "ringing" if same => {
                if self.ring.is_none() {
                    self.ring = Ringer::start(false).ok();
                }
            }
            "accept" if same && self.call.as_ref().is_some_and(|k| k.phase == Phase::Outgoing) => {
                let Some(key) = s.key else { return };
                if let Some(k) = &mut self.call {
                    k.peer_key = Some(key);
                    k.peer_video = s.video;
                }
                self.activate(ctx, tx);
            }
            "decline" | "busy" | "hangup" if same => {
                let call = self.call.take().unwrap();
                let why = match s.op.as_str() {
                    "decline" => format!("{from} declined"),
                    "busy" => format!("{from} is in another call"),
                    _ => String::new(),
                };
                self.ended(c, call, &why);
            }
            "media" if same => {
                if let Some(k) = &mut self.call {
                    k.peer_video = s.video;
                    if !s.video {
                        self.frames.lock().unwrap().remote = None;
                    }
                }
            }
            _ => {}
        }
    }

    /// A datagram from the server: media of the current call.
    pub fn datagram(&mut self, b: &[u8], ctx: &egui::Context) {
        let Some((from, payload)) = call::parse_datagram(b) else { return };
        let Some(k) = self.call.as_mut().filter(|k| k.peer == from && k.phase == Phase::Active) else { return };
        let Some(io) = &k.io else { return };
        let Some((_, plain)) = io.recv.open(payload) else { return };
        match plain.first() {
            Some(&call::KIND_AUDIO) if plain.len() > 5 => {
                let index = u32::from_be_bytes(plain[1..5].try_into().unwrap());
                io.playback.push(index, &plain[5..]);
            }
            Some(&call::KIND_VIDEO) => {
                if let Some((_, _, jpeg)) = self.asm.push(&plain) {
                    if let Ok(img) = image::load_from_memory_with_format(&jpeg, image::ImageFormat::Jpeg) {
                        let rgb = img.to_rgb8();
                        let ci = egui::ColorImage::from_rgb([rgb.width() as usize, rgb.height() as usize], rgb.as_raw());
                        self.serial = self.serial.wrapping_add(1);
                        self.frames.lock().unwrap().remote = Some((self.serial, ci));
                        ctx.request_repaint();
                    }
                }
            }
            _ => {}
        }
    }
}

/// The running media of an active call; dropping it stops everything.
struct CallIo {
    peer: String,
    send: Arc<Media>,
    recv: Media,
    seq: Arc<AtomicU64>,
    muted: Arc<AtomicBool>,
    playback: Arc<Playback>,
    frames: Arc<Mutex<Frames>>,
    input: Option<cpal::Stream>,
    output: Option<cpal::Stream>,
    camera: Option<(Arc<AtomicBool>, std::thread::JoinHandle<()>)>,
}

impl Drop for CallIo {
    fn drop(&mut self) {
        self.stop_camera();
    }
}

impl CallIo {
    fn new(peer: String, send: Media, recv: Media, frames: Arc<Mutex<Frames>>) -> Self {
        CallIo {
            peer,
            send: Arc::new(send),
            recv,
            seq: Arc::new(AtomicU64::new(1)),
            muted: Arc::default(),
            playback: Arc::new(Playback::default()),
            frames,
            input: None,
            output: None,
            camera: None,
        }
    }

    fn start_audio(&mut self, tx: &DatagramTx) -> Result<(), String> {
        let host = cpal::default_host();
        // Speaker first: hearing the other side matters even without a microphone.
        let out = host.default_output_device().ok_or("no speaker")?;
        self.output = Some(output_stream(&out, self.playback.clone())?);
        let dev = host.default_input_device().ok_or("no microphone")?;
        let cfg = dev.default_input_config().map_err(|e| e.to_string())?;
        let (rate, channels) = (cfg.sample_rate().0, cfg.channels() as usize);
        let mut enc = Encoder::new(rate, self.peer.clone(), self.send.clone(), self.seq.clone(), self.muted.clone(), tx.clone());
        let err = |e| eprintln!("microphone: {e}");
        let stream = match cfg.sample_format() {
            cpal::SampleFormat::F32 => dev.build_input_stream(&cfg.into(), move |d: &[f32], _: &_| enc.feed(d, channels, |s| s), err, None),
            cpal::SampleFormat::I16 => dev.build_input_stream(&cfg.into(), move |d: &[i16], _: &_| enc.feed(d, channels, |s| s as f32 / 32768.0), err, None),
            cpal::SampleFormat::U16 => dev.build_input_stream(&cfg.into(), move |d: &[u16], _: &_| enc.feed(d, channels, |s| (s as f32 - 32768.0) / 32768.0), err, None),
            f => return Err(format!("microphone format {f:?} not supported")),
        }
        .map_err(|e| e.to_string())?;
        stream.play().map_err(|e| e.to_string())?;
        self.input = Some(stream);
        Ok(())
    }

    fn start_camera(&mut self, ctx: &egui::Context, tx: &DatagramTx, _notice: &mut String) {
        if self.camera.is_some() {
            return;
        }
        let run = Arc::new(AtomicBool::new(true));
        let (r, ctx, tx) = (run.clone(), ctx.clone(), tx.clone());
        let (peer, send, seq, frames) = (self.peer.clone(), self.send.clone(), self.seq.clone(), self.frames.clone());
        frames.lock().unwrap().camera_error = None;
        let h = std::thread::spawn(move || {
            if let Err(e) = camera_loop(&r, &ctx, &tx, &peer, &send, &seq, &frames) {
                frames.lock().unwrap().camera_error = Some(e);
                ctx.request_repaint();
            }
        });
        self.camera = Some((run, h));
    }

    fn stop_camera(&mut self) {
        if let Some((run, h)) = self.camera.take() {
            run.store(false, Ordering::Relaxed);
            let _ = h.join();
        }
    }
}

fn camera_loop(
    run: &AtomicBool,
    ctx: &egui::Context,
    tx: &DatagramTx,
    peer: &str,
    send: &Media,
    seq: &AtomicU64,
    frames: &Mutex<Frames>,
) -> Result<(), String> {
    use nokhwa::pixel_format::RgbFormat;
    use nokhwa::utils::{CameraFormat, CameraIndex, FrameFormat, RequestedFormat, RequestedFormatType, Resolution};
    let want = RequestedFormat::new::<RgbFormat>(RequestedFormatType::Closest(CameraFormat::new(
        Resolution::new(640, 480),
        FrameFormat::MJPEG,
        15,
    )));
    let mut cam = nokhwa::Camera::new(CameraIndex::Index(0), want).map_err(|e| e.to_string())?;
    cam.open_stream().map_err(|e| e.to_string())?;
    let mut frame_no: u32 = 0;
    let mut serial = 0u32;
    let period = Duration::from_millis(1000 / VIDEO_FPS);
    let mut quality = 55u8;
    while run.load(Ordering::Relaxed) {
        let t = Instant::now();
        let buf = cam.frame().map_err(|e| e.to_string())?;
        let decoded = buf.decode_image::<RgbFormat>().map_err(|e| e.to_string())?;
        let (w, h) = (decoded.width(), decoded.height());
        let Some(rgb) = image::RgbImage::from_raw(w, h, decoded.into_raw()) else { continue };
        let small = image::imageops::resize(&rgb, VIDEO_W, VIDEO_H, image::imageops::FilterType::Triangle);
        let mut jpeg = Vec::new();
        image::codecs::jpeg::JpegEncoder::new_with_quality(&mut jpeg, quality)
            .encode_image(&small)
            .map_err(|e| e.to_string())?;
        // Keep a frame within the fragment limit and the server's bandwidth share.
        if jpeg.len() > call::VIDEO_FRAGMENT * 20 && quality > 25 {
            quality -= 5;
        } else if jpeg.len() < call::VIDEO_FRAGMENT * 10 && quality < 70 {
            quality += 1;
        }
        frame_no = frame_no.wrapping_add(1);
        for p in call::video_packets(frame_no, VIDEO_W as u16, VIDEO_H as u16, &jpeg) {
            let n = seq.fetch_add(1, Ordering::Relaxed);
            tx.send(call::datagram(peer, &send.seal(n, &p)));
        }
        serial = serial.wrapping_add(1);
        let ci = egui::ColorImage::from_rgb([small.width() as usize, small.height() as usize], small.as_raw());
        frames.lock().unwrap().local = Some((serial, ci));
        ctx.request_repaint();
        if let Some(rest) = period.checked_sub(t.elapsed()) {
            std::thread::sleep(rest);
        }
    }
    Ok(())
}

/// Microphone → 16 kHz mono mu-law packets.
struct Encoder {
    step: f64, // input samples per output sample
    acc: f64,
    sum: f32,
    n: u32,
    frame: Vec<u8>,
    index: u32,
    peer: String,
    send: Arc<Media>,
    seq: Arc<AtomicU64>,
    muted: Arc<AtomicBool>,
    tx: DatagramTx,
}

impl Encoder {
    fn new(rate: u32, peer: String, send: Arc<Media>, seq: Arc<AtomicU64>, muted: Arc<AtomicBool>, tx: DatagramTx) -> Self {
        Encoder {
            step: rate as f64 / call::AUDIO_RATE as f64,
            acc: 0.0,
            sum: 0.0,
            n: 0,
            frame: Vec::with_capacity(call::AUDIO_FRAME),
            index: 0,
            peer,
            send,
            seq,
            muted,
            tx,
        }
    }

    fn feed<T: Copy>(&mut self, data: &[T], channels: usize, conv: impl Fn(T) -> f32) {
        let muted = self.muted.load(Ordering::Relaxed);
        for f in data.chunks(channels.max(1)) {
            let mono = f.iter().map(|&s| conv(s)).sum::<f32>() / f.len() as f32;
            // Box filter: average the input samples that make one output sample.
            self.sum += mono;
            self.n += 1;
            self.acc += 1.0;
            if self.acc >= self.step {
                self.acc -= self.step;
                let v = if muted { 0.0 } else { self.sum / self.n as f32 };
                self.sum = 0.0;
                self.n = 0;
                self.frame.push(call::linear_to_ulaw((v.clamp(-1.0, 1.0) * 32767.0) as i16));
                if self.frame.len() == call::AUDIO_FRAME {
                    let p = call::audio_packet(self.index, &self.frame);
                    self.index = self.index.wrapping_add(call::AUDIO_FRAME as u32);
                    self.frame.clear();
                    let n = self.seq.fetch_add(1, Ordering::Relaxed);
                    self.tx.send(call::datagram(&self.peer, &self.send.seal(n, &p)));
                }
            }
        }
    }
}

/// Received audio at 16 kHz with a small jitter buffer.
#[derive(Default)]
struct Playback {
    inner: Mutex<PlayState>,
}

#[derive(Default)]
struct PlayState {
    buf: VecDeque<f32>,
    next: Option<u32>, // index of the sample after the last one queued
    playing: bool,
}

const JITTER_START: usize = 960; // 60 ms before playing starts
const JITTER_MAX: usize = 8000; // more than 0.5 s queued: catch up

impl Playback {
    fn push(&self, index: u32, ulaw: &[u8]) {
        let mut st = self.inner.lock().unwrap();
        if let Some(next) = st.next {
            let ahead = index.wrapping_sub(next);
            if ahead >= 1 << 31 {
                return; // late or repeated
            }
            if ahead > 0 && (ahead as usize) <= 3 * call::AUDIO_FRAME {
                let fill = st.buf.back().copied().unwrap_or(0.0) * 0.5;
                st.buf.extend(std::iter::repeat(fill).take(ahead as usize)); // lost packets: soft fill
            }
        }
        st.buf.extend(ulaw.iter().map(|&u| call::ulaw_to_linear(u) as f32 / 32768.0));
        st.next = Some(index.wrapping_add(ulaw.len() as u32));
        if st.buf.len() > JITTER_MAX {
            let drop = st.buf.len() - JITTER_START;
            st.buf.drain(..drop);
        }
    }

    /// Next sample at 16 kHz, silence while buffering.
    fn pop(&self, st: &mut PlayState) -> f32 {
        if !st.playing {
            if st.buf.len() < JITTER_START {
                return 0.0;
            }
            st.playing = true;
        }
        match st.buf.pop_front() {
            Some(v) => v,
            None => {
                st.playing = false;
                0.0
            }
        }
    }
}

fn output_stream(dev: &cpal::Device, pb: Arc<Playback>) -> Result<cpal::Stream, String> {
    let cfg = dev.default_output_config().map_err(|e| e.to_string())?;
    let (rate, channels) = (cfg.sample_rate().0 as f64, cfg.channels() as usize);
    let step = call::AUDIO_RATE as f64 / rate;
    let mut phase = 0.0f64;
    let (mut a, mut b) = (0.0f32, 0.0f32);
    let mut next = move |pb: &Playback| {
        let mut st = pb.inner.lock().unwrap();
        phase += step;
        while phase >= 1.0 {
            phase -= 1.0;
            a = b;
            b = pb.pop(&mut st);
        }
        a + (b - a) * phase as f32
    };
    let err = |e| eprintln!("speaker: {e}");
    let stream = match cfg.sample_format() {
        cpal::SampleFormat::F32 => dev.build_output_stream(
            &cfg.into(),
            move |d: &mut [f32], _: &_| {
                for f in d.chunks_mut(channels) {
                    let v = next(&pb);
                    f.fill(v);
                }
            },
            err,
            None,
        ),
        cpal::SampleFormat::I16 => dev.build_output_stream(
            &cfg.into(),
            move |d: &mut [i16], _: &_| {
                for f in d.chunks_mut(channels) {
                    let v = (next(&pb).clamp(-1.0, 1.0) * 32767.0) as i16;
                    f.fill(v);
                }
            },
            err,
            None,
        ),
        f => return Err(format!("speaker format {f:?} not supported")),
    }
    .map_err(|e| e.to_string())?;
    stream.play().map_err(|e| e.to_string())?;
    Ok(stream)
}

/// Ring tone while a call is ringing (incoming: louder double ring; outgoing: soft tone).
struct Ringer {
    _stream: cpal::Stream,
}

impl Ringer {
    fn start(incoming: bool) -> Result<Ringer, String> {
        let dev = cpal::default_host().default_output_device().ok_or("no speaker")?;
        let cfg = dev.default_output_config().map_err(|e| e.to_string())?;
        if cfg.sample_format() != cpal::SampleFormat::F32 {
            return Err("ring tone needs f32 output".into());
        }
        let (rate, channels) = (cfg.sample_rate().0 as f32, cfg.channels() as usize);
        let mut t = 0f32;
        let (gain, f1, f2) = if incoming { (0.18, 440.0, 480.0) } else { (0.06, 425.0, 425.0) };
        let stream = dev
            .build_output_stream(
                &cfg.into(),
                move |d: &mut [f32], _: &_| {
                    for f in d.chunks_mut(channels) {
                        let cycle = t % 3.0; // 1 s on, 2 s off
                        let v = if cycle < 1.0 {
                            gain * 0.5 * ((t * f1 * std::f32::consts::TAU).sin() + (t * f2 * std::f32::consts::TAU).sin())
                        } else {
                            0.0
                        };
                        f.fill(v);
                        t += 1.0 / rate;
                    }
                },
                |e| eprintln!("ring: {e}"),
                None,
            )
            .map_err(|e| e.to_string())?;
        stream.play().map_err(|e| e.to_string())?;
        Ok(Ringer { _stream: stream })
    }
}
