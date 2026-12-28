// The "Online" tab: which service, its fields, a test from this PC and the sending to the PS5, both only when asked
// (ps5/windows/online.py does them). The tokens live in this window alone: never saved, logged or put in the package.
use crate::{backend::Project, ui::*};
use eframe::egui::{self, Ui};
use rfd::FileDialog;
use serde_json::{json, Value};
use std::{path::Path, sync::mpsc};

const SERVICES: [(&str, &str, &str); 3] = [
    ("ocw", "OpenCourse World", "Course World com fases da comunidade. Precisa do domínio e do token da sua conta em opencourse.world."),
    ("nextendo", "Nextendo Network", "Course World e multiplayer pela internet, co-op e versus. A conta é ligada depois, no menu do jogo."),
    ("server", "Servidor próprio", "Fases do seu servidor, na sua rede. Sem multiplayer pela internet."),
];

#[derive(Default)]
pub struct Online {
    service: usize,
    /// domain, address (optional)
    ocw: [String; 2],
    ocw_token: String,
    server: String,
    server_token: String,
    ps5: String,
    said: Vec<(Mark, String)>,
    /// what is under way: its lines, and None at its end
    running: Option<mpsc::Receiver<Option<(Mark, String)>>>,
    sending: bool,
}

/// One line of online.py.
fn parse(line: &str) -> Option<(Mark, String)> {
    let v: Value = serde_json::from_str(line).ok()?;
    let m = match v["state"].as_str()? {
        "ok" => Mark::Ok,
        "warning" => Mark::Warning,
        _ => Mark::Error,
    };
    Some((m, v["text"].as_str()?.into()))
}

impl Online {
    /// The choices of last time, without the tokens.
    pub fn load(v: &Value) -> Self {
        let one = |k: &str| v[k].as_str().unwrap_or_default().to_string();
        Self {
            service: SERVICES.iter().position(|s| v["service"] == s.0).unwrap_or(0),
            ocw: [one("domain"), one("ip")],
            server: one("server"),
            ps5: one("ps5"),
            ..Default::default()
        }
    }

    pub fn save(&self) -> Value {
        json!({"service": SERVICES[self.service].0, "domain": self.ocw[0], "ip": self.ocw[1], "server": self.server, "ps5": self.ps5})
    }

    fn request(&self, action: &str) -> Value {
        let mut r = self.save();
        r["action"] = action.into();
        match self.service {
            0 => r["token"] = self.ocw_token.as_str().into(),
            2 => r["server_token"] = self.server_token.as_str().into(),
            _ => {}
        }
        r
    }

    fn import(&mut self, file: &Path) {
        let read = std::fs::metadata(file).ok().filter(|m| m.len() < 2048).and_then(|_| std::fs::read_to_string(file).ok());
        let v: Value = read.and_then(|t| serde_json::from_str(t.trim_start_matches('\u{feff}')).ok()).unwrap_or_default();
        self.said = match v["token"].as_str() {
            Some(token) => {
                let one = |k: &str| v[k].as_str().unwrap_or_default().to_string();
                (self.ocw, self.ocw_token) = ([one("domain"), one("ip")], token.into());
                vec![(Mark::Ok, "Arquivo importado. Use Testar conexão para conferir.".into())]
            }
            None => vec![(Mark::Error, "Este arquivo não é um ocw-config.json do OpenCourse World.".into())],
        };
    }

    fn start(&mut self, project: &Project, action: &str, ctx: &egui::Context) {
        let (tx, rx) = mpsc::channel();
        let (project, request, ctx) = (project.clone(), self.request(action).to_string(), ctx.clone());
        std::thread::spawn(move || {
            let mut any = false;
            let ran = project.online(&request, |line| {
                if let Some(l) = parse(line) {
                    any = true;
                    let _ = tx.send(Some(l));
                    ctx.request_repaint();
                }
            });
            if ran.is_err() || !any {
                let _ = tx.send(Some((Mark::Error, "Não foi possível iniciar o teste. Confira a pasta builder do projeto.".into())));
            }
            let _ = tx.send(None);
            ctx.request_repaint();
        });
        (self.said, self.sending, self.running) = (vec![], action == "send", Some(rx));
    }

    pub fn poll(&mut self) {
        let Some(rx) = &self.running else { return };
        loop {
            match rx.try_recv() {
                Ok(Some(line)) => self.said.push(line),
                Ok(None) | Err(mpsc::TryRecvError::Disconnected) => return self.running = None,
                Err(mpsc::TryRecvError::Empty) => return,
            }
        }
    }

    /// Something is being written on the console: the window waits for it.
    pub fn sending(&self) -> bool {
        self.sending && self.running.is_some()
    }

    /// The tab. True when a choice to keep was changed.
    pub fn show(&mut self, ui: &mut Ui, project: Option<&Project>, frame: &eframe::Frame) -> bool {
        let before = self.request("");
        let free = self.running.is_none();
        let mut import = None;
        panel(ui, 18., |ui| {
            heading(ui, 7, "Serviço online", "Opcional");
            ui.add_enabled_ui(free, |ui| {
                for (i, (_, name, about)) in SERVICES.iter().enumerate() {
                    if choice(ui, self.service == i, name, about) {
                        self.service = i;
                    }
                }
                ui.add_space(4.);
                match self.service {
                    0 => {
                        input(ui, "Domínio", &mut self.ocw[0], "server.opencourse.world", false);
                        input(ui, "Token", &mut self.ocw_token, "22 caracteres", true);
                        input(ui, "IP (só para servidor particular)", &mut self.ocw[1], "Deixe vazio", false);
                        if quiet(ui, "Importar ocw-config.json") {
                            import = FileDialog::new().set_parent(frame).set_title("Escolha o ocw-config.json").add_filter("Configuração do OpenCourse World", &["json"]).pick_file();
                        }
                    }
                    2 => {
                        input(ui, "Endereço", &mut self.server, "http://192.168.1.20:8080", false);
                        input(ui, "Token (se o servidor pedir)", &mut self.server_token, "", true);
                    }
                    _ => {}
                }
            });
        });
        ui.add_space(14.);
        let mut action = None;
        panel(ui, 18., |ui| {
            heading(ui, 8, "Testar e enviar", "");
            ui.add_enabled_ui(free, |ui| input(ui, "Endereço do PS5 na rede", &mut self.ps5, "192.168.1.50", false));
            let ready = free && project.is_some();
            ui.horizontal_wrapped(|ui| {
                if button(ui, "Testar conexão", NAVY, WHITE, 15., ready).clicked() {
                    action = Some("test");
                }
                if button(ui, "Enviar ao PS5", WINE, WHITE, 15., ready && !self.ps5.trim().is_empty()).clicked() {
                    action = Some("send");
                }
            });
            if project.is_none() {
                status(ui, Some(Mark::Warning), "Na simulação, o teste e o envio ficam desligados.");
            }
            for (m, line) in &self.said {
                status(ui, Some(*m), line);
            }
            if !free {
                status(ui, None, if self.sending { "Enviando ao PS5…" } else { "Testando…" });
            }
            ui.vertical(|ui| {
                ui.label(text("O teste é feito deste PC. O envio usa o FTP do console, que não é criptografado: use só na rede de casa e com o jogo fechado. Só as opções online mudam, e as anteriores ficam guardadas no PS5.", 14., SOFT));
                ui.label(text("Os tokens não são salvos pelo builder nem vão para a pasta SMMP20001.", 14., SOFT));
            });
        });
        // (what was said was about the fields as they were)
        if self.request("") != before {
            self.said.clear();
        }
        if let Some(file) = import {
            self.import(&file);
        }
        if let (Some(a), Some(p)) = (action, project) {
            self.start(p, a, ui.ctx());
        }
        let mut old = before;
        for k in ["action", "token", "server_token"] {
            old.as_object_mut().unwrap().remove(k);
        }
        self.save() != old
    }

    #[cfg(feature = "captura")]
    pub fn sample(service: usize, bad: bool) -> Self {
        let said = if bad {
            vec![(Mark::Ok, "server.opencourse.world respondeu.".into()), (Mark::Ok, "Conexão segura, com certificado válido.".into()),
                 (Mark::Error, "O servidor recusou o token. Copie de novo em opencourse.world.".into())]
        } else {
            vec![]
        };
        Self { service, ocw: ["server.opencourse.world".into(), String::new()], ocw_token: "x".repeat(22), ps5: "192.168.1.50".into(), said, ..Default::default() }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::check::tests::Temp;

    #[test]
    fn tokens_are_asked_for_but_never_kept() {
        let t = Temp::new();
        let mut o = Online::default();
        o.import(&t.file("ocw-config.json", b"\xef\xbb\xbf{\"domain\":\"d.org\",\"token\":\"SEGREDO\",\"ip\":\"10.0.0.5\"}"));
        o.server_token = "OUTRO".into();
        assert_eq!(o.request("test")["token"], "SEGREDO");
        assert!(o.request("test").get("server_token").is_none(), "only the chosen service's token goes");
        let kept = o.save().to_string();
        assert!(!kept.contains("SEGREDO") && !kept.contains("OUTRO") && kept.contains("d.org"));
        let back = Online::load(&o.save());
        assert_eq!((back.ocw, back.ocw_token), (["d.org".to_string(), "10.0.0.5".into()], String::new()));
        o.service = 2;
        assert_eq!((o.request("send")["server_token"].as_str(), o.request("send").get("token")), (Some("OUTRO"), None));
    }

    #[test]
    fn a_wrong_file_changes_nothing() {
        let t = Temp::new();
        let mut o = Online::sample_for_test();
        o.import(&t.file("x.json", b"{\"a\":1}"));
        assert!(o.ocw_token == "antes" && o.said[0].0 == Mark::Error);
    }

    #[test]
    fn lines() {
        assert!(parse("{\"state\":\"ok\",\"text\":\"a\"}") == Some((Mark::Ok, "a".into())));
        assert!(parse("ruído").is_none() && parse("{}").is_none());
    }

    impl Online {
        fn sample_for_test() -> Self {
            Self { ocw_token: "antes".into(), ..Default::default() }
        }
    }
}
