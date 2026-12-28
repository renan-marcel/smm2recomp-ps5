// The look (the PS5 settings menu's) and the few widgets egui doesn't have. No state of the application.
use crate::check::State;
use eframe::egui::{self, epaint::PathShape, pos2, vec2, Align, Align2, Color32, FontId, Rect, Response, RichText, Sense, Stroke, Ui, Vec2};
use std::path::Path;

pub const GOLD: Color32 = Color32::from_rgb(255, 206, 13);
pub const INK: Color32 = Color32::from_rgb(66, 31, 36);
pub const SOFT: Color32 = Color32::from_rgb(98, 88, 91);
pub const WINE: Color32 = Color32::from_rgb(96, 29, 34);
pub const NAVY: Color32 = Color32::from_rgb(41, 41, 68);
pub const BODY: Color32 = Color32::from_rgb(235, 233, 223);
pub const FIELD: Color32 = Color32::from_rgb(244, 243, 237);
pub const GREEN: Color32 = Color32::from_rgb(19, 98, 70);
pub const AMBER: Color32 = Color32::from_rgb(128, 76, 8);
pub const RED: Color32 = Color32::from_rgb(164, 40, 30);
pub const FOCUS: Color32 = Color32::from_rgb(23, 101, 189);
pub const WHITE: Color32 = Color32::WHITE;

/// What a mark says: a check's state, or a step's.
#[derive(Clone, Copy, PartialEq)]
pub enum Mark {
    Ok,
    Warning,
    Error,
    Idle,
    Later,
    Now,
}
impl From<State> for Mark {
    fn from(s: State) -> Self {
        match s {
            State::Ok => Mark::Ok,
            State::Warning => Mark::Warning,
            State::Error => Mark::Error,
            State::Optional => Mark::Idle,
        }
    }
}
impl Mark {
    pub fn ink(self) -> Color32 {
        match self {
            Mark::Ok => GREEN,
            Mark::Warning => AMBER,
            Mark::Error => RED,
            Mark::Idle | Mark::Later => SOFT,
            Mark::Now => WINE,
        }
    }
}

pub fn style(ctx: &egui::Context) {
    let mut fonts = egui::FontDefinitions::default();
    let nunito = include_bytes!("../../../../third_party/fonts/Nunito/Nunito-Bold.ttf");
    fonts.font_data.insert("Nunito".into(), egui::FontData::from_static(nunito));
    fonts.families.get_mut(&egui::FontFamily::Proportional).unwrap().insert(0, "Nunito".into());
    ctx.set_fonts(fonts);
    let mut v = egui::Visuals::light();
    v.override_text_color = Some(INK);
    v.selection.bg_fill = GOLD;
    v.selection.stroke = Stroke::new(1_f32, INK);
    v.hyperlink_color = WINE;
    // (the scroll bar: its rail and its handle)
    v.extreme_bg_color = Color32::from_rgb(222, 218, 205);
    v.widgets.inactive.bg_fill = Color32::from_rgb(150, 138, 130);
    v.widgets.hovered.bg_fill = SOFT;
    v.widgets.active.bg_fill = WINE;
    // (one look, whatever Windows' own theme is)
    ctx.set_theme(egui::Theme::Light);
    ctx.all_styles_mut(|s| {
        s.visuals = v.clone();
        s.spacing.item_spacing = vec2(10., 10.);
        s.spacing.scroll = egui::style::ScrollStyle::solid();
        for (kind, size) in [(egui::TextStyle::Body, 15.), (egui::TextStyle::Button, 15.), (egui::TextStyle::Monospace, 13.)] {
            s.text_styles.get_mut(&kind).unwrap().size = size;
        }
    });
}

pub fn text(s: impl Into<String>, size: f32, color: Color32) -> RichText {
    RichText::new(s).size(size).color(color)
}

/// The ring of what the keyboard is on.
fn ring(ui: &Ui, r: &Response, rounding: f32) {
    if r.has_focus() {
        ui.painter().rect_stroke(r.rect.expand(3.), rounding + 3., Stroke::new(3_f32, FOCUS));
    }
}

pub fn button(ui: &mut Ui, label: &str, fill: Color32, ink: Color32, size: f32, enabled: bool) -> Response {
    let font = FontId::proportional(size);
    let galley = ui.painter().layout_no_wrap(label.to_string(), font, ink);
    let want = galley.size() + vec2(size * 1.9, size * 1.1);
    let (rect, r) = ui.allocate_exact_size(want, if enabled { Sense::click() } else { Sense::hover() });
    r.widget_info(|| egui::WidgetInfo::labeled(egui::WidgetType::Button, enabled, label));
    if ui.is_rect_visible(rect) {
        let pressed = r.is_pointer_button_down_on();
        let (fill, ink) = match () {
            _ if !enabled => (fill.lerp_to_gamma(BODY, 0.6), ink),
            _ if r.hovered() => (fill.lerp_to_gamma(Color32::BLACK, 0.08), ink),
            _ => (fill, ink),
        };
        let face = rect.translate(vec2(0., if pressed { 2. } else { 0. }));
        if enabled && !pressed {
            ui.painter().rect_filled(rect.translate(vec2(0., 3.)), 10., Color32::from_black_alpha(45));
        }
        ui.painter().rect_filled(face, 10., fill);
        ui.painter().galley_with_override_text_color(face.center() - galley.size() / 2., galley, ink);
    }
    ring(ui, &r, 10.);
    if enabled {
        r.on_hover_cursor(egui::CursorIcon::PointingHand)
    } else {
        r
    }
}

pub fn navy(ui: &mut Ui, label: &str) -> bool {
    button(ui, label, NAVY, WHITE, 15., true).clicked()
}
pub fn quiet(ui: &mut Ui, label: &str) -> bool {
    button(ui, label, Color32::from_rgb(243, 240, 233), INK, 15., true).clicked()
}

pub fn tab(ui: &mut Ui, label: &str, width: f32, selected: bool) -> bool {
    let (rect, r) = ui.allocate_exact_size(vec2(width, 46.), Sense::click());
    r.widget_info(|| egui::WidgetInfo::selected(egui::WidgetType::SelectableLabel, true, selected, label));
    let (mut fill, ink) = if selected { (WINE, WHITE) } else { (WHITE, INK) };
    if r.hovered() && !selected {
        fill = fill.lerp_to_gamma(Color32::BLACK, 0.06);
    }
    let p = ui.painter();
    p.rect_filled(rect.translate(vec2(0., 4.)), 12., Color32::from_rgba_unmultiplied(123, 70, 14, 74));
    p.rect_filled(rect, 12., fill);
    if selected {
        let c = rect.center_bottom();
        p.add(PathShape::convex_polygon(vec![c + vec2(-11., -1.), c + vec2(11., -1.), c + vec2(0., 11.)], WINE, Stroke::NONE));
    }
    p.text(rect.center(), Align2::CENTER_CENTER, label, FontId::proportional(if width < 120. { 13.5 } else if width < 150. { 15. } else { 18. }), ink);
    ring(ui, &r, 12.);
    r.clicked()
}

pub fn panel<R>(ui: &mut Ui, margin: f32, add: impl FnOnce(&mut Ui) -> R) -> egui::InnerResponse<R> {
    let shadow = egui::epaint::Shadow { offset: vec2(0., 4.), blur: 3., spread: 0., color: Color32::from_rgb(201, 197, 184) };
    egui::Frame::none().fill(WHITE).rounding(16.).shadow(shadow).inner_margin(margin).show(ui, |ui| {
        ui.set_width(ui.available_width());
        add(ui)
    })
}

/// The number in gold, the title and what is said at the right end.
pub fn heading(ui: &mut Ui, number: u8, title: &str, aside: &str) {
    ui.horizontal(|ui| {
        let (rect, _) = ui.allocate_exact_size(Vec2::splat(38.), Sense::hover());
        ui.painter().rect_filled(rect, 10., GOLD);
        ui.painter().text(rect.center(), Align2::CENTER_CENTER, format!("{number:02}"), FontId::proportional(18.), WINE);
        let right = if aside.is_empty() { 0. } else { 76. };
        let width = ui.available_width() - right;
        ui.allocate_ui_with_layout(vec2(width, 38.), egui::Layout::left_to_right(Align::Center), |ui| {
            ui.set_width(width);
            ui.add(egui::Label::new(text(title, 19., INK)).truncate());
        });
        if !aside.is_empty() {
            ui.label(text(aside, 14., SOFT));
        }
    });
}

pub fn mark(ui: &mut Ui, m: Mark, size: f32) {
    let (rect, _) = ui.allocate_exact_size(Vec2::splat(size), Sense::hover());
    paint_mark(ui, m, rect);
}

fn paint_mark(ui: &Ui, m: Mark, rect: Rect) {
    let (c, r) = (rect.center(), rect.width() / 2.);
    let back = match m {
        Mark::Ok => Color32::from_rgb(217, 243, 231),
        Mark::Warning => Color32::from_rgb(255, 240, 184),
        Mark::Error => Color32::from_rgb(255, 223, 215),
        Mark::Idle | Mark::Later => Color32::from_rgb(227, 225, 219),
        Mark::Now => GOLD,
    };
    let p = ui.painter();
    p.circle_filled(c, r, back);
    let pen = Stroke::new((r * 0.2).max(2.), m.ink());
    let at = |x: f32, y: f32| c + vec2(x, y) * r;
    match m {
        Mark::Ok => _ = p.add(PathShape::line(vec![at(-0.42, 0.02), at(-0.1, 0.34), at(0.44, -0.32)], pen)),
        Mark::Warning => {
            p.line_segment([at(0., -0.5), at(0., 0.12)], pen);
            p.circle_filled(at(0., 0.45), pen.width * 0.62, pen.color);
        }
        Mark::Error => {
            p.line_segment([at(-0.33, -0.33), at(0.33, 0.33)], pen);
            p.line_segment([at(0.33, -0.33), at(-0.33, 0.33)], pen);
        }
        Mark::Idle => _ = p.line_segment([at(-0.35, 0.), at(0.35, 0.)], pen),
        Mark::Later => _ = p.circle_filled(c, r * 0.55, WHITE),
        Mark::Now => _ = p.add(PathShape::convex_polygon(vec![at(-0.25, -0.42), at(0.48, 0.), at(-0.25, 0.42)], pen.color, Stroke::NONE)),
    }
}

/// A mark (or a spinner: being checked) and its sentence.
pub fn status(ui: &mut Ui, m: Option<Mark>, message: &str) {
    ui.horizontal_top(|ui| {
        match m {
            Some(m) => mark(ui, m, 22.),
            None => _ = ui.add(egui::Spinner::new().size(22.).color(WINE)),
        }
        ui.vertical(|ui| {
            ui.add_space(1.);
            ui.add(egui::Label::new(text(message, 14.5, m.map_or(SOFT, Mark::ink))).wrap());
        });
    });
}

/// The text, its middle left out when it doesn't fit.
pub fn shorten(full: &str, fits: impl Fn(&str) -> bool) -> String {
    if fits(full) {
        return full.into();
    }
    let chars: Vec<char> = full.chars().collect();
    let cut = |keep: usize| {
        let head = keep / 3; // (the end of a path says the most)
        chars[..head].iter().chain(&['…']).chain(&chars[chars.len() - (keep - head)..]).collect::<String>()
    };
    let (mut low, mut high) = (0, chars.len().saturating_sub(1));
    while low < high {
        let middle = (low + high).div_ceil(2);
        if fits(&cut(middle)) {
            low = middle;
        } else {
            high = middle - 1;
        }
    }
    cut(low)
}

/// A path in its field: shortened, whole while the mouse or the keyboard is on it.
pub fn path_field(ui: &mut Ui, path: Option<&Path>, width: f32) {
    let full = path.map(|p| p.display().to_string());
    let shown = full.as_deref().unwrap_or("Nada escolhido");
    let font = FontId::proportional(14.);
    let fits = |s: &str| ui.fonts(|f| f.layout_no_wrap(s.into(), font.clone(), INK).size().x) <= width - 22.;
    let short = shorten(shown, fits);
    let (rect, r) = ui.allocate_exact_size(vec2(width, 34.), if full.is_some() { Sense::click() } else { Sense::hover() });
    r.widget_info(|| egui::WidgetInfo::labeled(egui::WidgetType::Label, true, shown));
    ui.painter().rect_filled(rect, 9., FIELD);
    ui.painter().text(pos2(rect.left() + 11., rect.center().y), Align2::LEFT_CENTER, &short, font, if full.is_some() { INK } else { SOFT });
    ring(ui, &r, 9.);
    if let Some(full) = full.filter(|f| *f != short) {
        if r.has_focus() {
            egui::show_tooltip_at(ui.ctx(), ui.layer_id(), r.id.with("full"), rect.left_bottom() + vec2(0., 6.), |ui| ui.label(full));
        } else {
            r.on_hover_text(full);
        }
    }
}

/// A row that is a switch: true when it was changed.
pub fn switch(ui: &mut Ui, on: &mut bool, enabled: bool, label: &str, more: &str) -> bool {
    let mut changed = false;
    panel(ui, 15., |ui| {
        let words = ui.vertical(|ui| {
            ui.set_max_width(ui.available_width() - 66.);
            ui.spacing_mut().item_spacing.y = 4.;
            ui.add(egui::Label::new(text(label, 18., if enabled { INK } else { SOFT })).selectable(false).wrap());
            if !more.is_empty() {
                ui.add(egui::Label::new(text(more, 14., SOFT)).selectable(false).wrap());
            }
        });
        let mut row = words.response.rect;
        row.max.x = ui.max_rect().right();
        let knob = Rect::from_center_size(pos2(row.right() - 27., row.center().y), vec2(54., 30.));
        let r = ui.interact(row, ui.id().with(label), if enabled { Sense::click() } else { Sense::hover() });
        if r.clicked() {
            *on = !*on;
            changed = true;
        }
        r.widget_info(|| egui::WidgetInfo::selected(egui::WidgetType::Checkbox, enabled, *on, label));
        let t = ui.ctx().animate_bool(r.id, *on);
        let mut fill = Color32::from_rgb(119, 115, 132).lerp_to_gamma(Color32::from_rgb(25, 129, 85), t);
        if !enabled {
            fill = fill.lerp_to_gamma(WHITE, 0.55);
        }
        ui.painter().rect_filled(knob, 15., fill);
        ui.painter().circle_filled(pos2(egui::lerp(knob.left() + 15.0..=knob.right() - 15., t), knob.center().y), 11., WHITE);
        ring(ui, &r, 8.);
        if enabled {
            r.on_hover_cursor(egui::CursorIcon::PointingHand);
        }
    });
    changed
}

/// One of several: true when it was picked.
pub fn choice(ui: &mut Ui, on: bool, label: &str, more: &str) -> bool {
    let enabled = ui.is_enabled();
    let r = egui::Frame::none().fill(if on { Color32::from_rgb(255, 246, 209) } else { FIELD }).rounding(10.).inner_margin(egui::Margin { left: 46., right: 12., top: 9., bottom: 9. }).show(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.vertical(|ui| {
            ui.spacing_mut().item_spacing.y = 2.;
            ui.add(egui::Label::new(text(label, 16.5, INK)).selectable(false).wrap());
            ui.add(egui::Label::new(text(more, 14., SOFT)).selectable(false).wrap());
        });
    });
    let rect = r.response.rect;
    let r = ui.interact(rect, ui.id().with(label), Sense::click());
    r.widget_info(|| egui::WidgetInfo::selected(egui::WidgetType::RadioButton, enabled, on, label));
    let c = pos2(rect.left() + 24., rect.center().y);
    ui.painter().circle(c, 10., WHITE, Stroke::new(2_f32, if on { WINE } else { SOFT }));
    if on {
        ui.painter().circle_filled(c, 5.5, WINE);
    }
    ring(ui, &r, 10.);
    r.on_hover_cursor(egui::CursorIcon::PointingHand).clicked()
}

/// A line to type in, under its name; a secret one shows dots.
pub fn input(ui: &mut Ui, label: &str, value: &mut String, hint: &str, secret: bool) {
    ui.vertical(|ui| {
        ui.spacing_mut().item_spacing.y = 3.;
        let name = ui.label(text(label, 15., INK));
        ui.scope(|ui| {
            ui.visuals_mut().extreme_bg_color = FIELD;
            ui.visuals_mut().widgets.inactive.bg_stroke = Stroke::new(1_f32, Color32::from_rgb(190, 183, 172));
            ui.visuals_mut().selection.stroke = Stroke::new(3_f32, FOCUS);
            let edit = egui::TextEdit::singleline(value).id_salt(label).password(secret).char_limit(120).hint_text(text(hint, 14.5, SOFT)).font(FontId::proportional(14.5)).margin(egui::Margin::symmetric(11., 8.)).desired_width(ui.available_width().min(520.));
            ui.add(edit).labelled_by(name.id);
        });
    });
}

/// How far: the part done, or a band that goes by when nobody can tell.
pub fn bar(ui: &mut Ui, part: Option<f32>) {
    let (rect, r) = ui.allocate_exact_size(vec2(ui.available_width(), 14.), Sense::hover());
    r.widget_info(|| {
        let mut info = egui::WidgetInfo::new(egui::WidgetType::ProgressIndicator);
        info.value = part.map(|p| p as f64);
        info
    });
    ui.painter().rect_filled(rect, 7., Color32::from_rgb(230, 225, 215));
    let mut done = rect;
    match part {
        Some(p) => done.set_width((rect.width() * p).max(14.)),
        None => {
            let t = (ui.input(|i| i.time) * 0.6).fract() as f32;
            let width = rect.width() * 0.25;
            let left = rect.left() - width + (rect.width() + width) * t;
            done = Rect::from_x_y_ranges(left.max(rect.left())..=(left + width).min(rect.right()), rect.y_range());
            ui.ctx().request_repaint();
        }
    }
    ui.painter().rect_filled(done, 7., Color32::from_rgb(255, 199, 0));
}

/// How wide `button` makes itself.
pub fn button_width(ui: &Ui, label: &str, size: f32) -> f32 {
    ui.painter().layout_no_wrap(label.into(), FontId::proportional(size), INK).size().x + size * 1.9
}

/// The header's squares, on gold.
pub fn squares(ui: &Ui, rect: Rect) {
    let p = ui.painter().with_clip_rect(rect.intersect(ui.clip_rect()));
    let side = 27.;
    for y in 0..(rect.height() / side).ceil() as i32 {
        for x in 0..(rect.width() / side).ceil() as i32 {
            if (x + y) % 2 == 0 {
                let at = rect.left_top() + vec2(x as f32, y as f32) * side;
                p.rect_filled(Rect::from_min_size(at, Vec2::splat(side)), 0., Color32::from_rgb(255, 212, 42));
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::shorten;

    #[test]
    fn paths_are_cut_in_the_middle() {
        let path = "C:\\Usuários\\Alguém\\Jogos\\Nintendo\\Super Mario Maker 2 [ção].nsp";
        assert_eq!(shorten(path, |_| true), path);
        for room in 1..path.chars().count() {
            let s = shorten(path, |s| s.chars().count() <= room);
            assert!(s.chars().count() <= room && s.contains('…'), "{room}: {s}");
        }
        assert!(shorten(path, |s| s.chars().count() <= 30).ends_with("2 [ção].nsp"));
        assert_eq!(shorten("abc", |_| false), "…");
    }
}
