// --captura <pasta>: every screen as a PNG, at several sizes and scales, then the window closes (development; built
// only with --features captura). Nothing is built, and the player's settings are neither read nor written.
use crate::{check::{Report, State}, events::Event, sim, App, Popup, Runner, View};
use eframe::egui::{self, vec2, Vec2};
use std::{path::PathBuf, time::{Duration, Instant}};

type Scene = (&'static str, Vec2, f32, fn(&mut App));
const FULL: Vec2 = vec2(1100., 780.);
const SMALL: Vec2 = vec2(620., 540.);

fn at(app: &mut App, view: View, step: usize, progress: Option<(f32, Option<(u32, u32)>)>) {
    (app.view, app.step, app.progress, app.took) = (view, Some(step), progress, Duration::from_secs(892));
    app.runner = matches!(view, View::Running | View::Cancelling).then(|| Runner::Simulated(sim::Sim::new(false, false)));
    app.log = vec!["[0 s] Conferir ferramentas e arquivos".into(), "    clang version 23".into(), "[2 s] Extrair o jogo 3.0.3".into()];
}

const SCENES: &[Scene] = &[
    ("01-abertura", FULL, 1., |a| a.view = View::Loading),
    ("02-arquivos", FULL, 1., |_| {}),
    ("03-opcoes", FULL, 1., |a| a.tab = 1),
    ("04-destino", FULL, 1., |a| a.tab = 2),
    ("05-do-zero", FULL, 1., |a| a.ask(Popup::Clean)),
    ("06-vazio", FULL, 1., |a| {
        (a.tab, a.popup) = (0, None);
        a.paths = Default::default();
        a.verify(&egui::Context::default());
    }),
    ("07-wux", FULL, 1., |a| {
        a.paths = crate::check::discover(&a.project.as_ref().unwrap().root);
        a.verify(&egui::Context::default());
    }),
    ("08-conferindo", FULL, 1., |a| a.reports = None),
    ("09-compilando", FULL, 1., |a| {
        a.verify(&egui::Context::default());
        at(a, View::Running, 5, Some((0.4537, Some((412, 908)))));
        a.left = Some(6);
        a.details = true;
    }),
    ("10-sem-medida", FULL, 1., |a| {
        at(a, View::Running, 6, None);
        a.details = false;
    }),
    ("11-cancelar", FULL, 1., |a| a.ask(Popup::Cancel)),
    ("12-cancelando", FULL, 1., |a| {
        at(a, View::Cancelling, 5, None);
        a.popup = None;
    }),
    ("13-cancelado", FULL, 1., |a| at(a, View::Cancelled, 5, None)),
    ("14-erro", FULL, 1., |a| {
        at(a, View::Failed, 2, None);
        a.error = Some("KEYS_OLD".into());
    }),
    ("15-pronto", FULL, 1., |a| at(a, View::Done, 7, None)),
    ("16-pequena-arquivos", SMALL, 1., |a| {
        (a.view, a.tab) = (View::Edit, 0);
        if let Some(r) = &mut a.reports {
            r.cards[2] = Report(State::Error, "Nenhum arquivo .nca nesta pasta.".into());
        }
    }),
    ("17-pequena-opcoes", SMALL, 1., |a| a.tab = 1),
    ("18-pequena-erro", SMALL, 1., |a| {
        at(a, View::Failed, 2, None);
        a.error = Some("KEYS_OLD".into());
    }),
    ("19-125", vec2(1100., 780.), 1.25, |a| (a.view, a.tab) = (View::Edit, 0)),
    ("20-150", vec2(1000., 640.), 1.5, |a| a.tab = 2),
    ("21-200", vec2(900., 500.), 2., |a| a.tab = 0),
    ("22-online", FULL, 1., |a| {
        (a.view, a.tab) = (View::Edit, 3);
        a.online = crate::online::Online::sample(0, true);
    }),
    ("23-online-nextendo", FULL, 1., |a| a.online = crate::online::Online::sample(1, false)),
    ("24-pequena-online", SMALL, 1., |a| a.online = crate::online::Online::sample(2, false)),
];

pub struct Capture {
    folder: PathBuf,
    scene: usize,
    set: bool,
    since: Instant,
    waiting: bool,
}

impl Capture {
    pub fn asked() -> Option<Self> {
        let mut a = std::env::args_os().skip(1);
        (a.next()? == "--captura").then(|| Self { folder: a.next().expect("--captura <pasta>").into(), scene: 0, set: false, since: Instant::now(), waiting: false })
    }

    pub fn frame(&mut self, app: &mut App, ctx: &egui::Context) {
        ctx.request_repaint();
        app.config = None;
        let shot = ctx.input(|i| i.events.iter().find_map(|e| if let egui::Event::Screenshot { image, .. } = e { Some(image.clone()) } else { None }));
        if let Some(s) = shot.filter(|_| self.waiting) {
            let rgba: Vec<u8> = s.pixels.iter().flat_map(|p| p.to_array()).collect();
            image::save_buffer(self.folder.join(format!("{}.png", SCENES[self.scene].0)), &rgba, s.width() as u32, s.height() as u32, image::ColorType::Rgba8).unwrap();
            (self.scene, self.set, self.waiting) = (self.scene + 1, false, false);
        }
        let Some((_, size, scale, set)) = SCENES.get(self.scene) else {
            app.runner = None;
            return ctx.send_viewport_cmd(egui::ViewportCommand::Close);
        };
        // (a made-up build must not go on by itself while it is photographed)
        if app.runner.is_some() {
            app.runner = Some(Runner::Simulated(sim::Sim::new(false, false)));
        }
        if !self.set {
            // (scenes after the first ones build on the real checks of this project)
            if self.scene == 1 && app.reports.is_none() {
                return;
            }
            set(app);
            ctx.set_pixels_per_point(*scale);
            ctx.send_viewport_cmd(egui::ViewportCommand::InnerSize(*size));
            (self.set, self.since) = (true, Instant::now());
        }
        let settled = Duration::from_millis(if matches!(self.scene, 0 | 7) { 60 } else { 700 });
        if !self.waiting && self.since.elapsed() > settled {
            self.waiting = true;
            ctx.send_viewport_cmd(egui::ViewportCommand::Screenshot);
        }
    }
}

/// The simulation's events would move the scenes on
pub fn still(events: Vec<Event>, capturing: bool) -> Vec<Event> {
    if capturing { vec![] } else { events }
}
