// The quick, read-only checks of what was chosen. No key is needed or kept, and no message holds file contents.
//
// What a game file is comes from its contents: an NSP / XCI lists its files by name in the clear, and those names are
// the title id (the ticket's) and the content ids games/smm2/versions.py knows. Version, hashes and keys are proved
// by the builder (games/smm2/setup.py, sysdata.py) when it opens the files.
use std::{
    fs::{self, File},
    io::{BufReader, Read, Seek, SeekFrom},
    path::{Path, PathBuf},
    sync::atomic::{AtomicBool, Ordering},
};

#[derive(Clone, Default, PartialEq, Debug)]
pub struct Paths {
    pub game: Vec<PathBuf>,
    pub keys: Option<PathBuf>,
    pub firmware: Option<PathBuf>,
    pub extra: Option<PathBuf>,
    pub wii_keys: Option<PathBuf>,
    pub out: Option<PathBuf>,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum State {
    Ok,
    Warning,
    Error,
    Optional,
}

#[derive(Clone, PartialEq, Debug)]
pub struct Report(pub State, pub String);

#[derive(Clone, PartialEq, Debug)]
pub struct Reports {
    /// The cards: game, Switch keys, firmware, SMM1, destination
    pub cards: [Report; 5],
    /// One a file or folder of the game, in the order chosen
    pub game: Vec<Report>,
    /// Of the Wii U disc: do its own key and the common key work? None: not tried
    pub disc: [Option<bool>; 2],
}

pub const TITLE: &str = "SMMP20001";
/// Free space a build from nothing needs (measured: its peak, rounded up). The builder has the exact account.
pub const PEAK_GB: f64 = 12.0;

// games/smm2/versions.py
const BASE_ID: &str = "01009b90006dc000";
const UPDATE_ID: &str = "01009b90006dc800";
const BASE_NCA: &str = "c929dda83a4cdb439bcd193074487476";
const UPDATE_NCA: &str = "1dbc3f023b82689f794610f48c15ae19";
const MAIN_303: [u8; 16] = [0xc2, 0xdc, 0x40, 0x5a, 0xc4, 0x14, 0xc3, 0x7c, 0x8b, 0x1c, 0x50, 0x21, 0x9c, 0x7a, 0x0f, 0x0c];
const MAIN_100: [u8; 15] = [0x3e, 0xbb, 0x1e, 0xb2, 0xff, 0xfb, 0x02, 0x9a, 0x8b, 0x87, 0x57, 0x9b, 0x96, 0x1a, 0x7b];

fn ok(s: impl Into<String>) -> Report {
    Report(State::Ok, s.into())
}
fn warn(s: impl Into<String>) -> Report {
    Report(State::Warning, s.into())
}
fn err(s: impl Into<String>) -> Report {
    Report(State::Error, s.into())
}

pub fn ext(p: &Path) -> String {
    p.extension().and_then(|s| s.to_str()).unwrap_or("").to_ascii_lowercase()
}

pub fn is_wux(p: Option<&Path>) -> bool {
    p.is_some_and(|p| ext(p) == "wux")
}

/// A symbolic link or a Windows junction: never followed, so no walk goes round in circles.
fn link(m: &fs::Metadata) -> bool {
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        m.file_attributes() & 0x400 != 0
    }
    #[cfg(not(windows))]
    {
        m.file_type().is_symlink()
    }
}

#[derive(Debug)]
enum Stop {
    Cancelled,
    Unreadable,
}

/// Every file and folder under root, `depth` levels down.
fn walk(root: &Path, depth: usize, cancel: &AtomicBool, mut visit: impl FnMut(&Path, &fs::Metadata)) -> Result<(), Stop> {
    let mut todo = vec![(root.to_path_buf(), depth)];
    let mut seen = 0usize;
    while let Some((p, depth)) = todo.pop() {
        seen += 1;
        if cancel.load(Ordering::Relaxed) {
            return Err(Stop::Cancelled);
        }
        if seen > 200_000 {
            return Err(Stop::Unreadable);
        }
        let m = fs::symlink_metadata(&p).map_err(|_| Stop::Unreadable)?;
        if link(&m) && p != root {
            continue;
        }
        visit(&p, &m);
        if p.is_dir() && depth > 0 {
            for entry in fs::read_dir(&p).map_err(|_| Stop::Unreadable)? {
                todo.push((entry.map_err(|_| Stop::Unreadable)?.path(), depth - 1));
            }
        }
    }
    Ok(())
}

// ---------------------------------------------------------------- the game's files

/// The names in a PFS0 (NSP; entry 0x18) or HFS0 (XCI partition; entry 0x40) and where each one's data is.
fn listing(f: &mut File, at: u64) -> Option<Vec<(String, u64)>> {
    let mut h = [0u8; 16];
    f.seek(SeekFrom::Start(at)).ok()?;
    f.read_exact(&mut h).ok()?;
    let (entry, name_at) = match &h[..4] {
        b"PFS0" => (0x18, 16),
        b"HFS0" => (0x40, 16),
        _ => return None,
    };
    let word = |b: &[u8], o: usize| u32::from_le_bytes(b[o..o + 4].try_into().unwrap()) as usize;
    let (count, names) = (word(&h, 4), word(&h, 8));
    if count > 4096 || names > 1 << 20 {
        return None;
    }
    let mut table = vec![0u8; count * entry + names];
    f.read_exact(&mut table).ok()?;
    let data = at + 16 + table.len() as u64;
    let (entries, names) = table.split_at(count * entry);
    entries
        .chunks(entry)
        .map(|e| {
            let name = names.get(word(e, name_at)..)?.split(|b| *b == 0).next()?;
            let offset = u64::from_le_bytes(e[..8].try_into().unwrap());
            Some((String::from_utf8_lossy(name).to_ascii_lowercase(), data.checked_add(offset)?))
        })
        .collect()
}

/// None: not that kind of file. An XCI's names are its secure partition's.
fn container_names(p: &Path) -> Option<Vec<String>> {
    let mut f = File::open(p).ok()?;
    let mut at = 0;
    if ext(p) == "xci" {
        let mut h = [0u8; 0x138];
        f.read_exact(&mut h).ok()?;
        if &h[0x100..0x104] != b"HEAD" {
            return None;
        }
        let root = listing(&mut f, u64::from_le_bytes(h[0x130..0x138].try_into().unwrap()))?;
        at = root.into_iter().find(|(n, _)| n == "secure")?.1;
    }
    Some(listing(&mut f, at)?.into_iter().map(|(n, _)| n).collect())
}

#[derive(Default, Clone, Copy, PartialEq, Debug)]
struct Found {
    base: bool,
    v303: bool,
    /// the update, its version not told
    update: bool,
    unknown: bool,
}

fn of_names(names: &[String]) -> (Found, bool) {
    let mut f = Found::default();
    let mut other = false;
    for n in names {
        if n.starts_with(UPDATE_NCA) {
            f.v303 = true;
        } else if n.starts_with(BASE_NCA) {
            f.base = true;
        } else if n.ends_with(".tik") || n.ends_with(".cert") {
            match n.get(..16) {
                Some(BASE_ID) => f.base = true,
                Some(UPDATE_ID) => f.update = true,
                _ => other = true,
            }
        }
    }
    let any = f.base || f.v303 || f.update;
    f.update &= !f.v303;
    f.unknown = !any && !other;
    (f, !any && other)
}

fn build_id(main: &Path) -> Option<[u8; 32]> {
    let mut h = [0u8; 0x60];
    File::open(main).ok()?.read_exact(&mut h).ok()?;
    (&h[..4] == b"NSO0").then(|| h[0x40..0x60].try_into().unwrap())
}

fn game_folder(p: &Path, cancel: &AtomicBool) -> Result<(Found, Report), Stop> {
    let (mut ids, mut romfs) = (vec![], 0);
    walk(p, 4, cancel, |d, m| {
        if !m.is_dir() {
            return;
        }
        if d.join("main.npdm").is_file() {
            ids.extend(build_id(&d.join("main")));
        }
        romfs += ["Pack", "System", "Layout"].iter().all(|n| d.join(n).is_dir()) as usize;
    })?;
    let mut f = Found { base: romfs > 0, ..Default::default() };
    f.v303 = ids.iter().any(|id| id.starts_with(&MAIN_303));
    Ok((f, if f.v303 && f.base {
        ok("Pasta com o jogo 3.0.3")
    } else if f.v303 {
        warn("Pasta com o código 3.0.3, sem os dados do jogo (RomFS)")
    } else if ids.iter().any(|id| id.starts_with(&MAIN_100)) {
        warn("Código do jogo 1.0.0: adicione também a 3.0.3")
    } else if !ids.is_empty() {
        err("O código nesta pasta é de outra versão ou de outro jogo.")
    } else if f.base {
        ok("Pasta com os dados do jogo (RomFS)")
    } else {
        err("Esta pasta não tem um jogo reconhecível.")
    }))
}

fn game_item(p: &Path, cancel: &AtomicBool) -> Result<(Found, Report), Stop> {
    let none = Found::default();
    if p.is_dir() {
        return match game_folder(p, cancel) {
            Err(Stop::Unreadable) => Ok((none, err("Não foi possível ler esta pasta."))),
            other => other,
        };
    }
    if !p.is_file() {
        return Ok((none, err("Arquivo não encontrado. Remova-o e escolha de novo.")));
    }
    let kind = ext(p).to_ascii_uppercase();
    Ok(match kind.as_str() {
        "NSZ" | "XCZ" => (none, err("Arquivo compactado: converta para NSP ou XCI antes.")),
        "NSP" | "XCI" => {
            let names = container_names(p);
            // (an XCI may keep its header elsewhere: the builder reads those)
            let Some(names) = names else {
                return Ok(if kind == "XCI" && fs::metadata(p).is_ok_and(|m| m.len() > 0) {
                    (Found { unknown: true, ..none }, warn("Será identificado no preparo (XCI)"))
                } else {
                    (none, err("Arquivo danificado, vazio ou de outro formato."))
                });
            };
            let (f, other) = of_names(&names);
            (f, match f {
                _ if other => err("Este arquivo é de outro jogo."),
                Found { base: true, v303: true, .. } => ok(format!("Jogo base e atualização 3.0.3 ({kind})")),
                Found { v303: true, .. } => ok(format!("Atualização 3.0.3 ({kind})")),
                Found { base: true, .. } => ok(format!("Jogo base ({kind})")),
                Found { update: true, .. } => warn(format!("Atualização ({kind}): a versão será conferida no preparo")),
                _ => warn(format!("Será identificado no preparo ({kind})")),
            })
        }
        _ => (none, err("Não é NSP, XCI nem pasta.")),
    })
}

fn game(src: &[PathBuf], cancel: &AtomicBool) -> Result<(Report, Vec<Report>), Stop> {
    if src.is_empty() {
        return Ok((err("Adicione o jogo base e a atualização 3.0.3."), vec![]));
    }
    let mut all = Found::default();
    let mut items = vec![];
    for p in src {
        let (f, report) = game_item(p, cancel)?;
        all.base |= f.base;
        all.v303 |= f.v303;
        all.update |= f.update;
        all.unknown |= f.unknown;
        items.push(report);
    }
    let whole = if items.iter().any(|r| r.0 == State::Error) {
        err("Corrija ou remova o arquivo indicado.")
    } else if all.base && all.v303 {
        ok("Jogo base e atualização 3.0.3 encontrados.")
    } else if all.unknown {
        warn("O preparo vai identificar o jogo e a versão.")
    } else if !all.base {
        err("Falta o jogo base.")
    } else if all.update {
        warn("O preparo vai conferir se a atualização é a 3.0.3.")
    } else {
        err("Falta a atualização 3.0.3.")
    };
    Ok((whole, items))
}

/// What "Adicionar" takes from one chosen path: a folder of NSP / XCI files gives those files (without the ones that
/// are plainly of another game), anything else stays as it is.
pub fn expand(p: &Path) -> Vec<PathBuf> {
    if !p.is_dir() {
        return vec![p.to_path_buf()];
    }
    let mut files = vec![];
    let _ = walk(p, 3, &AtomicBool::new(false), |f, m| {
        if m.is_file() && matches!(ext(f).as_str(), "nsp" | "xci") && !container_names(f).is_some_and(|n| of_names(&n).1) {
            files.push(f.to_path_buf());
        }
    });
    files.sort();
    if files.is_empty() {
        vec![p.to_path_buf()]
    } else {
        files
    }
}

pub fn same(a: &Path, b: &Path) -> bool {
    a == b || matches!((a.canonicalize(), b.canonicalize()), (Ok(a), Ok(b)) if a == b)
}

// ---------------------------------------------------------------- the system's

fn switch_keys(p: Option<&Path>) -> Report {
    let Some(p) = p else { return err("Escolha o arquivo prod.keys.") };
    if !p.is_file() {
        return err("Arquivo não encontrado.");
    }
    let Ok(file) = File::open(p) else { return err("Não foi possível abrir o arquivo.") };
    // Only the names are looked at: a line is dropped from its "=" on, before anything is kept
    let (mut header, mut master) = (false, false);
    let mut name = Vec::with_capacity(80);
    let mut skip = false;
    for byte in BufReader::new(file.take(4 << 20)).bytes() {
        let Ok(b) = byte else { return err("Erro ao ler o arquivo.") };
        match b {
            b'\n' => {
                skip = false;
                name.clear();
            }
            _ if skip => {}
            b'=' => {
                let k = String::from_utf8_lossy(&name);
                let k = k.trim_start_matches('\u{feff}').trim();
                header |= k == "header_key";
                master |= k.len() > 11 && k.starts_with("master_key_");
                skip = true;
            }
            _ if name.len() < 80 => name.push(b),
            _ => skip = true,
        }
    }
    if header && master {
        ok("Chaves necessárias encontradas.")
    } else {
        err("Não parece um prod.keys: faltam chaves necessárias.")
    }
}

fn firmware(p: Option<&Path>, cancel: &AtomicBool) -> Result<Report, Stop> {
    let Some(p) = p else { return Ok(err("Escolha a pasta da firmware.")) };
    if !p.is_dir() {
        return Ok(err("Pasta não encontrada."));
    }
    let mut n = 0;
    Ok(match walk(p, 16, cancel, |f, m| n += (m.is_file() && m.len() > 0 && ext(f) == "nca" && File::open(f).is_ok()) as usize) {
        Err(Stop::Cancelled) => return Err(Stop::Cancelled),
        Err(Stop::Unreadable) => err("Não foi possível ler toda a pasta. Confira as permissões."),
        Ok(()) if n == 0 => err("Nenhum arquivo .nca nesta pasta."),
        Ok(()) => ok(format!("{n} arquivos de sistema encontrados.")),
    })
}

/// The product code at the start of a Wii U disc image, which is in the clear.
fn wux_product(p: &Path) -> Option<String> {
    let mut f = File::open(p).ok()?;
    let mut h = [0u8; 36];
    f.read_exact(&mut h).ok()?;
    if &h[..4] != b"WUX0" {
        return None;
    }
    let sector = u32::from_le_bytes(h[8..12].try_into().unwrap()) as u64;
    let size = u64::from_le_bytes(h[16..24].try_into().unwrap());
    let first = u32::from_le_bytes(h[32..36].try_into().unwrap()) as u64;
    if !(0x100..=0x1000_0000).contains(&sector) || size > 1 << 36 {
        return None;
    }
    let data = (32 + 4 * size.div_ceil(sector)).div_ceil(sector) * sector;
    let mut code = [0u8; 10];
    f.seek(SeekFrom::Start(data + first * sector)).ok()?;
    f.read_exact(&mut code).ok()?;
    Some(String::from_utf8_lossy(&code).into_owned())
}

/// Opens a disc image with a key file, for real (ps5/windows/wux.py): "OK" or the code of what is wrong. None: it
/// could not be tried.
pub type OpenDisc<'a> = &'a (dyn Fn(&Path, &Path) -> Option<String> + Sync);

/// The source of the SMM1 mods, and whether the disc key and the common key were seen to work on the disc itself.
fn extra(paths: &Paths, open: Option<OpenDisc>, cancel: &AtomicBool) -> Result<(Report, [Option<bool>; 2]), Stop> {
    let untold = [None; 2];
    let Some(p) = paths.extra.as_deref() else { return Ok((Report(State::Optional, "Opcional: libera os três mods do SMM1.".into()), untold)) };
    if p.is_dir() {
        let mut found = vec![];
        let walked = walk(p, 3, cancel, |d, m| {
            if m.is_dir() && d.join("content").is_dir() {
                found.extend(smm1_version(&d.join("meta/meta.xml")));
            }
        });
        found.sort_unstable();
        found.dedup();
        let list = found.iter().map(|v| format!("v{v}")).collect::<Vec<_>>().join(", ");
        return Ok((match walked {
            Err(Stop::Cancelled) => return Err(Stop::Cancelled),
            Err(Stop::Unreadable) => err("Não foi possível ler esta pasta."),
            Ok(()) if found.is_empty() => err("Esta pasta não tem o Super Mario Maker de Wii U extraído (meta e content)."),
            Ok(()) if found.iter().all(|v| *v < 208) => warn(format!("Encontrado: {list}. Os três mods funcionam; só o Super Expert do Desafio 100 Mario precisa da atualização v208.")),
            Ok(()) => ok(format!("Encontrado: {list}.")),
        }, untold));
    }
    Ok(match ext(p).as_str() {
        _ if !p.is_file() => (err("Arquivo não encontrado."), untold),
        "3ds" | "cia" => (err("Esta é a versão de 3DS: é preciso a de Wii U."), untold),
        "wux" => match wux_product(p) {
            None => (err("Este arquivo não é uma imagem WUX válida."), untold),
            Some(code) if !code.starts_with("WUP-P-AMA") => (err("Este disco não é o Super Mario Maker."), untold),
            Some(_) => match paths.wii_keys.as_deref().filter(|k| k.is_file()) {
                None => (err("Escolha as chaves do Wii U (keys.txt), ou limpe este item."), untold),
                Some(keys) => match open.and_then(|open| open(p, keys)).as_deref() {
                    Some("OK") => (ok("Super Mario Maker, disco do Wii U."), [Some(true); 2]),
                    Some("WIIU_DISC_KEY") => (err("Nenhuma chave deste arquivo abre o disco."), [Some(false), None]),
                    Some("WIIU_COMMON_KEY") => (err("Falta a common key do Wii U neste arquivo."), [Some(true), Some(false)]),
                    Some(code) => (err(crate::events::explain(code).0), untold),
                    None => (warn("Disco do Super Mario Maker. As chaves não puderam ser testadas."), untold),
                },
            },
        },
        _ => (err("Escolha um disco .wux ou a pasta do jogo extraído."), untold),
    })
}

/// The version in a meta.xml, when it is the Super Mario Maker's (game or update).
fn smm1_version(p: &Path) -> Option<u32> {
    let mut data = vec![];
    File::open(p).ok()?.take(64 << 10).read_to_end(&mut data).ok()?;
    let text = String::from_utf8_lossy(&data).to_ascii_lowercase();
    let value = |tag: &str| {
        let rest = &text[text.find(&format!("<{tag}"))?..];
        rest[rest.find('>')? + 1..].split('<').next().map(str::trim)
    };
    let id = value("title_id")?;
    ["1018dc00", "1018dd00", "1014b700"].iter().any(|t| id.ends_with(t)).then(|| value("title_version").and_then(|v| v.parse().ok()).unwrap_or(0))
}

// ---------------------------------------------------------------- the destination

#[cfg(windows)]
pub fn free_space(p: &Path) -> Option<u64> {
    use std::os::windows::ffi::OsStrExt;
    let wide: Vec<u16> = p.as_os_str().encode_wide().chain([0]).collect();
    let mut free = 0u64;
    let done = unsafe {
        windows_sys::Win32::Storage::FileSystem::GetDiskFreeSpaceExW(wide.as_ptr(), &mut free, std::ptr::null_mut(), std::ptr::null_mut())
    };
    (done != 0).then_some(free)
}
#[cfg(not(windows))]
pub fn free_space(_: &Path) -> Option<u64> {
    None
}

fn output(paths: &Paths) -> Report {
    let Some(p) = paths.out.as_deref() else { return err("Escolha a pasta de destino.") };
    if !p.is_dir() {
        return err("Pasta não encontrada.");
    }
    if p.file_name().is_some_and(|n| n.eq_ignore_ascii_case(TITLE)) {
        return err("Escolha a pasta que vai conter a SMMP20001, não a própria.");
    }
    let Ok(out) = p.canonicalize() else { return err("Não foi possível abrir a pasta.") };
    let app = out.join(TITLE);
    if fs::symlink_metadata(&app).is_ok_and(|m| !m.is_dir() || link(&m)) {
        return err("Já existe um arquivo ou atalho chamado SMMP20001 aqui.");
    }
    let sources = paths.game.iter().chain([&paths.keys, &paths.firmware, &paths.extra, &paths.wii_keys].into_iter().flatten());
    for s in sources.filter_map(|s| s.canonicalize().ok()) {
        if s.starts_with(&app) || (s.is_dir() && out.starts_with(&s)) {
            return err("O destino se mistura com os arquivos de origem. Escolha outra pasta.");
        }
    }
    let probe = out.join(format!(".smm2-teste-{}", std::process::id()));
    let written = fs::write(&probe, "ok");
    let _ = fs::remove_file(&probe);
    if written.is_err() {
        return err("Não é possível gravar nesta pasta. Escolha outra.");
    }
    let Some(free) = free_space(&out).map(|b| b as f64 / 1e9) else { return warn("Não foi possível medir o espaço livre.") };
    let gb = format!("{free:.0} GB livres");
    if free < 1. {
        err("Não há espaço livre neste disco.")
    } else if free < PEAK_GB {
        warn(format!("{gb}: um preparo do zero pode precisar de {PEAK_GB:.0} GB."))
    } else if app.exists() {
        warn(format!("{gb}. A SMMP20001 que já existe será atualizada; arquivos seus nela ficam."))
    } else {
        ok(format!("{gb}. Um preparo do zero usa até {PEAK_GB:.0} GB."))
    }
}

/// None: cancelled, the choices changed meanwhile.
pub fn check(p: &Paths, open: Option<OpenDisc>, cancel: &AtomicBool) -> Option<Reports> {
    // (the firmware's thousands of files and the game's are read at the same time)
    std::thread::scope(|s| {
        let game = s.spawn(|| game(&p.game, cancel));
        let firmware = s.spawn(|| firmware(p.firmware.as_deref(), cancel));
        let extra = s.spawn(|| extra(p, open, cancel));
        let (keys, out) = (switch_keys(p.keys.as_deref()), output(p));
        let (whole, items) = game.join().ok()?.ok()?;
        let (extra, disc) = extra.join().ok()?.ok()?;
        Some(Reports { cards: [whole, keys, firmware.join().ok()?.ok()?, extra, out], game: items, disc })
    })
}

// ---------------------------------------------------------------- where things are at first

/// The project's own folders (Rom, Keys, Firmeware / Firmware, dist).
pub fn discover(root: &Path) -> Paths {
    let dir = |n: &str| Some(root.join(n)).filter(|p| p.is_dir());
    let mut game = dir("Rom").map(|r| expand(&r)).unwrap_or_default();
    game.retain(|p| p.is_file());
    // (the Wii U disc only with its keys: without them it would hold back a build that doesn't need it)
    let wii_keys = Some(root.join("Keys").join("keys.txt")).filter(|p| p.is_file());
    let disc = dir("Rom").filter(|_| wii_keys.is_some()).and_then(|r| fs::read_dir(r).ok()).and_then(|d| {
        d.flatten().map(|e| e.path()).find(|p| is_wux(Some(p)) && wux_product(p).is_some_and(|c| c.starts_with("WUP-P-AMA")))
    });
    Paths {
        game,
        wii_keys: wii_keys.filter(|_| disc.is_some()),
        extra: disc,
        keys: Some(root.join("Keys").join("prod.keys")).filter(|p| p.is_file()),
        firmware: dir("Firmeware").or_else(|| dir("Firmware")),
        out: dir("dist"),
    }
}

/// (emulator, prod.keys, firmware) of the ones installed: offered, never taken without asking.
pub fn emulators() -> Vec<(&'static str, Option<PathBuf>, Option<PathBuf>)> {
    let Some(data) = std::env::var_os("APPDATA").map(PathBuf::from) else { return vec![] };
    [
        ("Ryujinx", "system/prod.keys", "bis/system/Contents/registered"),
        ("yuzu", "keys/prod.keys", "nand/system/Contents/registered"),
        ("suyu", "keys/prod.keys", "nand/system/Contents/registered"),
        ("eden", "keys/prod.keys", "nand/system/Contents/registered"),
        ("citron", "keys/prod.keys", "nand/system/Contents/registered"),
    ]
    .into_iter()
    .map(|(n, k, f)| (n, Some(data.join(n).join(k)).filter(|p| p.is_file()), Some(data.join(n).join(f)).filter(|p| p.is_dir())))
    .filter(|e| e.1.is_some() || e.2.is_some())
    .collect()
}

#[cfg(test)]
pub mod tests {
    use super::*;

    pub struct Temp(pub PathBuf);
    impl Temp {
        pub fn new() -> Self {
            static N: std::sync::atomic::AtomicUsize = std::sync::atomic::AtomicUsize::new(0);
            let d = std::env::temp_dir().join(format!("smm2 builder ção {}-{}", std::process::id(), N.fetch_add(1, Ordering::Relaxed)));
            fs::create_dir_all(&d).unwrap();
            Self(d)
        }
        pub fn file(&self, name: &str, data: &[u8]) -> PathBuf {
            let p = self.0.join(name);
            fs::create_dir_all(p.parent().unwrap()).unwrap();
            fs::write(&p, data).unwrap();
            p
        }
    }
    impl Drop for Temp {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    fn pack(magic: &[u8], entry: usize, files: &[(&str, u64)]) -> Vec<u8> {
        let mut names = vec![];
        let mut table = vec![];
        for (n, at) in files {
            let mut e = vec![0u8; entry];
            e[..8].copy_from_slice(&at.to_le_bytes());
            e[16..20].copy_from_slice(&(names.len() as u32).to_le_bytes());
            table.extend(e);
            names.extend(n.bytes().chain([0]));
        }
        let mut out = magic.to_vec();
        out.extend((files.len() as u32).to_le_bytes());
        out.extend((names.len() as u32).to_le_bytes());
        out.extend([0; 4]);
        out.extend(table);
        out.extend(names);
        out
    }
    fn nsp(names: &[&str]) -> Vec<u8> {
        pack(b"PFS0", 0x18, &names.iter().map(|n| (*n, 0)).collect::<Vec<_>>())
    }
    fn nso(id: &[u8]) -> Vec<u8> {
        let mut b = vec![0u8; 0x60];
        b[..4].copy_from_slice(b"NSO0");
        b[0x40..0x40 + id.len()].copy_from_slice(id);
        b
    }
    fn go() -> AtomicBool {
        AtomicBool::new(false)
    }
    fn state(src: &[&PathBuf]) -> (State, String) {
        let r = game(&src.iter().map(|p| p.to_path_buf()).collect::<Vec<_>>(), &go()).unwrap().0;
        (r.0, r.1)
    }

    #[test]
    fn nothing_chosen() {
        let r = check(&Paths::default(), None, &go()).unwrap();
        assert_eq!(r.cards.each_ref().map(|c| c.0), [State::Error, State::Error, State::Error, State::Optional, State::Error]);
    }

    #[test]
    fn game_by_contents_not_by_name() {
        let t = Temp::new();
        let base = t.file("qualquer nome.nsp", &nsp(&["aa.nca", "01009B90006DC0000000000000000008.tik"]));
        let update = t.file("ação.NSP", &nsp(&["01009b90006dc8000000000000000008.tik", "1dbc3f023b82689f794610f48c15ae19.nca"]));
        let older = t.file("Super Mario Maker 2 3.0.3.nsp", &nsp(&["01009b90006dc8000000000000000008.tik", "bb.nca"]));
        let other = t.file("Super Mario Maker 2 base.nsp", &nsp(&["01000000000100000000000000000008.tik"]));
        let bare = t.file("sem ticket.nsp", &nsp(&["cc.nca"]));
        assert_eq!(state(&[&base, &update]).0, State::Ok);
        assert_eq!(state(&[&base]), (State::Error, "Falta a atualização 3.0.3.".into()));
        assert_eq!(state(&[&update]), (State::Error, "Falta o jogo base.".into()));
        assert_eq!(state(&[&base, &older]).0, State::Warning);
        assert_eq!(state(&[&base, &bare]).0, State::Warning);
        assert_eq!(state(&[&base, &update, &other]).0, State::Error);
        for (name, data) in [("a.nsz", &b"PFS0"[..]), ("b.xcz", b"x"), ("c.nsp", b""), ("d.nsp", b"nada disso"), ("e.txt", b"x"), ("vazio.xci", b"")] {
            assert_eq!(state(&[&base, &update, &t.file(name, data)]).0, State::Error, "{name}");
        }
        assert_eq!(state(&[&base, &update, &t.0.join("sumiu.nsp")]).0, State::Error);
        // a listing that lies about its size
        let mut liar = nsp(&["a.nca"]);
        liar[4..8].copy_from_slice(&4000u32.to_le_bytes());
        assert_eq!(state(&[&t.file("mentira.nsp", &liar)]).0, State::Error);
        liar[4..8].copy_from_slice(&u32::MAX.to_le_bytes());
        assert_eq!(state(&[&t.file("mentira2.nsp", &liar)]).0, State::Error);
        // the Rom folder: its SMM2 files only
        assert_eq!(expand(&t.0).len(), 10 - 1);
        assert!(!expand(&t.0).contains(&other));
    }

    #[test]
    fn cartridge() {
        let t = Temp::new();
        let secure = pack(b"HFS0", 0x40, &[("c929dda83a4cdb439bcd193074487476.nca", 0), ("1dbc3f023b82689f794610f48c15ae19.nca", 0)]);
        let mut xci = vec![0u8; 0x200];
        xci[0x100..0x104].copy_from_slice(b"HEAD");
        xci[0x130..0x138].copy_from_slice(&0x200u64.to_le_bytes());
        xci.extend(pack(b"HFS0", 0x40, &[("update", 0), ("secure", 0)]));
        xci.extend(&secure);
        assert_eq!(state(&[&t.file("jogo.xci", &xci)]).0, State::Ok);
        assert_eq!(state(&[&t.file("outro.xci", &vec![1; 0x400])]).0, State::Warning);
    }

    #[test]
    fn extracted_folders() {
        let t = Temp::new();
        let make = |dir: &str, id: &[u8], romfs: bool| {
            t.file(&format!("{dir}/exefs/main"), &nso(id));
            t.file(&format!("{dir}/exefs/main.npdm"), b"x");
            if romfs {
                for n in ["Pack", "System", "Layout"] {
                    fs::create_dir_all(t.0.join(dir).join("romfs").join(n)).unwrap();
                }
            }
            t.0.join(dir)
        };
        assert_eq!(state(&[&make("novo", &MAIN_303, true)]).0, State::Ok);
        assert_eq!(state(&[&make("sem dados", &MAIN_303, false)]), (State::Error, "Falta o jogo base.".into()));
        let old = make("velho", &MAIN_100, true);
        assert_eq!(state(&[&old]), (State::Error, "Falta a atualização 3.0.3.".into()));
        assert_eq!(state(&[&old, &t.0.join("sem dados")]).0, State::Ok);
        assert_eq!(state(&[&make("outro", &[9; 16], true)]).0, State::Error);
        fs::create_dir_all(t.0.join("vazia")).unwrap();
        assert_eq!(state(&[&t.0.join("vazia")]).0, State::Error);
        assert_eq!(expand(&t.0.join("novo")), [t.0.join("novo")]);
    }

    #[test]
    fn keys_by_name_only() {
        let t = Temp::new();
        let of = |data: &str| switch_keys(Some(&t.file("prod.keys", data.as_bytes())));
        let good = of("\u{feff}header_key = SEGREDO\r\nmaster_key_00=SEGREDO\r\n");
        assert_eq!(good.0, State::Ok);
        assert!(!good.1.contains("SEGREDO"));
        assert_eq!(of("header_key = a").0, State::Error);
        assert_eq!(of("# header_key e master_key_00\nx = header_key").0, State::Error);
        assert_eq!(of("master_key_source = a\nheader_key_source = b\n").0, State::Error);
        assert_eq!(of("").0, State::Error);
        assert_eq!(switch_keys(Some(&t.0)).0, State::Error);
    }

    #[test]
    fn firmware_files_counted_down_the_folders() {
        let t = Temp::new();
        assert_eq!(firmware(Some(&t.0), &go()).unwrap().0, State::Error);
        t.file("Firmware 23/a.nca", b"x");
        t.file("Firmware 23/00/b.NCA", b"x");
        t.file("Firmware 23/vazio.nca", b"");
        assert_eq!(firmware(Some(&t.0), &go()).unwrap(), ok("2 arquivos de sistema encontrados."));
        assert!(firmware(Some(&t.0), &AtomicBool::new(true)).is_err(), "cancelled");
    }

    #[test]
    fn wii_u_source() {
        let t = Temp::new();
        let wux = |code: &[u8]| {
            let mut b = vec![0u8; 0x300];
            b[..4].copy_from_slice(b"WUX0");
            b[8..12].copy_from_slice(&0x100u32.to_le_bytes());
            b[16..24].copy_from_slice(&0x200u64.to_le_bytes());
            b[32..36].copy_from_slice(&1u32.to_le_bytes());
            b[0x200..0x200 + code.len()].copy_from_slice(code);
            b
        };
        let keys = t.file("Keys/keys.txt", b"0 # x");
        let said = |code: &'static str| move |_: &Path, _: &Path| (!code.is_empty()).then(|| code.to_string());
        let of = |p: PathBuf, k: Option<&PathBuf>, code: &'static str| {
            extra(&Paths { extra: Some(p), wii_keys: k.cloned(), ..Default::default() }, Some(&said(code)), &go()).unwrap()
        };
        let disc = t.file("Rom/disco.wux", &wux(b"WUP-P-AMAE-00"));
        assert_eq!(of(disc.clone(), None, "OK").0 .0, State::Error);
        let r = of(disc.clone(), Some(&keys), "OK");
        assert_eq!((r.0 .0, r.1), (State::Ok, [Some(true); 2]));
        let r = of(disc.clone(), Some(&keys), "WIIU_DISC_KEY");
        assert_eq!((r.0 .0, r.1), (State::Error, [Some(false), None]));
        let r = of(disc.clone(), Some(&keys), "WIIU_COMMON_KEY");
        assert_eq!((r.0 .0, r.1), (State::Error, [Some(true), Some(false)]));
        let r = of(disc.clone(), Some(&keys), "");
        assert_eq!((r.0 .0, r.1), (State::Warning, [None; 2]), "not tried is never shown as good");
        assert_eq!(of(disc.clone(), Some(&keys), "IO").0 .0, State::Error);
        let found = discover(&t.0);
        assert_eq!((found.extra, found.wii_keys), (Some(disc), Some(keys.clone())));
        assert_eq!(of(t.file("outro.wux", &wux(b"WUP-P-ARDE-00")), Some(&keys), "OK").0 .0, State::Error);
        assert_eq!(of(t.file("falso.wux", b"x"), Some(&keys), "OK").0 .0, State::Error);
        assert!(of(t.file("Super Mario Maker.3ds", b"x"), None, "").0 .1.contains("3DS"));
        assert_eq!(of(t.0.clone(), None, "").0 .0, State::Error);
        let meta = |id: &str, v: u32| format!("<menu><title_version type=\"unsignedInt\">{v}</title_version><title_id type=\"hexBinary\">{id}</title_id>");
        t.file("smm1/base/meta/meta.xml", meta("000500001018DC00", 16).as_bytes());
        assert_eq!(of(t.0.join("smm1"), None, "").0 .0, State::Error, "no content");
        fs::create_dir_all(t.0.join("smm1/base/content")).unwrap();
        let r = of(t.0.join("smm1"), None, "").0;
        assert!(r.0 == State::Warning && r.1.contains("v16") && r.1.contains("v208"), "{r:?}");
        t.file("smm1/update/meta/meta.xml", meta("0005000E1018DC00", 208).as_bytes());
        fs::create_dir_all(t.0.join("smm1/update/content")).unwrap();
        assert_eq!(of(t.0.join("smm1"), None, "").0, ok("Encontrado: v16, v208."));
        t.file("outro/meta/meta.xml", meta("0005000010101D00", 1).as_bytes());
        fs::create_dir_all(t.0.join("outro/content")).unwrap();
        assert_eq!(of(t.0.join("outro"), None, "").0 .0, State::Error);
    }

    #[test]
    fn destination() {
        let t = Temp::new();
        let rom = t.file("Rom/a.nsp", b"x");
        let of = |out: PathBuf, game: &Path| output(&Paths { out: Some(out), game: vec![game.to_path_buf()], ..Default::default() }).0;
        let dist = t.0.join("dist");
        assert_eq!(of(dist.clone(), &rom), State::Error);
        fs::create_dir(&dist).unwrap();
        assert_ne!(of(dist.clone(), &rom), State::Error);
        assert_eq!(fs::read_dir(&dist).unwrap().count(), 0, "the write test leaves nothing");
        assert_eq!(of(t.0.join("Rom"), &t.0.join("Rom")), State::Error);
        fs::create_dir(dist.join(TITLE)).unwrap();
        assert_eq!(of(dist.clone(), &rom), State::Warning);
        assert_eq!(of(dist.join(TITLE), &rom), State::Error);
        assert_eq!(of(dist.clone(), &t.file("dist/SMMP20001/x.nsp", b"x")), State::Error);
        fs::remove_dir_all(dist.join(TITLE)).unwrap();
        t.file("dist/SMMP20001", b"a file");
        assert_eq!(of(dist, &rom), State::Error);
    }
}
