// What was chosen last time: paths, options and the online service (never its token), in %APPDATA%\smm2-ps5-builder\config.json. Never file contents.
use crate::check::Paths;
use serde_json::{json, Value};
use std::{fs, path::{Path, PathBuf}};

pub const DEFAULT_OPTIONS: [bool; 5] = [true, true, false, false, false];

pub fn folder() -> Option<PathBuf> {
    std::env::var_os("APPDATA").map(|a| PathBuf::from(a).join("smm2-ps5-builder"))
}

pub fn save(folder: &Path, p: &Paths, options: &[bool; 5], online: &Value) {
    let one = |p: &Option<PathBuf>| p.as_ref().and_then(|p| p.to_str().map(String::from));
    let data = json!({
        "game": p.game.iter().filter_map(|p| p.to_str()).collect::<Vec<_>>(),
        "keys": one(&p.keys), "firmware": one(&p.firmware), "smm1": one(&p.extra), "wiiu_keys": one(&p.wii_keys),
        "out": one(&p.out), "options": options, "online": online,
    });
    // (a choice not kept is asked again: nothing to stop for)
    let part = folder.join("config.json.novo");
    let _ = fs::create_dir_all(folder);
    if fs::write(&part, format!("{data:#}")).is_ok() {
        let _ = fs::rename(&part, folder.join("config.json"));
    }
}

/// The choices of last time that are still there, the options and the online choices.
pub fn load(folder: &Path) -> (Paths, [bool; 5], Value) {
    let data: Value = fs::read_to_string(folder.join("config.json")).ok().and_then(|t| serde_json::from_str(&t).ok()).unwrap_or_default();
    let there = |v: &Value| v.as_str().map(PathBuf::from).filter(|p| p.exists());
    let paths = Paths {
        game: data["game"].as_array().into_iter().flatten().filter_map(there).collect(),
        keys: there(&data["keys"]),
        firmware: there(&data["firmware"]),
        extra: there(&data["smm1"]),
        wii_keys: there(&data["wiiu_keys"]),
        out: there(&data["out"]),
    };
    let options = std::array::from_fn(|i| data["options"][i].as_bool().unwrap_or(DEFAULT_OPTIONS[i]));
    (paths, options, data["online"].clone())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::check::tests::Temp;

    #[test]
    fn choices_come_back_while_they_exist() {
        let t = Temp::new();
        let (a, b) = (t.file("jogo çã.nsp", b"x"), t.file("prod.keys", b"header_key = SEGREDO"));
        let p = Paths { game: vec![a.clone(), t.0.join("sumiu.nsp")], keys: Some(b.clone()), ..Default::default() };
        let dir = t.0.join("cfg");
        save(&dir, &p, &[false, true, false, false, false], &json!({"ps5": "10.0.0.9"}));
        let (q, o, online) = load(&dir);
        assert_eq!((q.game, q.keys, q.out), (vec![a], Some(b), None));
        assert_eq!(online["ps5"], "10.0.0.9");
        assert_eq!(o, [false, true, false, false, false]);
        assert!(!fs::read_to_string(dir.join("config.json")).unwrap().contains("SEGREDO"));
        fs::write(dir.join("config.json"), "{quebrado").unwrap();
        assert_eq!(load(&dir).1, DEFAULT_OPTIONS);
    }
}
