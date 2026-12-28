#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]
// "SMM2 para PS5": choose the dumps, the keys and the firmware, press one button, get the SMMP20001 folder.
//
// The window over ps5/windows/build.py, which does the work (backend.rs). Without a builder beside it everything can
// be tried as a simulation, and says so (sim.rs). Screens: docs/superpowers/specs/2026-12-27-ps5-builder-app-design.md
mod backend;
#[cfg(feature = "captura")]
mod capture;
mod check;
mod config;
mod events;
mod online;
mod sim;
mod ui;

use backend::{Build, Project};
use check::{Paths, Report, Reports, State, TITLE};
use eframe::egui::{self, vec2, Align, Color32, Layout, Ui, Vec2};
use events::{Event, SMM1_STEP, STEPS};
use rfd::FileDialog;
use std::{
    path::PathBuf,
    sync::{atomic::{AtomicBool, Ordering}, mpsc, Arc},
    time::{Duration, Instant},
};
use ui::*;

const TABS: [&str; 4] = ["Arquivos", "Opções do jogo", "Destino", "Online"];
const CARDS: [&str; 5] = ["Super Mario Maker 2", "Chaves do Switch", "Firmware do Switch", "Super Mario Maker 1 · Wii U", "Salvar em"];
const OPTIONS: [(&str, &str); 5] = [
    ("Desafio 100 Mario (SMM1)", "100 vidas, com as regras e telas do SMM1. Desligado: só o Desafio Infinito do SMM2."),
    ("Todas as dificuldades abertas", "Expert e Super Expert liberados desde o início."),
    ("Trajes do Cogumelo Misterioso", "Os 99 trajes do SMM1 nas fases de Super Mario Bros."),
    ("Mario Esquisito", "O Cogumelo Estranho do SMM1 nas fases de Super Mario Bros."),
    ("Letras do título do SMM1", "Tocar nas letras da tela de título faz o mesmo que no SMM1."),
];

#[derive(PartialEq, Clone, Copy, Debug)]
enum View {
    Loading,
    Edit,
    Running,
    Cancelling,
    Cancelled,
    Done,
    Failed,
}
#[derive(PartialEq, Clone, Copy)]
enum Popup {
    Clean,
    Cancel,
    Exit,
}
enum Runner {
    Real(Build),
    Simulated(sim::Sim),
}

struct App {
    badge: egui::TextureHandle,
    project: Option<Project>,
    paths: Paths,
    options: [bool; 5],
    online: online::Online,
    clean: bool,
    fail: bool, // (the simulation's)
    reports: Option<Reports>,
    pending: Option<(mpsc::Receiver<Reports>, Arc<AtomicBool>)>,
    hints: Vec<(&'static str, Option<PathBuf>, Option<PathBuf>)>,
    view: View,
    tab: usize,
    goto: Option<usize>,
    popup: Option<Popup>,
    popup_new: bool,
    runner: Option<Runner>,
    /// of the build shown: was it made up?
    simulated: bool,
    step: Option<usize>,
    progress: Option<(f32, Option<(u32, u32)>)>,
    left: Option<u32>,
    started: Instant,
    took: Duration,
    error: Option<String>,
    done: Option<String>,
    log: Vec<String>,
    details: bool,
    leaving: bool,
    config: Option<PathBuf>,
    #[cfg(feature = "captura")]
    capture: Option<capture::Capture>,
}

fn duration(d: Duration) -> String {
    let s = d.as_secs();
    if s < 60 {
        format!("{s} s")
    } else {
        format!("{} min {:02} s", s / 60, s % 60)
    }
}

impl App {
    fn new(cc: &eframe::CreationContext<'_>) -> Self {
        ui::style(&cc.egui_ctx);
        let icon = image::load_from_memory(include_bytes!("../assets/Settings.png")).expect("the icon in this program").into_rgba8();
        let pixels = egui::ColorImage::from_rgba_unmultiplied([icon.width() as usize, icon.height() as usize], icon.as_raw());
        let project = Project::find();
        let config = config::folder();
        // What was chosen last time comes first, then the project's own folders fill what is missing
        let (mut paths, options, online) = config.as_deref().map(config::load).unwrap_or((Paths::default(), config::DEFAULT_OPTIONS, Default::default()));
        let first = !config.as_deref().is_some_and(|c| c.join("config.json").is_file());
        if let Some(p) = &project {
            let own = check::discover(&p.root);
            if first {
                // (only then: later, an empty card is one that was left or made empty)
                (paths.extra, paths.wii_keys) = (own.extra, own.wii_keys);
            }
            if paths.game.is_empty() {
                paths.game = own.game;
            }
            paths.keys = paths.keys.or(own.keys);
            paths.firmware = paths.firmware.or(own.firmware);
            paths.out = paths.out.or(own.out);
        }
        let mut app = Self {
            badge: cc.egui_ctx.load_texture("badge", pixels, egui::TextureOptions::LINEAR),
            project,
            paths,
            options,
            online: online::Online::load(&online),
            clean: false,
            fail: false,
            reports: None,
            pending: None,
            hints: check::emulators(),
            view: View::Loading,
            tab: 0,
            goto: None,
            popup: None,
            popup_new: false,
            runner: None,
            simulated: false,
            step: None,
            progress: None,
            left: None,
            started: Instant::now(),
            took: Duration::ZERO,
            error: None,
            done: None,
            log: vec![],
            details: false,
            leaving: false,
            config,
            #[cfg(feature = "captura")]
            capture: capture::Capture::asked(),
        };
        app.verify(&cc.egui_ctx);
        app
    }

    fn real(&self) -> bool {
        self.project.is_some()
    }

    // ------------------------------------------------------------ the checks
    /// Check everything as it is now; what an earlier check still finds out is dropped.
    fn verify(&mut self, ctx: &egui::Context) {
        if let Some((_, cancel)) = self.pending.take() {
            cancel.store(true, Ordering::Relaxed);
        }
        self.reports = None;
        let (tx, rx) = mpsc::channel();
        let cancel = Arc::new(AtomicBool::new(false));
        let (paths, stop, ctx, project) = (self.paths.clone(), cancel.clone(), ctx.clone(), self.project.clone());
        std::thread::spawn(move || {
            let open = project.map(|p| move |image: &std::path::Path, keys: &std::path::Path| p.open_disc(image, keys));
            if let Some(r) = check::check(&paths, open.as_ref().map(|o| o as check::OpenDisc), &stop) {
                let _ = tx.send(r);
            }
            ctx.request_repaint();
        });
        self.pending = Some((rx, cancel));
    }

    fn changed(&mut self, ctx: &egui::Context) {
        if self.paths.extra.is_none() {
            self.options[2..].fill(false);
        }
        self.keep();
        self.verify(ctx);
    }

    fn keep(&self) {
        if let Some(folder) = &self.config {
            config::save(folder, &self.paths, &self.options, &self.online.save());
        }
    }

    fn poll_checks(&mut self) {
        let Some((rx, _)) = &self.pending else { return };
        match rx.try_recv() {
            Err(mpsc::TryRecvError::Empty) => return,
            Ok(r) => self.reports = Some(r),
            Err(mpsc::TryRecvError::Disconnected) => {
                let failed = Report(State::Error, "A verificação falhou. Use o botão Verificar.".into());
                self.reports = Some(Reports { cards: std::array::from_fn(|_| failed.clone()), game: vec![], disc: [None; 2] });
            }
        }
        self.pending = None;
        if self.view == View::Loading {
            self.view = View::Edit;
        }
    }

    fn first_error(&self) -> Option<usize> {
        // (in the order of the cards' numbers)
        self.reports.as_ref()?.cards.iter().position(|r| r.0 == State::Error)
    }

    fn add_game(&mut self, chosen: Vec<PathBuf>, ctx: &egui::Context) {
        for p in chosen.iter().flat_map(|p| check::expand(p)) {
            if !self.paths.game.iter().any(|q| check::same(&p, q)) {
                self.paths.game.push(p);
            }
        }
        self.changed(ctx);
    }

    // ------------------------------------------------------------ the build
    fn start(&mut self, ctx: &egui::Context) {
        if self.pending.is_some() || self.reports.is_none() || self.first_error().is_some() {
            return;
        }
        (self.step, self.progress, self.left, self.error, self.done) = (None, None, None, None, None);
        self.log.clear();
        self.started = Instant::now();
        self.simulated = !self.real();
        self.view = View::Running;
        self.popup = None;
        self.runner = match &self.project {
            None => Some(Runner::Simulated(sim::Sim::new(self.fail, self.paths.extra.is_some()))),
            Some(p) => {
                let ctx = ctx.clone();
                match p.start(&self.paths, &self.options, self.clean, move || ctx.request_repaint()) {
                    Ok(b) => Some(Runner::Real(b)),
                    Err(e) => {
                        self.log.push(format!("Não foi possível iniciar o build: {e}"));
                        self.finish(View::Failed, Some("INTERNAL"));
                        None
                    }
                }
            }
        };
    }

    fn poll_build(&mut self, ctx: &egui::Context) {
        let new: Vec<Event> = match &mut self.runner {
            None => return,
            Some(Runner::Real(b)) => {
                ctx.request_repaint_after(Duration::from_millis(500)); // (the clock)
                b.events.try_iter().collect()
            }
            Some(Runner::Simulated(s)) => {
                ctx.request_repaint_after(Duration::from_millis(33));
                // (it waits while a question is on the screen)
                if self.popup.is_some() { vec![] } else { s.poll() }
            }
        };
        #[cfg(feature = "captura")]
        let new = capture::still(new, self.capture.is_some());
        for e in new {
            match e {
                Event::Step(i) => {
                    if self.step != Some(i) {
                        self.log.push(format!("[{}] {}", duration(self.started.elapsed()), STEPS[i].1));
                    }
                    (self.step, self.progress, self.left) = (Some(i), None, None);
                }
                Event::Progress { part, units } => self.progress = Some((part, units)),
                Event::Left(m) => self.left = Some(m),
                Event::Found(t) | Event::Log(t) => {
                    if self.log.len() < 5000 {
                        self.log.push(format!("    {t}"));
                    }
                }
                Event::Error(code) => self.error = Some(code),
                Event::Done(path) => self.done = Some(path),
                Event::Exit(good) => self.ended(good),
            }
        }
    }

    fn ended(&mut self, good: bool) {
        let whole = self.simulated || matches!((&self.done, &self.paths.out), (Some(d), Some(out)) if backend::verified(d, out, self.paths.extra.is_some()));
        if good && whole {
            // (also when it was done before the cancel got to it)
            self.clean = false;
            self.finish(View::Done, None);
        } else if self.view == View::Cancelling {
            self.finish(View::Cancelled, None);
        } else {
            let code = if good { "RESULT".into() } else { self.error.take().unwrap_or_else(|| "INTERNAL".into()) };
            self.finish(View::Failed, Some(&code));
        }
    }

    fn finish(&mut self, view: View, error: Option<&str>) {
        self.took = self.started.elapsed();
        self.view = view;
        self.runner = None;
        self.popup = None;
        self.error = error.map(Into::into);
        self.log.push(match (view, error) {
            (_, Some(code)) => format!("[{}] {code}: {}", duration(self.took), events::explain(code).0),
            (View::Cancelled, _) => format!("[{}] Cancelado", duration(self.took)),
            _ => format!("[{}] Concluído", duration(self.took)),
        });
        if let (Some(folder), false) = (&self.config, self.simulated) {
            let _ = std::fs::create_dir_all(folder);
            let _ = std::fs::write(folder.join("ultimo-preparo.log"), self.log.join("\r\n"));
        }
    }

    fn cancel(&mut self) {
        match &self.runner {
            Some(Runner::Real(b)) => {
                b.cancel();
                self.view = View::Cancelling;
            }
            Some(Runner::Simulated(_)) => self.finish(View::Cancelled, None),
            None => {}
        }
    }

    fn back(&mut self, ctx: &egui::Context) {
        self.view = View::Edit;
        self.verify(ctx);
    }

    fn open(&self, what: Option<PathBuf>) {
        if let Some(p) = what {
            #[cfg(windows)]
            let _ = std::process::Command::new(if p.is_dir() { "explorer.exe" } else { "notepad.exe" }).arg(p).spawn();
            #[cfg(not(windows))]
            let _ = p;
        }
    }

    // ------------------------------------------------------------ the form
    fn card(&mut self, ui: &mut Ui, id: usize, frame: &eframe::Frame) {
        let before = self.paths.clone();
        let r = panel(ui, 18., |ui| {
            heading(ui, if id == 4 { 6 } else { id as u8 + 1 }, CARDS[id], if id == 3 { "Opcional" } else { "" });
            ui.add_space(2.);
            match id {
                0 => self.game(ui, frame),
                3 => self.smm1(ui, frame),
                _ => self.one_path(ui, id, frame),
            }
            match self.reports.as_ref().map(|r| &r.cards[id]) {
                None => status(ui, None, "Conferindo…"),
                Some(r) => status(ui, Some(r.0.into()), &r.1),
            }
        })
        .response;
        if self.goto == Some(id) {
            r.scroll_to_me(Some(Align::Center));
            self.goto = None;
        }
        ui.add_space(14.);
        if self.paths != before {
            self.changed(ui.ctx());
        }
    }

    fn game(&mut self, ui: &mut Ui, frame: &eframe::Frame) {
        let mut chosen = vec![];
        ui.horizontal_wrapped(|ui| {
            if navy(ui, "Adicionar arquivos") {
                chosen = FileDialog::new().set_parent(frame).set_title("Jogo base e atualização 3.0.3").add_filter("Jogo do Switch", &["nsp", "xci", "nsz", "xcz"]).pick_files().unwrap_or_default();
            }
            if quiet(ui, "Adicionar pasta") {
                chosen = FileDialog::new().set_parent(frame).set_title("Pasta com o jogo").pick_folder().into_iter().collect();
            }
        });
        if self.paths.game.is_empty() {
            // (not justified, as the columns would have it)
            ui.vertical(|ui| ui.label(text("NSP, XCI ou a pasta do jogo extraído. Também dá para arrastar para a janela.", 14., SOFT)));
        }
        let mut remove = None;
        for (i, p) in self.paths.game.iter().enumerate() {
            ui.push_id(i, |ui| {
                let item = self.reports.as_ref().and_then(|r| r.game.get(i));
                ui.horizontal(|ui| {
                    let width = ui.available_width() - button_width(ui, "Remover", 13.5) - 10.;
                    path_field(ui, Some(p), width);
                    if button(ui, "Remover", Color32::from_rgb(245, 241, 235), INK, 13.5, true).clicked() {
                        remove = Some(i);
                    }
                });
                if let Some(r) = item {
                    status(ui, Some(r.0.into()), &r.1);
                }
            });
        }
        if let Some(i) = remove {
            self.paths.game.remove(i);
        }
        if !chosen.is_empty() {
            self.add_game(chosen, ui.ctx());
        }
    }

    fn one_path(&mut self, ui: &mut Ui, id: usize, frame: &eframe::Frame) {
        let hints = self.hints.clone();
        let place = match id {
            1 => &mut self.paths.keys,
            2 => &mut self.paths.firmware,
            _ => &mut self.paths.out,
        };
        ui.horizontal(|ui| {
            let width = ui.available_width() - button_width(ui, "Escolher", 15.) - 10.;
            path_field(ui, place.as_deref(), width);
            if navy(ui, "Escolher") {
                let mut d = FileDialog::new().set_parent(frame).set_title(["", "Escolha o prod.keys", "Pasta da firmware do Switch", "", "Pasta que vai conter a SMMP20001"][id]);
                if let Some(at) = place.as_deref().and_then(|p| if p.is_dir() { Some(p) } else { p.parent() }) {
                    d = d.set_directory(at);
                }
                let new = if id == 1 { d.add_filter("Chaves", &["keys"]).add_filter("Todos os arquivos", &["*"]).pick_file() } else { d.pick_folder() };
                if new.is_some() {
                    *place = new;
                }
            }
        });
        // Found in an emulator: offered, taken only when the player says so
        let found: Vec<_> = hints.into_iter().filter_map(|(name, keys, firmware)| Some((name, if id == 1 { keys } else { firmware }?))).collect();
        if place.is_none() && id != 4 && !found.is_empty() {
            ui.horizontal_wrapped(|ui| {
                for (name, p) in found {
                    if quiet(ui, &format!("Usar do {name}")) {
                        *place = Some(p);
                    }
                }
            });
        }
    }

    fn smm1(&mut self, ui: &mut Ui, frame: &eframe::Frame) {
        let mut new = None;
        ui.horizontal_wrapped(|ui| {
            if quiet(ui, "Arquivo") {
                new = FileDialog::new().set_parent(frame).set_title("Disco do Super Mario Maker de Wii U").add_filter("Disco do Wii U", &["wux"]).add_filter("Todos os arquivos", &["*"]).pick_file();
            }
            if quiet(ui, "Pasta") {
                new = FileDialog::new().set_parent(frame).set_title("Pasta do Super Mario Maker de Wii U").pick_folder();
            }
            if self.paths.extra.is_some() && quiet(ui, "Limpar") {
                (self.paths.extra, self.paths.wii_keys) = (None, None);
            }
        });
        if new.is_some() {
            let disc = check::is_wux(new.as_deref());
            (self.paths.extra, self.paths.wii_keys) = (new, None);
            if let (true, Some(p)) = (disc, &self.project) {
                self.paths.wii_keys = Some(p.root.join("Keys").join("keys.txt")).filter(|k| k.is_file());
            }
        }
        if self.paths.extra.is_some() {
            path_field(ui, self.paths.extra.as_deref(), ui.available_width());
        }
        if check::is_wux(self.paths.extra.as_deref()) {
            ui.label(text("Chaves do Wii U (keys.txt)", 15., INK));
            ui.horizontal(|ui| {
                let width = ui.available_width() - button_width(ui, "Escolher", 15.) - 10.;
                path_field(ui, self.paths.wii_keys.as_deref(), width);
                if navy(ui, "Escolher") {
                    if let Some(p) = FileDialog::new().set_parent(frame).set_title("Escolha o keys.txt").add_filter("Chaves do Wii U", &["txt"]).pick_file() {
                        self.paths.wii_keys = Some(p);
                    }
                }
            });
            // (marked as good only after each one opened its part of the disc itself)
            let tried = self.reports.as_ref().map_or([None; 2], |r| r.disc);
            for (name, worked) in ["Chave do disco", "Common key"].into_iter().zip(tried) {
                match worked {
                    Some(true) => status(ui, Some(Mark::Ok), &format!("{name}: funciona neste disco")),
                    Some(false) => status(ui, Some(Mark::Error), &format!("{name}: não encontrada")),
                    None => status(ui, Some(Mark::Idle), &format!("{name}: não testada")),
                }
            }
        }
    }

    fn edit(&mut self, ui: &mut Ui, frame: &eframe::Frame) {
        match self.tab {
            0 if ui.available_width() > 860. => ui.columns(2, |c| {
                c[0].spacing_mut().item_spacing.x = 10.;
                for (column, id) in [(0, 0), (0, 3), (1, 1), (1, 2)] {
                    c[column].push_id(id, |ui| self.card(ui, id, frame));
                }
            }),
            0 => (0..4).for_each(|id| _ = ui.push_id(id, |ui| self.card(ui, id, frame))),
            1 => self.game_options(ui),
            3 => {
                if self.online.show(ui, self.project.as_ref(), frame) {
                    self.keep();
                }
            }
            _ => self.destination(ui, frame),
        }
    }

    fn game_options(&mut self, ui: &mut Ui) {
        heading(ui, 5, "Opções iniciais do jogo", "");
        ui.add_space(4.);
        note(ui, "Valem na primeira vez que o jogo abre no PS5. Se o console já tem opções salvas, elas ficam como estão. Depois, mude tudo no menu do jogo.");
        let mut changed = false;
        let smm1 = self.paths.extra.is_some() && !self.reports.as_ref().is_some_and(|r| r.cards[3].0 == State::Error);
        for (i, (label, more)) in OPTIONS.iter().enumerate() {
            let open = i < 2 || smm1;
            let more = if open { *more } else { "Escolha o SMM1 de Wii U no item 04 para usar esta opção." };
            changed |= switch(ui, &mut self.options[i], open, label, more);
            ui.add_space(6.);
        }
        if self.paths.extra.is_none() && quiet(ui, "Escolher SMM1") {
            (self.tab, self.goto) = (0, Some(3));
        }
        if changed {
            self.keep();
        }
    }

    fn destination(&mut self, ui: &mut Ui, frame: &eframe::Frame) {
        self.card(ui, 4, frame);
        if let Some(out) = &self.paths.out {
            panel(ui, 18., |ui| {
                ui.label(text("Pasta que será preparada", 15., SOFT));
                path_field(ui, Some(&out.join(TITLE)), ui.available_width());
            });
            ui.add_space(14.);
        }
        let mut clean = self.clean;
        let more = "Apaga só os arquivos de trabalho do builder. Dumps, chaves, firmware e a SMMP20001 ficam intactos.";
        if switch(ui, &mut clean, true, "Refazer tudo do zero", if self.real() { more } else { "Na simulação, nenhum arquivo é apagado." }) {
            if clean {
                self.ask(Popup::Clean);
            } else {
                self.clean = false;
            }
        }
        if !self.real() {
            ui.add_space(6.);
            switch(ui, &mut self.fail, true, "Simular uma falha", "Mostra a tela de erro, com um problema fictício na firmware.");
        }
    }

    // ------------------------------------------------------------ the build's screens
    fn running(&mut self, ui: &mut Ui) {
        let failed = self.view == View::Failed;
        ui.vertical_centered(|ui| {
            ui.set_max_width(ui.available_width().min(860.));
            match self.view {
                View::Done => self.result(ui, Mark::Ok),
                View::Failed => self.result(ui, Mark::Error),
                View::Cancelled => self.result(ui, Mark::Warning),
                _ => {}
            }
            if self.view != View::Done {
                panel(ui, 20., |ui| {
                    for (i, (_, label)) in STEPS.iter().enumerate() {
                        let now = self.step == Some(i);
                        let past = self.step.is_some_and(|s| i < s);
                        let (m, aside) = match () {
                            _ if i == SMM1_STEP && self.paths.extra.is_none() => (Mark::Idle, "Não se aplica".to_string()),
                            _ if past => (Mark::Ok, "Concluído".into()),
                            _ if now && failed => (Mark::Error, "Erro".into()),
                            _ if now && self.view == View::Cancelled => (Mark::Warning, "Interrompido".into()),
                            _ if now => (Mark::Now, match self.progress {
                                Some((p, Some((done, total)))) => format!("{done} / {total} · {:.0}%", p * 100.),
                                Some((p, None)) => format!("{:.0}%", p * 100.),
                                None => String::new(),
                            }),
                            _ => (Mark::Later, String::new()),
                        };
                        ui.horizontal(|ui| {
                            mark(ui, m, 24.);
                            ui.label(text(*label, if now { 18. } else { 16. }, m.ink()));
                            ui.with_layout(Layout::right_to_left(Align::Center), |ui| ui.label(text(aside, 14., SOFT)));
                        });
                        if m == Mark::Now {
                            bar(ui, self.progress.map(|p| p.0));
                        }
                    }
                });
            }
            if self.details {
                ui.add_space(16.);
                egui::Frame::none().fill(NAVY).rounding(12.).inner_margin(14.).show(ui, |ui| {
                    ui.set_width(ui.available_width());
                    ui.with_layout(Layout::top_down(Align::Min), |ui| {
                        if self.simulated {
                            ui.label(text("Eventos de exemplo da simulação", 13., GOLD));
                        }
                        for line in &self.log[self.log.len().saturating_sub(200)..] {
                            ui.label(egui::RichText::new(line).monospace().size(13.).color(WHITE));
                        }
                    });
                });
            }
        });
    }

    fn result(&mut self, ui: &mut Ui, m: Mark) {
        let out = self.paths.out.as_ref().map(|o| o.join(TITLE));
        let (cause, fix) = self.error.as_deref().map(events::explain).unwrap_or_default();
        let stopped = self.step.map_or("O preparo não começou".to_string(), |s| format!("Parou em: {}", STEPS[s].1));
        let (title, about) = match (m, self.simulated) {
            (Mark::Ok, false) => (format!("{TITLE} pronta em {}", duration(self.took)), "Copie a pasta para /data/homebrew no PS5, com o jogo fechado.".to_string()),
            (Mark::Ok, true) => ("Simulação concluída".into(), "Nenhuma pasta foi criada: o preparo real precisa do builder do projeto.".into()),
            (Mark::Error, s) => (if s { format!("Falha simulada. {stopped}") } else { stopped }, format!("{cause}\n{fix}")),
            (_, false) => ("Preparo cancelado".into(), "O que já ficou pronto será aproveitado no próximo preparo.".into()),
            (_, true) => ("Simulação cancelada".into(), "Suas escolhas foram mantidas.".into()),
        };
        panel(ui, 26., |ui| {
            ui.vertical_centered(|ui| {
                mark(ui, m, 66.);
                ui.add_space(4.);
                ui.label(text(title, 26., m.ink()));
                ui.label(text(about, 16., SOFT));
                if let (Mark::Ok, false, Some(out)) = (m, self.simulated, &out) {
                    ui.add_space(6.);
                    path_field(ui, Some(out), ui.available_width().min(640.));
                }
            });
        });
        ui.add_space(16.);
    }

    // ------------------------------------------------------------ around them
    fn header(&mut self, ui: &mut Ui) {
        ui.horizontal(|ui| {
            ui.add(egui::Image::new((self.badge.id(), Vec2::splat(52.))));
            ui.label(text("SMM2 para PS5", 31., INK));
            let label = if self.real() { "BUILDER" } else { "SIMULAÇÃO" };
            let font = egui::FontId::proportional(12.5);
            let words = ui.painter().layout_no_wrap(label.into(), font, WHITE);
            let (rect, r) = ui.allocate_exact_size(words.size() + vec2(22., 11.), egui::Sense::hover());
            r.widget_info(|| egui::WidgetInfo::labeled(egui::WidgetType::Label, true, label));
            ui.painter().rect_filled(rect, 9., NAVY);
            ui.painter().galley(rect.center() - words.size() / 2., words, WHITE);
        });
        if self.view != View::Edit {
            return;
        }
        ui.add_space(8.);
        ui.horizontal(|ui| {
            let busy = self.pending.is_some();
            let width = (ui.available_width() - button_width(ui, "Verificar", 16.) - TABS.len() as f32 * 10.) / TABS.len() as f32;
            for (i, t) in TABS.iter().enumerate() {
                if tab(ui, t, width, self.tab == i) {
                    self.tab = i;
                }
            }
            let r = button(ui, "Verificar", NAVY, WHITE, 16., !busy).on_hover_text("Confere tudo de novo, se você mudou algum arquivo fora daqui");
            if r.clicked() {
                self.verify(ui.ctx());
            }
        });
    }

    fn footer(&mut self, ui: &mut Ui) {
        let real = self.real();
        let ctx = ui.ctx().clone();
        let warnings = self.reports.as_ref().map_or(0, |r| r.cards.iter().filter(|c| c.0 == State::Warning).count());
        let error = self.first_error();
        let (m, title, about) = match self.view {
            View::Loading => (None, "Conferindo as pastas do projeto…".to_string(), String::new()),
            View::Edit if self.reports.is_none() => (None, "Conferindo os arquivos…".into(), "O preparo libera quando terminar.".into()),
            View::Edit => match error {
                Some(i) => (Some(Mark::Error), CARDS[i].into(), self.reports.as_ref().unwrap().cards[i].1.clone()),
                None => (
                    Some(if warnings > 0 { Mark::Warning } else { Mark::Ok }),
                    match warnings {
                        0 => "Tudo pronto".into(),
                        1 => "Pronto, com 1 aviso".into(),
                        n => format!("Pronto, com {n} avisos"),
                    },
                    if !real { "Simulação: nenhum arquivo será criado.".into() } else if self.clean { "Vai refazer tudo do zero.".into() } else { "O que não mudou será aproveitado.".into() },
                ),
            },
            View::Running => {
                let time = duration(self.started.elapsed());
                let left = self.left.map(|m| format!(" · faltam uns {m} min nesta etapa")).unwrap_or_default();
                (None, if self.simulated { "Simulando o preparo" } else { "Preparando SMMP20001" }.into(), format!("{time}{left}"))
            }
            View::Cancelling => (None, "Cancelando…".into(), "Encerrando o que está em andamento.".into()),
            View::Done => (Some(Mark::Ok), "Concluído".into(), duration(self.took)),
            View::Failed => (Some(Mark::Error), "Não concluído".into(), "Suas escolhas foram mantidas.".into()),
            View::Cancelled => (Some(Mark::Warning), "Cancelado".into(), "Suas escolhas foram mantidas.".into()),
        };
        let actions = |app: &mut Self, ui: &mut Ui| match app.view {
            View::Loading | View::Cancelling => {}
            View::Edit => {
                let go = if real { "Preparar SMMP20001" } else { "Simular preparo de SMMP20001" };
                if button(ui, go, WINE, WHITE, 18., error.is_none() && app.reports.is_some()).clicked() {
                    app.start(&ctx);
                }
                if let (Some(i), true) = (error, app.reports.is_some()) {
                    if quiet(ui, "Corrigir") {
                        (app.tab, app.goto) = (if i == 4 { 2 } else { 0 }, Some(i));
                    }
                }
            }
            View::Running => {
                if button(ui, "Cancelar", WINE, WHITE, 16., true).clicked() {
                    app.ask(Popup::Cancel);
                }
                app.details_button(ui);
            }
            View::Done => {
                if !app.simulated && button(ui, "Abrir pasta", WINE, WHITE, 16., true).clicked() {
                    app.open(app.paths.out.as_ref().map(|o| o.join(TITLE)));
                }
                if quiet(ui, "Preparar outra") {
                    app.back(&ctx);
                }
                app.details_button(ui);
            }
            View::Failed | View::Cancelled => {
                if button(ui, "Tentar de novo", WINE, WHITE, 16., true).clicked() {
                    app.fail = false;
                    app.start(&ctx);
                }
                if quiet(ui, "Voltar") {
                    app.back(&ctx);
                }
                if app.view == View::Failed && !app.simulated && quiet(ui, "Abrir log") {
                    app.open(app.config.as_ref().map(|c| c.join("ultimo-preparo.log")));
                }
                app.details_button(ui);
            }
        };
        let words = |ui: &mut Ui| {
            match m {
                Some(m) => mark(ui, m, 36.),
                None => _ = ui.add(egui::Spinner::new().size(32.).color(WINE)),
            }
            ui.vertical(|ui| {
                ui.spacing_mut().item_spacing.y = 1.;
                ui.label(text(title.as_str(), 17., m.map_or(INK, Mark::ink)));
                ui.add(egui::Label::new(text(about.as_str(), 14., SOFT)).truncate()).on_hover_text(about.as_str());
            });
        };
        if ui.available_width() > 760. {
            ui.horizontal(|ui| {
                ui.set_height(44.);
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    actions(self, ui);
                    ui.with_layout(Layout::left_to_right(Align::Center), words);
                });
            });
        } else {
            ui.horizontal(words);
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| actions(self, ui));
        }
    }

    fn details_button(&mut self, ui: &mut Ui) {
        if quiet(ui, if self.details { "Ocultar detalhes" } else { "Detalhes" }) {
            self.details = !self.details;
        }
    }

    fn ask(&mut self, p: Popup) {
        (self.popup, self.popup_new) = (Some(p), true);
    }

    fn question(&mut self, ctx: &egui::Context) {
        let Some(popup) = self.popup else { return };
        let (title, about, yes) = match (popup, self.real()) {
            (Popup::Clean, true) => ("Refazer tudo do zero?", "O próximo preparo apaga os arquivos de trabalho do builder e refaz tudo, o que demora mais. Seus dumps, chaves, firmware e a SMMP20001 não são apagados.", "Refazer do zero"),
            (Popup::Clean, false) => ("Simular um preparo do zero?", "Nenhum arquivo será apagado.", "Simular do zero"),
            (Popup::Cancel, true) => ("Cancelar o preparo?", "O que já ficou pronto será aproveitado na próxima vez.", "Cancelar o preparo"),
            (Popup::Cancel, false) => ("Cancelar a simulação?", "Suas escolhas serão mantidas.", "Cancelar a simulação"),
            (Popup::Exit, _) => ("Cancelar e fechar?", "Há um preparo em andamento. O que já ficou pronto será aproveitado na próxima vez.", "Cancelar e fechar"),
        };
        let mut answer = None;
        let screen = ctx.screen_rect();
        egui::Area::new("shade".into()).order(egui::Order::Middle).fixed_pos(screen.min).show(ctx, |ui| {
            ui.painter().rect_filled(screen, 0., Color32::from_rgba_unmultiplied(21, 21, 49, 160));
            ui.allocate_rect(screen, egui::Sense::click());
        });
        egui::Area::new("question".into()).order(egui::Order::Foreground).anchor(egui::Align2::CENTER_CENTER, Vec2::ZERO).show(ctx, |ui| {
            egui::Frame::none().fill(GOLD).rounding(20.).inner_margin(24.).show(ui, |ui| {
                ui.set_width(440.);
                ui.label(text(title, 23., INK));
                ui.label(text(about, 16., INK));
                ui.add_space(8.);
                ui.horizontal_wrapped(|ui| {
                    let no = button(ui, "Voltar", NAVY, WHITE, 16., true);
                    if self.popup_new {
                        no.request_focus();
                        self.popup_new = false;
                    }
                    if no.clicked() {
                        answer = Some(false);
                    }
                    if button(ui, yes, WINE, WHITE, 16., true).clicked() {
                        answer = Some(true);
                    }
                });
            });
        });
        if ctx.input(|i| i.key_pressed(egui::Key::Escape)) {
            answer = Some(false);
        }
        let Some(yes) = answer else { return };
        self.popup = None;
        if yes {
            match popup {
                Popup::Clean => self.clean = true,
                Popup::Cancel => self.cancel(),
                Popup::Exit => {
                    self.leaving = true;
                    self.cancel();
                }
            }
        }
    }
}

/// A sentence set apart by a gold edge.
fn note(ui: &mut Ui, message: &str) {
    let r = egui::Frame::none().fill(Color32::from_rgb(255, 249, 223)).rounding(6.).inner_margin(egui::Margin { left: 17., right: 14., top: 9., bottom: 9. }).show(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.label(text(message, 15., SOFT));
    });
    let mut edge = r.response.rect;
    edge.set_width(5.);
    ui.painter().rect_filled(edge, 3., Color32::from_rgb(239, 169, 12));
    ui.add_space(8.);
}

impl eframe::App for App {
    fn clear_color(&self, _: &egui::Visuals) -> [f32; 4] {
        BODY.to_normalized_gamma_f32()
    }

    fn update(&mut self, ctx: &egui::Context, frame: &mut eframe::Frame) {
        #[cfg(feature = "captura")]
        if let Some(mut c) = self.capture.take() {
            c.frame(self, ctx);
            self.capture = Some(c);
        }
        self.poll_checks();
        self.poll_build(ctx);
        self.online.poll();

        let busy = self.runner.is_some();
        if ctx.input(|i| i.viewport().close_requested()) && busy {
            ctx.send_viewport_cmd(egui::ViewportCommand::CancelClose);
            if self.view == View::Running {
                self.ask(Popup::Exit);
            }
        }
        // (a file being put on the console is not left halfway: the window closes when it is done)
        if ctx.input(|i| i.viewport().close_requested()) && !busy && self.online.sending() {
            ctx.send_viewport_cmd(egui::ViewportCommand::CancelClose);
            self.leaving = true;
        }
        if self.leaving && !busy && !self.online.sending() {
            ctx.send_viewport_cmd(egui::ViewportCommand::Close);
        }
        if self.view == View::Edit && self.popup.is_none() {
            let dropped: Vec<PathBuf> = ctx.input(|i| i.raw.dropped_files.iter().filter_map(|f| f.path.clone()).collect());
            if !dropped.is_empty() {
                self.tab = 0;
                self.add_game(dropped, ctx);
            }
        }

        let free = self.popup.is_none();
        let band = |fill, x, y| egui::Frame::none().fill(fill).inner_margin(egui::Margin::symmetric(x, y));
        egui::TopBottomPanel::top("header").show_separator_line(false).frame(band(GOLD, 26., 16.)).show(ctx, |ui| {
            squares(ui, ui.max_rect().expand2(vec2(26., 16.)));
            ui.add_enabled_ui(free, |ui| self.header(ui));
        });
        egui::TopBottomPanel::bottom("footer").frame(band(Color32::from_rgb(255, 253, 247), 26., 14.)).show(ctx, |ui| {
            ui.add_enabled_ui(free, |ui| self.footer(ui));
        });
        egui::CentralPanel::default().frame(band(BODY, 0., 0.)).show(ctx, |ui| {
            if self.view == View::Loading {
                ui.vertical_centered(|ui| {
                    ui.add_space((ui.available_height() / 2. - 90.).max(0.));
                    ui.add(egui::Image::new((self.badge.id(), Vec2::splat(90.))));
                    ui.label(text("Conferindo as pastas do projeto…", 21., INK));
                    ui.add(egui::Spinner::new().size(30.).color(WINE));
                });
                return;
            }
            let page = (self.view == View::Edit, self.tab);
            egui::ScrollArea::vertical().id_salt(page).auto_shrink([false, false]).show(ui, |ui| {
                egui::Frame::none().inner_margin(egui::Margin { left: 26., right: 22., top: 22., bottom: 18. }).show(ui, |ui| {
                    ui.add_enabled_ui(free, |ui| if self.view == View::Edit { self.edit(ui, frame) } else { self.running(ui) });
                });
            });
        });
        self.question(ctx);
    }
}

fn main() -> eframe::Result<()> {
    let icon = image::load_from_memory(include_bytes!("../assets/Settings.png")).expect("the icon in this program").into_rgba8();
    let icon = egui::IconData { width: icon.width(), height: icon.height(), rgba: icon.into_raw() };
    let viewport = egui::ViewportBuilder::default().with_inner_size(vec2(1100., 780.)).with_min_inner_size(vec2(620., 540.)).with_icon(icon);
    eframe::run_native("SMM2 para PS5", eframe::NativeOptions { viewport, centered: true, ..Default::default() }, Box::new(|cc| Ok(Box::new(App::new(cc)))))
}
