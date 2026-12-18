//! Driftline desktop: a native goudp:// chat client.
//!
//!   driftline [goudp://host:port/<fingerprint>[#dm=<name>]]

#![cfg_attr(windows, windows_subsystem = "windows")]

use driftline::calls::{Calls, Phase};
use driftline::{chat, meshnode, net, store, update, wire};

use chat::{ChatId, Client};
use eframe::egui::{self, Color32, CornerRadius, FontId, Key, RichText, Stroke, Vec2};
use std::path::PathBuf;
use std::sync::mpsc;
use std::time::{Duration, Instant};
use wire::Target;

// Palette: goweb/udpchat/design/style.css
const BG: Color32 = Color32::from_rgb(0x16, 0x0f, 0x26);
const PANEL: Color32 = Color32::from_rgb(0x25, 0x17, 0x3d);
const PANEL2: Color32 = Color32::from_rgb(0x30, 0x1f, 0x4e);
const LINE: Color32 = Color32::from_rgb(0x5e, 0x45, 0x7d);
const TEXT: Color32 = Color32::from_rgb(0xff, 0xfa, 0xff);
const MUTED: Color32 = Color32::from_rgb(0xd6, 0xca, 0xe7);
const ACCENT: Color32 = Color32::from_rgb(0xf2, 0xe7, 0x5a);
const ACCENT_INK: Color32 = Color32::from_rgb(0x1f, 0x14, 0x38);
const MINE: Color32 = Color32::from_rgb(0x4b, 0x28, 0x79);
const THEIRS: Color32 = Color32::from_rgb(0x2b, 0x1c, 0x44);
const OK: Color32 = Color32::from_rgb(0x5e, 0xf2, 0xc2);
const WARN: Color32 = Color32::from_rgb(0xff, 0xd2, 0x4c);
const BAD: Color32 = Color32::from_rgb(0xff, 0x6b, 0x8b);
const ALERT_BG: Color32 = Color32::from_rgb(0x3b, 0x2f, 0x10);
const ALERT_TEXT: Color32 = Color32::from_rgb(0xff, 0xe6, 0xa6);

fn main() -> eframe::Result<()> {
    let arg = std::env::args().nth(1);
    if arg.as_deref() == Some("--version") {
        println!("driftline {}", update::VERSION);
        return Ok(());
    }
    let opts = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_title("Driftline")
            .with_app_id("com.horeyeus.driftline")
            .with_inner_size([1040.0, 700.0])
            .with_min_inner_size([420.0, 360.0]),
        ..Default::default()
    };
    eframe::run_native(
        "Driftline",
        opts,
        Box::new(move |cc| {
            style(&cc.egui_ctx);
            let mut app = App::new(cc.egui_ctx.clone());
            match arg.as_deref() {
                Some("--mesh") => app.try_mesh(),
                Some(a) => {
                    app.url_input = a.to_string();
                    app.try_connect();
                }
                None => {}
            }
            Ok(Box::new(app))
        }),
    )
}

fn style(ctx: &egui::Context) {
    let mut v = egui::Visuals::dark();
    v.panel_fill = BG;
    v.window_fill = PANEL;
    v.extreme_bg_color = PANEL2;
    v.faint_bg_color = PANEL;
    v.override_text_color = Some(TEXT);
    v.selection.bg_fill = ACCENT.linear_multiply(0.45);
    v.selection.stroke = Stroke::new(1.0_f32, ACCENT);
    v.hyperlink_color = ACCENT;
    for w in [&mut v.widgets.inactive, &mut v.widgets.hovered, &mut v.widgets.active, &mut v.widgets.open] {
        w.bg_fill = PANEL2;
        w.weak_bg_fill = PANEL2;
        w.bg_stroke = Stroke::new(1.0_f32, LINE);
        w.corner_radius = CornerRadius::same(10);
        w.fg_stroke = Stroke::new(1.0_f32, TEXT);
    }
    v.widgets.hovered.bg_stroke = Stroke::new(1.0_f32, ACCENT);
    v.widgets.noninteractive.bg_stroke = Stroke::new(1.0_f32, LINE);
    v.widgets.noninteractive.fg_stroke = Stroke::new(1.0_f32, TEXT);
    ctx.set_visuals(v);
    ctx.style_mut(|s| {
        s.spacing.item_spacing = Vec2::new(8.0, 6.0);
        s.spacing.button_padding = Vec2::new(14.0, 8.0);
        s.text_styles.insert(egui::TextStyle::Body, FontId::proportional(14.0));
        s.text_styles.insert(egui::TextStyle::Button, FontId::proportional(14.0));
        s.text_styles.insert(egui::TextStyle::Small, FontId::proportional(13.0));
    });
}

enum Link {
    Connecting,
    Connected { via_relay: bool },
    Disconnected { reason: String, retry_at: Instant },
}

struct Session {
    target: Target,
    client: Client,
    net: net::Net,
    rx: mpsc::Receiver<net::Event>,
    link: Link,
    fatal: Option<String>,
    dm: Option<String>, // #dm= link to open once logged in
    draft: String,
    name_input: String,
    gate_error: String,
    room_gate: Option<(String, String)>, // (input, error)
    send_error: String,
    narrow_show_chat: bool,
    focused_chat: Option<ChatId>, // the composer took focus for this chat
    calls: Calls,
    dgram: net::DatagramTx,
    remote_tex: Option<(u32, egui::TextureHandle)>,
    local_tex: Option<(u32, egui::TextureHandle)>,
    /// The local mesh node when running without a server.
    mesh: Option<meshnode::MeshNode>,
    contact_gate: Option<(String, String)>, // (link, display name)
    invite_open: bool,
    copied: Option<Instant>,
}

struct App {
    ctx: egui::Context,
    dir: PathBuf,
    url_input: String,
    url_error: String,
    session: Option<Session>,
    mesh_name: String,
    /// The launcher waits for this file to know a new version starts fine.
    health: Option<PathBuf>,
    /// A verified update the launcher can switch to on restart.
    staged: String,
    staged_seen: std::sync::Arc<std::sync::Mutex<String>>,
    staged_dismissed: String,
}

impl App {
    fn new(ctx: egui::Context) -> Self {
        let ctx_clone_placeholder = ctx.clone();
        App {
            ctx,
            dir: store::state_dir(),
            url_input: String::new(),
            url_error: String::new(),
            session: None,
            mesh_name: std::fs::read_to_string(store::state_dir().join("mesh-name")).unwrap_or_default().trim().to_string(),
            health: std::env::var_os("DRIFTLINE_HEALTH_FILE").map(PathBuf::from),
            staged: String::new(),
            staged_seen: watch_staged(ctx_clone_placeholder),
            staged_dismissed: String::new(),
        }
    }

    fn try_connect(&mut self) {
        match self.open(&self.url_input.clone()) {
            Ok(s) => {
                self.url_error.clear();
                self.session = Some(s);
            }
            Err(e) => self.url_error = e,
        }
    }

    /// No server: start the mesh node and connect to it like to a server.
    fn try_mesh(&mut self) {
        let name: String = self.mesh_name.trim().chars().filter(|c| !c.is_control()).take(40).collect();
        let _ = std::fs::create_dir_all(&self.dir);
        let _ = std::fs::write(self.dir.join("mesh-name"), &name);
        let ctx = self.ctx.clone();
        let node = match meshnode::start(&self.dir, &name, move || ctx.request_repaint()) {
            Ok(n) => n,
            Err(e) => return self.url_error = e,
        };
        match self.open_with(&node.url.clone(), false) {
            Ok(mut s) => {
                s.mesh = Some(node);
                self.url_error.clear();
                self.session = Some(s);
            }
            Err(e) => self.url_error = e,
        }
    }

    fn open(&self, url: &str) -> Result<Session, String> {
        self.open_with(url, true)
    }

    fn open_with(&self, url: &str, remember: bool) -> Result<Session, String> {
        let (target, dm) = wire::parse_url(url)?;
        let seed = store::identity(&self.dir, &target.fp)?;
        let mut client = Client::new(&seed)?;
        client.load(&store::load_data(&self.dir, &target.fp)?);
        if remember {
            store::remember(&self.dir, &target.url(), "");
        }
        // The mesh node is on this machine: the relay is for servers elsewhere.
        let relay = if remember { store::relay_addr(&self.dir) } else { None };
        let (tx, rx) = mpsc::channel();
        let ctx = self.ctx.clone();
        let net = net::start(target.clone(), relay, move |e| {
            let _ = tx.send(e);
            ctx.request_repaint();
        });
        Ok(Session {
            target,
            client,
            rx,
            link: Link::Connecting,
            fatal: None,
            dm,
            draft: String::new(),
            name_input: String::new(),
            gate_error: String::new(),
            room_gate: None,
            send_error: String::new(),
            narrow_show_chat: false,
            focused_chat: None,
            calls: Calls::new(),
            dgram: net.datagrams(),
            remote_tex: None,
            local_tex: None,
            mesh: None,
            contact_gate: None,
            invite_open: false,
            copied: None,
            net,
        })
    }
}

impl Session {
    /// Applies network events and flushes what the client queued.
    fn pump(&mut self, dir: &std::path::Path, ctx: &egui::Context) {
        while let Ok(e) = self.rx.try_recv() {
            match e {
                net::Event::Connected { via_relay } => {
                    self.link = Link::Connected { via_relay };
                    self.client.connect();
                }
                net::Event::Disconnected { reason, retry_in } => {
                    self.link = Link::Disconnected { reason: reason.clone(), retry_at: Instant::now() + retry_in };
                    self.client.disconnect(&reason);
                    self.calls.hangup(&mut self.client, "connection lost");
                }
                net::Event::Datagram(b) => self.calls.datagram(&b, ctx),
                net::Event::Msg(b) => {
                    let was_ready = self.client.ready;
                    self.client.handle(&b);
                    if !was_ready && self.client.ready {
                        store::remember(dir, &self.target.url(), &self.client.name.clone());
                    }
                }
                net::Event::Fatal(e) => self.fatal = Some(e),
            }
        }
        if self.client.ready {
            if let Some(name) = self.dm.take() {
                if name != self.client.name && chat::valid_name(&name) {
                    self.client.open(ChatId::dm(&name));
                    self.narrow_show_chat = true;
                }
            }
        }
        self.calls.pump(&mut self.client, ctx, &self.dgram);
        for m in self.client.out.drain(..) {
            self.net.send(m);
        }
        if let Some(b) = self.client.save.take() {
            if let Err(e) = store::save_data(dir, &self.target.fp, &b) {
                self.client.store_warning = format!("Could not save contact keys: {e}");
            }
        }
    }
}

impl eframe::App for App {
    fn update(&mut self, ctx: &egui::Context, _: &mut eframe::Frame) {
        if let Some(s) = &mut self.session {
            s.pump(&self.dir, ctx);
            if matches!(s.link, Link::Disconnected { .. }) {
                ctx.request_repaint_after(Duration::from_millis(500)); // countdown
            }
        }
        if let Some(h) = self.health.take() {
            let _ = std::fs::write(h, update::VERSION); // first frame drawn
        }
        let seen = self.staged_seen.lock().unwrap().clone();
        self.staged = if seen != self.staged_dismissed { seen } else { String::new() };
        if !self.staged.is_empty() {
            egui::TopBottomPanel::bottom("update")
                .frame(egui::Frame::new().fill(PANEL2).inner_margin(egui::Margin::symmetric(14, 6)).stroke(Stroke::new(1.0_f32, LINE)))
                .show(ctx, |ui| {
                    ui.horizontal(|ui| {
                        ui.label(RichText::new(format!("Driftline {} is ready.", self.staged)).small());
                        if ui.add(primary("Restart to update")).clicked() {
                            std::process::exit(update::EXIT_RESTART);
                        }
                        if ui.add(egui::Button::new(RichText::new("Later").small().color(MUTED)).frame(false)).clicked() {
                            self.staged_dismissed = self.staged.clone();
                        }
                    });
                });
        }
        let mut leave = false;
        match &mut self.session {
            None => self.connect_screen(ctx),
            Some(s) => leave = chat_screen(ctx, s),
        }
        if let Some(s) = &mut self.session {
            s.pump(&self.dir, ctx); // send what the UI queued this frame
        }
        if leave {
            self.session = None; // dropping Net closes the connection
        }
    }
}

/// Watches the launcher state for a verified update that is newer than this
/// app, and wakes the window when one appears. Only when started by the launcher.
fn watch_staged(ctx: egui::Context) -> std::sync::Arc<std::sync::Mutex<String>> {
    let seen = std::sync::Arc::new(std::sync::Mutex::new(String::new()));
    if std::env::var_os("DRIFTLINE_LAUNCHER").is_none() {
        return seen;
    }
    let out = seen.clone();
    let dir = store::state_dir();
    std::thread::spawn(move || loop {
        let st = update::load_state(&dir);
        let v = if update::newer(&st.staged, update::VERSION) { st.staged } else { String::new() };
        if *out.lock().unwrap() != v {
            *out.lock().unwrap() = v;
            ctx.request_repaint();
        }
        std::thread::sleep(Duration::from_secs(5));
    });
    seen
}

fn btn(text: &str) -> egui::Button<'static> {
    egui::Button::new(RichText::new(text.to_string()).color(TEXT)).min_size(Vec2::new(0.0, 36.0)).corner_radius(18)
}

fn primary(text: &str) -> egui::Button<'static> {
    egui::Button::new(RichText::new(text.to_string()).color(ACCENT_INK).strong())
        .fill(ACCENT)
        .stroke(Stroke::new(1.0_f32, ACCENT))
        .min_size(Vec2::new(0.0, 36.0))
        .corner_radius(18)
}

fn card(ui: &mut egui::Ui, add: impl FnOnce(&mut egui::Ui)) {
    egui::Frame::new()
        .fill(PANEL)
        .stroke(Stroke::new(1.0_f32, LINE))
        .corner_radius(14)
        .inner_margin(24)
        .show(ui, |ui| {
            ui.set_width(ui.available_width().min(460.0));
            add(ui)
        });
}

fn centered(ctx: &egui::Context, add: impl FnOnce(&mut egui::Ui)) {
    egui::CentralPanel::default().frame(egui::Frame::new().fill(BG)).show(ctx, |ui| {
        let w = ui.available_width().min(508.0);
        ui.add_space((ui.available_height() * 0.18).max(16.0));
        ui.horizontal(|ui| {
            ui.add_space(((ui.available_width() - w) / 2.0).max(0.0));
            ui.vertical(|ui| {
                ui.set_width(w);
                card(ui, add);
            });
        });
    });
}

impl App {
    fn connect_screen(&mut self, ctx: &egui::Context) {
        let recent = store::recent(&self.dir);
        let mut go = None;
        let mut forget = None;
        let mut submit = false;
        let mut mesh = false;
        centered(ctx, |ui| {
            ui.label(RichText::new("Driftline").size(26.0).strong().color(ACCENT));
            ui.label(RichText::new("End-to-end encrypted chat over goudp://").color(MUTED));
            ui.add_space(14.0);
            ui.label("Server address");
            let r = ui.add(
                egui::TextEdit::singleline(&mut self.url_input)
                    .hint_text("goudp://host:port/fingerprint")
                    .desired_width(f32::INFINITY)
                    .margin(Vec2::new(10.0, 10.0)),
            );
            if r.lost_focus() && ui.input(|i| i.key_pressed(Key::Enter)) {
                submit = true;
            }
            if !self.url_error.is_empty() {
                ui.label(RichText::new(&self.url_error).color(BAD).small());
            }
            ui.add_space(6.0);
            if ui.add(primary("Connect")).clicked() {
                submit = true;
            }
            if !recent.is_empty() {
                ui.add_space(16.0);
                ui.label(RichText::new("RECENT").small().color(MUTED));
                for r in &recent {
                    ui.horizontal(|ui| {
                        let label = match wire::parse_url(&r.url) {
                            Ok((t, _)) if !r.name.is_empty() => format!("{}  ·  {}", t.addr(), r.name),
                            Ok((t, _)) => t.addr(),
                            Err(_) => r.url.clone(),
                        };
                        if ui.add(btn(&label)).on_hover_text(&r.url).clicked() {
                            go = Some(r.url.clone());
                        }
                        if ui.add(egui::Button::new(RichText::new("✕").color(MUTED)).frame(false)).on_hover_text("Forget").clicked() {
                            forget = Some(r.url.clone());
                        }
                    });
                }
            }
            if meshnode::available() {
                ui.add_space(16.0);
                ui.separator();
                ui.label(RichText::new("NO SERVER").small().color(MUTED));
                ui.label(RichText::new("Chat and call directly with other Driftline apps over the mesh. No one hosts anything; people you talk to can see your IP address.").small().color(MUTED));
                ui.horizontal(|ui| {
                    ui.add(egui::TextEdit::singleline(&mut self.mesh_name).hint_text("Your name (shown to contacts)").desired_width(220.0).margin(Vec2::new(10.0, 8.0)));
                    if ui.add(primary("Start without a server")).clicked() {
                        mesh = true;
                    }
                });
            }
            ui.add_space(12.0);
            ui.label(
                RichText::new(format!("Keys and contacts are kept in {}", self.dir.display())).small().color(MUTED),
            );
        });
        if let Some(u) = forget {
            store::forget(&self.dir, &u);
        }
        if let Some(u) = go {
            self.url_input = u;
            submit = true;
        }
        if submit {
            self.try_connect();
        }
        if mesh {
            self.try_mesh();
        }
    }
}

fn initial(name: &str) -> String {
    name.chars().next().map(|c| c.to_uppercase().to_string()).unwrap_or_default()
}

fn avatar(ui: &mut egui::Ui, text: &str, room: bool, presence: Option<bool>) {
    let (rect, _) = ui.allocate_exact_size(Vec2::splat(34.0), egui::Sense::hover());
    let p = ui.painter();
    if room {
        p.rect_filled(rect, 10.0, PANEL2);
        p.rect_stroke(rect, 10.0, Stroke::new(1.0_f32, LINE), egui::StrokeKind::Inside);
    } else {
        p.circle_filled(rect.center(), 17.0, MINE);
    }
    p.text(rect.center(), egui::Align2::CENTER_CENTER, text, FontId::proportional(15.0), TEXT);
    if let Some(on) = presence {
        let c = rect.right_bottom() - Vec2::splat(4.0);
        p.circle_filled(c, 6.5, PANEL);
        p.circle_filled(c, 4.5, if on { OK } else { MUTED });
    }
}

struct Row {
    id: ChatId,
    title: String,
    sub: String,
    warn: bool,
    online: Option<bool>,
    unread: usize,
}

fn last_text(c: &Client, id: &ChatId) -> Option<String> {
    c.chats.get(id)?.messages.iter().rev().find(|m| !m.warning).map(|m| {
        let t: String = m.text.chars().take(60).collect();
        if m.mine { format!("You: {t}") } else { t }
    })
}

fn rows(c: &Client) -> (Vec<Row>, Vec<Row>) {
    let mut people: Vec<Row> = c
        .users
        .values()
        .filter(|u| u.name != c.name)
        .map(|u| {
            let id = ChatId::dm(&u.name);
            let sub = if u.key_changed {
                "Key changed".to_string()
            } else {
                last_text(c, &id).unwrap_or_else(|| if u.online { "online".into() } else { "offline".into() })
            };
            Row { unread: c.chats.get(&id).map_or(0, |ch| ch.unread), id, title: c.label(&u.name), sub, warn: u.key_changed, online: Some(u.online) }
        })
        .collect();
    people.sort_by_key(|r| (!r.online.unwrap_or(false), r.title.clone()));
    let mut names: Vec<String> = c.rooms.keys().filter(|r| c.joined(r)).cloned().collect();
    for id in c.chats.keys().filter(|id| id.room) {
        if !names.contains(&id.name) {
            names.push(id.name.clone());
        }
    }
    names.sort();
    let rooms = names
        .into_iter()
        .map(|n| {
            let id = ChatId::room(&n);
            let members = c.rooms.get(&n).map_or(0, |m| m.len());
            let sub = last_text(c, &id).unwrap_or_else(|| format!("{members} members"));
            Row { unread: c.chats.get(&id).map_or(0, |ch| ch.unread), id, title: n, sub, warn: false, online: None }
        })
        .collect();
    (people, rooms)
}

fn row_ui(ui: &mut egui::Ui, r: &Row, active: bool) -> bool {
    let w = ui.available_width();
    let (rect, resp) = ui.allocate_exact_size(Vec2::new(w, 52.0), egui::Sense::click());
    if active || resp.hovered() {
        ui.painter().rect_filled(rect, 10.0, PANEL2);
    }
    if active {
        ui.painter().rect_filled(egui::Rect::from_min_size(rect.min, Vec2::new(3.0, rect.height())), 0.0, ACCENT);
    }
    let mut child = ui.new_child(egui::UiBuilder::new().max_rect(rect.shrink2(Vec2::new(10.0, 9.0))).layout(egui::Layout::left_to_right(egui::Align::Center)));
    let mark = if r.id.room { "#".to_string() } else { initial(&r.title) };
    avatar(&mut child, &mark, r.id.room, r.online);
    child.add_space(4.0);
    let badge_w = if r.unread > 0 { 30.0 } else { 0.0 };
    child.vertical(|ui| {
        ui.set_width((ui.available_width() - badge_w).max(40.0));
        ui.spacing_mut().item_spacing.y = 1.0;
        let dim = r.online == Some(false);
        ui.add(egui::Label::new(RichText::new(&r.title).color(if dim { MUTED } else { TEXT }).strong()).truncate());
        ui.add(egui::Label::new(RichText::new(&r.sub).small().color(if r.warn { WARN } else { MUTED })).truncate());
    });
    if r.unread > 0 {
        let (b, _) = child.allocate_exact_size(Vec2::new(26.0, 22.0), egui::Sense::hover());
        child.painter().rect_filled(b, 11.0, ACCENT);
        child.painter().text(b.center(), egui::Align2::CENTER_CENTER, r.unread.min(99).to_string(), FontId::proportional(13.0), ACCENT_INK);
    }
    resp.on_hover_cursor(egui::CursorIcon::PointingHand).clicked()
}

/// Draws the chat window; returns true when the user leaves the server.
fn chat_screen(ctx: &egui::Context, s: &mut Session) -> bool {
    let mut leave = false;
    let narrow = ctx.screen_rect().width() < 720.0;

    // Status bar
    egui::TopBottomPanel::top("status")
        .exact_height(30.0)
        .frame(egui::Frame::new().fill(PANEL).inner_margin(egui::Margin::symmetric(14, 4)).stroke(Stroke::new(1.0_f32, LINE)))
        .show(ctx, |ui| {
            ui.horizontal_centered(|ui| {
                let (dot, text) = match &s.link {
                    _ if s.fatal.is_some() => (BAD, format!("Stopped: {}", s.fatal.as_deref().unwrap_or_default())),
                    Link::Connecting => (WARN, "Connecting...".to_string()),
                    Link::Connected { .. } if s.mesh.is_some() => {
                        let st = s.mesh.as_ref().unwrap().status.lock().unwrap().clone();
                        let how = match st.mode.as_str() {
                            "direct" => "reachable directly",
                            "relayed" => "reachable through a peer relay",
                            _ => "looking for peers",
                        };
                        (if st.peers > 0 { OK } else { WARN }, format!("Mesh · {how} · {} peers · no server", st.peers))
                    }
                    Link::Connected { via_relay } => (
                        OK,
                        format!("Connected · {}{}", s.target.addr(), if *via_relay { " · via relay (your IP is hidden)" } else { "" }),
                    ),
                    Link::Disconnected { reason, retry_at } => {
                        let secs = retry_at.saturating_duration_since(Instant::now()).as_secs_f32().ceil() as u64;
                        (BAD, format!("Disconnected ({reason}) - retrying in {secs}s"))
                    }
                };
                let (r, _) = ui.allocate_exact_size(Vec2::splat(10.0), egui::Sense::hover());
                ui.painter().circle_filled(r.center(), 4.0, dot);
                ui.add(egui::Label::new(RichText::new(text).small().color(MUTED)).truncate());
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    if ui.add(egui::Button::new(RichText::new("Leave").small().color(MUTED)).frame(false)).clicked() {
                        leave = true;
                    }
                    if let Some(m) = s.mesh.as_ref().filter(|m| !m.name.is_empty()) {
                        ui.label(RichText::new(format!("you: {} ({})", m.name, &m.id[..9])).small()).on_hover_text(&m.id);
                    } else if !s.client.name.is_empty() {
                        ui.label(RichText::new(format!("you: {}", s.client.name)).small());
                    }
                });
            });
        });

    if let Some(e) = s.fatal.clone() {
        centered(ctx, |ui| {
            ui.label(RichText::new("Connection stopped").size(20.0).strong().color(BAD));
            ui.label(&e);
            ui.label(RichText::new("The server at this address is not the one the link points to. Check the link with whoever gave it to you.").color(MUTED));
            ui.add_space(8.0);
            if ui.add(primary("Back")).clicked() {
                leave = true;
            }
        });
        return leave;
    }

    // Username gate (first run on this server, or name taken)
    if s.client.need_name || s.client.elsewhere {
        centered(ctx, |ui| {
            if s.client.elsewhere {
                ui.label(RichText::new("Signed in elsewhere").size(20.0).strong());
                ui.label(RichText::new("This identity signed in from another window or device. Leave and reconnect to take it back here.").color(MUTED));
                ui.add_space(8.0);
                if ui.add(primary("Leave")).clicked() {
                    leave = true;
                }
                return;
            }
            ui.label(RichText::new("Pick a username").size(20.0).strong());
            ui.label(RichText::new("It is yours on this server only. 1-32 of a-z 0-9 _ . -").color(MUTED));
            ui.add_space(8.0);
            let r = ui.add(egui::TextEdit::singleline(&mut s.name_input).desired_width(f32::INFINITY).margin(Vec2::new(10.0, 10.0)));
            if ctx.memory(|m| m.focused().is_none()) && !r.lost_focus() {
                r.request_focus();
            }
            let err = if s.gate_error.is_empty() { s.client.notice.clone() } else { s.gate_error.clone() };
            if !err.is_empty() {
                ui.label(RichText::new(err).color(BAD).small());
            }
            ui.add_space(6.0);
            let enter = r.lost_focus() && ui.input(|i| i.key_pressed(Key::Enter));
            if ui.add_enabled(s.client.connected, primary("Continue")).clicked() || enter && s.client.connected {
                match s.client.register(&s.name_input) {
                    Ok(()) => s.gate_error.clear(),
                    Err(e) => s.gate_error = e,
                }
            }
        });
        return leave;
    }

    // Room gate
    if let Some((input, err)) = &mut s.room_gate {
        let mut close = false;
        let mut join = None;
        egui::Window::new("Create or join a room")
            .collapsible(false)
            .resizable(false)
            .anchor(egui::Align2::CENTER_CENTER, Vec2::ZERO)
            .frame(egui::Frame::window(&ctx.style()).fill(PANEL).stroke(Stroke::new(1.0_f32, LINE)).inner_margin(20))
            .show(ctx, |ui| {
                ui.label(RichText::new("Anyone on this server who knows the name can join.").color(MUTED));
                let r = ui.add(egui::TextEdit::singleline(input).hint_text("general").desired_width(300.0).margin(Vec2::new(10.0, 10.0)));
                if ctx.memory(|m| m.focused().is_none()) && !r.lost_focus() {
                    r.request_focus();
                }
                if !err.is_empty() {
                    ui.label(RichText::new(err.as_str()).color(BAD).small());
                }
                ui.horizontal(|ui| {
                    if ui.add(primary("Join")).clicked() || r.lost_focus() && ui.input(|i| i.key_pressed(Key::Enter)) {
                        join = Some(input.clone());
                    }
                    if ui.add(btn("Cancel")).clicked() || ui.input(|i| i.key_pressed(Key::Escape)) {
                        close = true;
                    }
                });
            });
        if let Some(name) = join {
            match s.client.join(&name) {
                Ok(()) => {
                    close = true;
                    s.narrow_show_chat = true;
                }
                Err(e) => *err = e,
            }
        }
        if close {
            s.room_gate = None;
        }
    }

    mesh_windows(ctx, s);
    call_ui(ctx, s);

    let show_side = !narrow || !s.narrow_show_chat || s.client.current.is_none();
    let show_chat = !narrow || !show_side;

    if show_side {
        let side = |ui: &mut egui::Ui, s: &mut Session| {
            ui.horizontal(|ui| {
                ui.label(RichText::new("Driftline").size(18.0).strong().color(ACCENT));
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    if ui.add(primary("+ Room")).clicked() {
                        s.room_gate = Some((String::new(), String::new()));
                    }
                });
            });
            if !s.client.store_warning.is_empty() {
                ui.label(RichText::new(&s.client.store_warning).small().color(WARN));
            }
            if s.client.mesh() {
                ui.horizontal(|ui| {
                    if ui.add(btn("+ Contact")).on_hover_text("Add someone from their Driftline link or ID").clicked() {
                        s.contact_gate = Some((String::new(), String::new()));
                    }
                    let copied = s.copied.is_some_and(|t| t.elapsed() < Duration::from_secs(2));
                    if ui.add(btn(if copied { "Copied" } else { "Copy my link" })).on_hover_text(&s.client.link).clicked() {
                        ui.ctx().copy_text(s.client.link.clone());
                        s.copied = Some(Instant::now());
                    }
                });
                if !s.client.notice.is_empty() {
                    ui.label(RichText::new(&s.client.notice).small().color(WARN));
                }
            }
            let (people, rooms) = rows(&s.client);
            let mut open = None;
            egui::ScrollArea::vertical().auto_shrink([false, false]).show(ui, |ui| {
                for (title, list, empty) in [("PEOPLE", &people, "No one else here yet"), ("ROOMS", &rooms, "No rooms. Create one.")] {
                    ui.add_space(8.0);
                    ui.label(RichText::new(title).small().color(MUTED));
                    if list.is_empty() {
                        ui.add_space(10.0);
                        ui.vertical_centered(|ui| ui.label(RichText::new(empty).small().color(MUTED)));
                        ui.add_space(10.0);
                    }
                    for r in list.iter() {
                        if row_ui(ui, r, s.client.current.as_ref() == Some(&r.id)) {
                            open = Some(r.id.clone());
                        }
                    }
                }
            });
            if let Some(id) = open {
                s.client.open(id);
                s.narrow_show_chat = true;
                s.send_error.clear();
            }
        };
        let frame = egui::Frame::new().fill(PANEL).inner_margin(egui::Margin::symmetric(10, 10)).stroke(Stroke::new(1.0_f32, LINE));
        if narrow {
            egui::CentralPanel::default().frame(frame).show(ctx, |ui| side(ui, s));
        } else {
            egui::SidePanel::left("side").exact_width(300.0).resizable(false).frame(frame).show(ctx, |ui| side(ui, s));
        }
    }

    if show_chat {
        chat_pane(ctx, s, narrow);
    }
    leave
}

fn day_label(ts: i64) -> String {
    use chrono::{Local, TimeZone};
    let Some(d) = Local.timestamp_opt(ts, 0).single() else { return String::new() };
    let today = Local::now().date_naive();
    match (today - d.date_naive()).num_days() {
        0 => "Today".into(),
        1 => "Yesterday".into(),
        _ => d.format("%a %-d %b %Y").to_string(),
    }
}

fn clock(ts: i64) -> String {
    use chrono::{Local, TimeZone};
    Local.timestamp_opt(ts, 0).single().map(|d| d.format("%H:%M").to_string()).unwrap_or_default()
}

fn chat_pane(ctx: &egui::Context, s: &mut Session, narrow: bool) {
    let Some(id) = s.client.current.clone() else {
        egui::CentralPanel::default().frame(egui::Frame::new().fill(BG)).show(ctx, |ui| {
            ui.centered_and_justified(|ui| ui.label(RichText::new("Pick a person or room").color(MUTED)));
        });
        return;
    };
    let user = (!id.room).then(|| s.client.users.get(&id.name)).flatten();
    let key_changed = user.is_some_and(|u| u.key_changed);
    let verified = user.is_some_and(|u| u.verified);
    let online = user.map(|u| u.online);
    let known = user.is_some();
    let mark = if id.room { "#".to_string() } else { initial(&id.name) };
    let safety = if id.room { String::new() } else { s.client.safety_number(&id.name) };

    // Header
    egui::TopBottomPanel::top("chat-head")
        .frame(egui::Frame::new().fill(PANEL).inner_margin(egui::Margin::symmetric(16, 10)).stroke(Stroke::new(1.0_f32, LINE)))
        .show(ctx, |ui| {
            ui.horizontal(|ui| {
                if narrow && ui.add(btn("‹")).clicked() {
                    s.narrow_show_chat = false;
                }
                avatar(ui, &mark, id.room, online);
                ui.vertical(|ui| {
                    ui.spacing_mut().item_spacing.y = 1.0;
                    ui.label(RichText::new(if id.room { id.name.clone() } else { s.client.label(&id.name) }).strong().size(15.0));
                    if id.room {
                        let m = s.client.rooms.get(&id.name).map(|m| m.iter().map(|n| s.client.label(n)).collect::<Vec<_>>().join(", ")).unwrap_or_default();
                        ui.add(egui::Label::new(RichText::new(if m.is_empty() { "joining...".into() } else { m }).small().color(MUTED)).truncate());
                    } else if verified && !key_changed {
                        ui.label(RichText::new("✔ Verified").small().color(OK)).on_hover_text(format!("Safety number {safety}"));
                    } else if !safety.is_empty() {
                        ui.label(RichText::new(format!("safety {safety}")).small().monospace().color(MUTED))
                            .on_hover_text("Compare this number with your contact (in person or on a call). If it matches, press Verify.");
                    }
                });
                if id.room && s.client.mesh() && s.client.joined(&id.name) {
                    ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                        if ui.add(btn("Invite")).on_hover_text("Add one of your contacts to this room").clicked() {
                            s.invite_open = true;
                        }
                    });
                }
                if !id.room && !key_changed && known {
                    ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                        let callable = s.client.can_call() && online == Some(true) && s.calls.call.is_none();
                        let why = if !s.client.can_call() {
                            "This server does not carry calls (it needs a newer chatd)"
                        } else if online != Some(true) {
                            "Calls work while both of you are online"
                        } else {
                            "In another call"
                        };
                        if ui.add_enabled(callable, btn("Video")).on_hover_text("Video call").on_disabled_hover_text(why).clicked() {
                            s.calls.start(&mut s.client, &id.name, true);
                        }
                        if ui.add_enabled(callable, btn("Call")).on_hover_text("Voice call").on_disabled_hover_text(why).clicked() {
                            s.calls.start(&mut s.client, &id.name, false);
                        }
                        if !verified && ui.add(btn("Verify")).on_hover_text("Mark as verified after you compared the safety number").clicked() {
                            s.client.verify(&id.name);
                        }
                    });
                }
            });
        });

    // Composer
    let can_send = s.client.ready && !key_changed && (!id.room || s.client.joined(&id.name)) && (id.room || known);
    egui::TopBottomPanel::bottom("compose")
        .frame(egui::Frame::new().fill(PANEL).inner_margin(egui::Margin { left: 16, right: 16, top: 10, bottom: 14 }).stroke(Stroke::new(1.0_f32, LINE)))
        .show(ctx, |ui| {
            if !s.send_error.is_empty() {
                ui.label(RichText::new(&s.send_error).small().color(BAD));
            }
            ui.horizontal(|ui| {
                let hint = if key_changed {
                    "Accept the new key to write"
                } else if !s.client.ready {
                    "Waiting for the connection..."
                } else {
                    "Write a message..."
                };
                let mut clicked = false;
                let mut r = None;
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    clicked = ui.add_enabled(can_send, primary("Send").min_size(Vec2::new(72.0, 44.0))).clicked();
                    let resp = ui.add_enabled(
                        can_send,
                        egui::TextEdit::singleline(&mut s.draft)
                            .hint_text(hint)
                            .desired_width(f32::INFINITY)
                            .char_limit(chat::MAX_TEXT)
                            .margin(Vec2::new(12.0, 12.0)),
                    );
                    r = Some(resp);
                });
                let r = r.expect("composer drawn");
                if can_send && s.focused_chat.as_ref() != Some(&id) {
                    s.focused_chat = Some(id.clone());
                    r.request_focus();
                }
                let enter = r.lost_focus() && ui.input(|i| i.key_pressed(Key::Enter));
                if clicked || enter && can_send {
                    let text = s.draft.trim().to_string();
                    match s.client.send_text(&id, &text) {
                        Ok(()) => {
                            s.draft.clear();
                            s.send_error.clear();
                        }
                        Err(e) => s.send_error = e,
                    }
                    r.request_focus();
                }
            });
        });

    // Messages
    egui::CentralPanel::default().frame(egui::Frame::new().fill(BG).inner_margin(egui::Margin::symmetric(16, 10))).show(ctx, |ui| {
        if key_changed {
            egui::Frame::new().fill(ALERT_BG).stroke(Stroke::new(1.0_f32, WARN)).corner_radius(14).inner_margin(egui::Margin::symmetric(14, 10)).show(ui, |ui| {
                ui.horizontal_wrapped(|ui| {
                    ui.label(RichText::new("Key changed").strong().color(WARN));
                    ui.label(RichText::new(format!(
                        "{}'s key is different. Compare the new safety number {safety} before accepting it.",
                        id.name
                    )).color(ALERT_TEXT));
                    if ui.add(btn("Accept new key")).clicked() {
                        s.client.accept_key(&id.name);
                    }
                });
            });
            ui.add_space(8.0);
        }
        let mut retry = None;
        let is_room = id.room;
        let me = s.client.name.clone();
        let disp = s.client.display.clone();
        let label_of = move |n: &str| match disp.get(n) {
            Some(d) if n.starts_with("dl1") => format!("{d} ({})", &n[..9]),
            _ => n.to_string(),
        };
        let ch = s.client.chat(&id);
        egui::ScrollArea::vertical().auto_shrink([false, false]).stick_to_bottom(true).show(ui, |ui| {
            let full = ui.available_width();
            if ch.messages.is_empty() {
                ui.add_space(20.0);
                ui.vertical_centered(|ui| ui.label(RichText::new("Messages are end-to-end encrypted. Say hi.").small().color(WARN)));
            }
            let mut last_day = String::new();
            for (i, m) in ch.messages.iter().enumerate() {
                let day = day_label(m.time);
                if day != last_day {
                    ui.add_space(4.0);
                    ui.vertical_centered(|ui| {
                        egui::Frame::new().fill(PANEL2).corner_radius(255).inner_margin(egui::Margin::symmetric(10, 2)).show(ui, |ui| {
                            ui.label(RichText::new(&day).small().color(MUTED));
                        });
                    });
                    ui.add_space(4.0);
                    last_day = day;
                }
                if m.warning {
                    ui.vertical_centered(|ui| {
                        ui.set_max_width(full * 0.8);
                        ui.label(RichText::new(&m.text).small().color(WARN));
                    });
                    continue;
                }
                let layout = if m.mine { egui::Layout::right_to_left(egui::Align::TOP) } else { egui::Layout::left_to_right(egui::Align::TOP) };
                ui.with_layout(layout, |ui| {
                    let max = (full * 0.7).min(560.0);
                    let radius = if m.mine {
                        CornerRadius { nw: 14, ne: 14, sw: 14, se: 4 }
                    } else {
                        CornerRadius { nw: 14, ne: 14, sw: 4, se: 14 }
                    };
                    let resp = egui::Frame::new()
                        .fill(if m.mine { MINE } else { THEIRS })
                        .corner_radius(radius)
                        .stroke(if m.failed { Stroke::new(1.0_f32, BAD) } else { Stroke::NONE })
                        .inner_margin(egui::Margin { left: 12, right: 12, top: 8, bottom: 6 })
                        .show(ui, |ui| {
                            let fit = |t: &str, size: f32| {
                                ui.fonts(|f| f.layout(t.to_string(), FontId::proportional(size), TEXT, max).size().x)
                            };
                            let w = fit(&m.text, 14.0).max(fit(&m.from, 13.0)).max(fit("00:00  ·  not delivered, click to retry", 13.0) * if m.failed { 1.0 } else { 0.0 }).max(fit("00:00  ·  sending", 13.0)).min(max);
                            ui.set_max_width(w);
                            ui.with_layout(egui::Layout::top_down(egui::Align::Min), |ui| {
                                ui.spacing_mut().item_spacing.y = 2.0;
                                if is_room && !m.mine && m.from != me {
                                    ui.label(RichText::new(label_of(&m.from)).small().strong().color(ACCENT));
                                }
                                ui.add(egui::Label::new(RichText::new(&m.text)).wrap().selectable(true));
                                let meta = if m.failed {
                                    format!("{}  ·  not delivered, click to retry", clock(m.time))
                                } else if m.mine && m.pending > 0 {
                                    format!("{}  ·  sending", clock(m.time))
                                } else {
                                    clock(m.time)
                                };
                                ui.label(RichText::new(meta).small().color(if m.failed { BAD } else { MUTED }));
                            });
                        })
                        .response;
                    if m.failed && resp.interact(egui::Sense::click()).on_hover_cursor(egui::CursorIcon::PointingHand).clicked() {
                        retry = Some(i);
                    }
                });
                ui.add_space(2.0);
            }
        });
        if let Some(i) = retry {
            s.client.retry(&id, i);
        }
    });
}

fn texture(ctx: &egui::Context, slot: &mut Option<(u32, egui::TextureHandle)>, img: Option<&(u32, egui::ColorImage)>, name: &str) {
    match img {
        None => *slot = None,
        Some((serial, ci)) => {
            if slot.as_ref().map(|t| t.0) != Some(*serial) {
                match slot {
                    Some((sl, t)) => {
                        t.set(ci.clone(), egui::TextureOptions::LINEAR);
                        *sl = *serial;
                    }
                    None => *slot = Some((*serial, ctx.load_texture(name, ci.clone(), egui::TextureOptions::LINEAR))),
                }
            }
        }
    }
}

/// Incoming call dialog, the ringing bar and the active call panel.
fn call_ui(ctx: &egui::Context, s: &mut Session) {
    let Some(call) = &s.calls.call else { return };
    let (peer, phase, video, peer_video, muted, secs) =
        (call.peer.clone(), call.phase.clone(), call.video, call.peer_video, call.muted, call.since.elapsed().as_secs());
    let frame = egui::Frame::new().fill(PANEL2).inner_margin(egui::Margin::symmetric(16, 10)).stroke(Stroke::new(1.0_f32, LINE));
    match phase {
        Phase::Incoming => {
            egui::Window::new("Incoming call")
                .collapsible(false)
                .resizable(false)
                .title_bar(false)
                .anchor(egui::Align2::CENTER_CENTER, Vec2::ZERO)
                .frame(egui::Frame::window(&ctx.style()).fill(PANEL).stroke(Stroke::new(1.0_f32, ACCENT)).inner_margin(24))
                .show(ctx, |ui| {
                    ui.vertical_centered(|ui| {
                        avatar(ui, &initial(&peer), false, None);
                        ui.label(RichText::new(&peer).size(20.0).strong());
                        ui.label(RichText::new(if video { "Video call" } else { "Voice call" }).color(MUTED));
                        ui.add_space(10.0);
                        ui.horizontal(|ui| {
                            if ui.add(primary("Answer")).clicked() {
                                s.calls.accept(&mut s.client, false, ctx, &s.dgram);
                            }
                            if video && ui.add(primary("Answer with video")).clicked() {
                                s.calls.accept(&mut s.client, true, ctx, &s.dgram);
                            }
                            let decline = egui::Button::new(RichText::new("Decline").color(TEXT).strong())
                                .fill(BAD.linear_multiply(0.6))
                                .min_size(Vec2::new(0.0, 36.0))
                                .corner_radius(18);
                            if ui.add(decline).clicked() {
                                s.calls.hangup(&mut s.client, "");
                            }
                        });
                    });
                });
        }
        Phase::Outgoing => {
            egui::TopBottomPanel::top("call").frame(frame).show(ctx, |ui| {
                ui.horizontal(|ui| {
                    ui.label(RichText::new(format!("Calling {peer}{}", ".".repeat(1 + secs as usize % 3))).strong());
                    ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                        if ui.add(btn("Cancel")).clicked() {
                            s.calls.hangup(&mut s.client, "");
                        }
                    });
                });
            });
        }
        Phase::Active => {
            let frames = s.calls.frames.clone();
            let f = frames.lock().unwrap();
            texture(ctx, &mut s.remote_tex, if peer_video { f.remote.as_ref() } else { None }, "remote");
            texture(ctx, &mut s.local_tex, if video { f.local.as_ref() } else { None }, "local");
            let cam_err = f.camera_error.clone();
            drop(f);
            let tall = s.remote_tex.is_some() || s.local_tex.is_some();
            egui::TopBottomPanel::top("call").frame(frame).show(ctx, |ui| {
                ui.horizontal(|ui| {
                    let (r, _) = ui.allocate_exact_size(Vec2::splat(10.0), egui::Sense::hover());
                    ui.painter().circle_filled(r.center(), 4.0, OK);
                    ui.label(RichText::new(format!("{peer}  ·  {}:{:02}", secs / 60, secs % 60)).strong());
                    ui.label(RichText::new("end-to-end encrypted").small().color(MUTED));
                    ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                        let hang = egui::Button::new(RichText::new("Hang up").color(TEXT).strong())
                            .fill(BAD.linear_multiply(0.7))
                            .min_size(Vec2::new(0.0, 36.0))
                            .corner_radius(18);
                        if ui.add(hang).clicked() {
                            s.calls.hangup(&mut s.client, "");
                        }
                        if ui.add(btn(if video { "Camera off" } else { "Camera on" })).clicked() {
                            s.calls.toggle_video(&mut s.client, ctx, &s.dgram);
                        }
                        if ui.add(btn(if muted { "Unmute" } else { "Mute" })).clicked() {
                            s.calls.toggle_mute();
                        }
                    });
                });
                if let Some(e) = cam_err.filter(|_| video) {
                    ui.label(RichText::new(format!("Camera: {e}")).small().color(WARN));
                }
                if !s.calls.notice.is_empty() {
                    ui.label(RichText::new(&s.calls.notice).small().color(WARN));
                }
                if tall {
                    ui.add_space(6.0);
                    let h = (ctx.screen_rect().height() * 0.42).clamp(160.0, 420.0);
                    let (rect, _) = ui.allocate_exact_size(Vec2::new(ui.available_width(), h), egui::Sense::hover());
                    ui.painter().rect_filled(rect, 12.0, BG);
                    let fit = |size: Vec2, area: egui::Rect| {
                        let k = (area.width() / size.x).min(area.height() / size.y);
                        egui::Rect::from_center_size(area.center(), size * k)
                    };
                    match &s.remote_tex {
                        Some((_, t)) => {
                            let r = fit(t.size_vec2(), rect);
                            egui::Image::new((t.id(), r.size())).corner_radius(10).paint_at(ui, r);
                        }
                        None => {
                            ui.painter().text(rect.center(), egui::Align2::CENTER_CENTER,
                                if peer_video { "Waiting for video..." } else { "Camera off" }, FontId::proportional(14.0), MUTED);
                        }
                    }
                    if let Some((_, t)) = &s.local_tex {
                        let pw = (rect.width() * 0.22).clamp(90.0, 220.0);
                        let size = t.size_vec2() * (pw / t.size_vec2().x);
                        let r = egui::Rect::from_min_size(rect.right_bottom() - size - Vec2::splat(10.0), size);
                        egui::Image::new((t.id(), r.size())).corner_radius(8).paint_at(ui, r);
                        ui.painter().rect_stroke(r, 8.0, Stroke::new(1.0_f32, LINE), egui::StrokeKind::Outside);
                    }
                }
            });
            ctx.request_repaint_after(Duration::from_secs(1)); // the timer
        }
    }
}

/// Mesh dialogs: add a contact from a link, invite a contact to the open room.
fn mesh_windows(ctx: &egui::Context, s: &mut Session) {
    let frame = egui::Frame::window(&ctx.style()).fill(PANEL).stroke(Stroke::new(1.0_f32, LINE)).inner_margin(20);
    if let Some((link, name)) = &mut s.contact_gate {
        let (mut close, mut add) = (false, false);
        egui::Window::new("Add a contact")
            .collapsible(false)
            .resizable(false)
            .anchor(egui::Align2::CENTER_CENTER, Vec2::ZERO)
            .frame(frame)
            .show(ctx, |ui| {
                ui.label(RichText::new("Paste their Driftline link (driftline://...) or ID (dl1...).").color(MUTED));
                let r = ui.add(egui::TextEdit::singleline(link).hint_text("driftline://dl1...").desired_width(380.0).margin(Vec2::new(10.0, 10.0)));
                if ctx.memory(|m| m.focused().is_none()) && !r.lost_focus() {
                    r.request_focus();
                }
                ui.add(egui::TextEdit::singleline(name).hint_text("Name to show (optional)").desired_width(380.0).margin(Vec2::new(10.0, 10.0)));
                ui.horizontal(|ui| {
                    if ui.add(primary("Add")).clicked() || r.lost_focus() && ui.input(|i| i.key_pressed(Key::Enter)) {
                        add = true;
                    }
                    if ui.add(btn("Cancel")).clicked() || ui.input(|i| i.key_pressed(Key::Escape)) {
                        close = true;
                    }
                });
            });
        if add && !link.trim().is_empty() {
            let (l, n) = (link.clone(), name.clone());
            s.client.notice.clear();
            s.client.add_contact(&l, &n);
            close = true;
        }
        if close {
            s.contact_gate = None;
        }
    }
    if s.invite_open {
        let Some(room) = s.client.current.clone().filter(|c| c.room) else {
            s.invite_open = false;
            return;
        };
        let members = s.client.rooms.get(&room.name).cloned().unwrap_or_default();
        let cands: Vec<String> = s.client.users.keys().filter(|n| **n != s.client.name && !members.contains(n)).cloned().collect();
        let mut pick = None;
        let mut close = false;
        egui::Window::new(format!("Invite to #{}", room.name))
            .collapsible(false)
            .resizable(false)
            .anchor(egui::Align2::CENTER_CENTER, Vec2::ZERO)
            .frame(frame)
            .show(ctx, |ui| {
                if cands.is_empty() {
                    ui.label(RichText::new("All your contacts are in this room already. Add contacts first.").color(MUTED));
                }
                for n in &cands {
                    if ui.add(btn(&s.client.label(n))).clicked() {
                        pick = Some(n.clone());
                    }
                }
                if ui.add(btn("Close")).clicked() || ui.input(|i| i.key_pressed(Key::Escape)) {
                    close = true;
                }
            });
        if let Some(n) = pick {
            s.client.invite(&room.name, &n);
            close = true;
        }
        if close {
            s.invite_open = false;
        }
    }
}
