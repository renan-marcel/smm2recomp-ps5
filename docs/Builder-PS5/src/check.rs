// Structural, read-only checks. Never include imported data in messages.
use std::{fs, io::{BufRead, BufReader, Read}, path::{Path,PathBuf}};
#[derive(Clone,Default)]
pub struct Paths {
    pub game: Vec<PathBuf>, pub keys: Option<PathBuf>, pub firmware: Option<PathBuf>,
    pub extra: Option<PathBuf>, pub wii_keys: Option<PathBuf>, pub out: Option<PathBuf>,
}
#[derive(Clone,Copy,PartialEq,Eq,Debug)]
pub enum State { Ok, Warning, Error, Optional }
#[derive(Clone)]
pub struct Report(pub State,pub String);
fn ok(s:impl Into<String>)->Report{Report(State::Ok,s.into())}
fn warn(s:impl Into<String>)->Report{Report(State::Warning,s.into())}
fn err(s:impl Into<String>)->Report{Report(State::Error,s.into())}
pub fn ext(p:&Path)->String{p.extension().and_then(|s|s.to_str()).unwrap_or("").to_ascii_lowercase()}
pub fn wux(paths:&Paths)->bool{paths.extra.as_deref().map(ext).as_deref()==Some("wux")}
fn readable(p:&Path)->bool{
    p.is_file() && fs::File::open(p).and_then(|f|f.metadata()).map(|m|m.len()>0).unwrap_or(false)
}
// Do not follow symlinks or Windows junctions during recursion.
fn link(m:&fs::Metadata)->bool{
    #[cfg(windows)] {use std::os::windows::fs::MetadataExt; m.file_attributes() & 0x400 != 0}
    #[cfg(not(windows))] {m.file_type().is_symlink()}
}
fn walk(root:&Path,mut visit:impl FnMut(&Path))->Result<(),()>{
    let mut todo=vec![root.to_path_buf()]; let mut seen=0usize;
    while let Some(p)=todo.pop(){
        seen+=1;if seen>100_000{return Err(())}
        let m=fs::symlink_metadata(&p).map_err(|_|())?;
        if link(&m){continue}
        visit(&p);
        if m.is_dir(){
            for entry in fs::read_dir(&p).map_err(|_|())?{
                if todo.len()+seen>=100_000{return Err(())}
                todo.push(entry.map_err(|_|())?.path())
            }
        }
    } Ok(())
}
fn game(src:&[PathBuf])->Report{
    if src.is_empty(){return err("Adicione o jogo base e a atualização 3.0.3.")}
    let (mut base,mut update,mut other,mut packed,mut invalid)=(false,false,0,false,false);
    let mut folders=0;
    for root in src{
        if !root.exists(){return err("Uma entrada foi movida ou está inacessível. Selecione novamente.")}
        let direct=root.is_file();
        let before=(base,update,other,folders);
        let mut supported=0usize;
        if walk(root,|p|{
            let name=p.file_name().unwrap_or_default().to_string_lossy().to_ascii_lowercase();
            if p.is_dir(){
                let has=|a:&str,b:&str|p.join(a).is_dir()||p.join(b).is_dir();
                if has("exefs","ExeFS")&&has("romfs","RomFS"){
                    supported+=1;folders+=1;base=true;
                    if name.contains("3.0.3"){update=true}
                    else if !name.contains("1.0.0"){other+=1}
                }
                return
            }
            match ext(p).as_str(){
                "nsp"|"xci"=>{
                    supported+=1;
                    if !readable(p){invalid=true;return}
                    if name.contains("3.0.3"){update=true}
                    else if name.contains("update")||name.contains("atualiza") {other+=1}
                    else if name.contains("base")||name.contains("1.0.0")||name.contains("mario maker 2")||name.contains("smm2"){base=true}
                    else {other+=1}
                }
                "nsz"|"xcz"=>packed=true,
                _=>if direct{invalid=true}
            }
        }).is_err(){return err("A leitura da pasta falhou ou excedeu o limite. Escolha uma pasta menor.")}
        if packed{return err("NSZ ou XCZ encontrado. Use uma origem em NSP, XCI ou pasta extraída.")}
        if invalid{return err("Arquivo inválido, vazio ou ilegível. Use NSP, XCI ou uma pasta extraída.")}
        if supported==0 && before==(base,update,other,folders){return err("A pasta não contém um jogo reconhecível.")}
    }
    if !base&&other==0{return err("Falta o jogo base.")}
    if !update&&other==0{return err("Adicione a atualização 3.0.3.")}
    if other>0{return warn("Identificação pendente. O builder deve confirmar o jogo e a versão.")}
    warn("Base e 3.0.3 aparentes. Conteúdo ainda não confirmado.")
}
fn switch_keys(p:Option<&Path>)->Report{
    let Some(p)=p else{return err("Escolha o arquivo prod.keys.")};
    if !p.is_file(){return err("Arquivo de chaves não encontrado.")}
    let Ok(file)=fs::File::open(p) else{return err("Não foi possível abrir o arquivo de chaves.")};
    if !matches!(file.metadata(),Ok(m) if m.len()<=4*1024*1024){return err("Verifique o arquivo selecionado.")}
    let (mut header,mut master)=(false,false);
    // Values are skipped. Keep at most 80 bytes of the name and no line text.
    let mut name=Vec::with_capacity(80);let mut skip=false;
    for byte in BufReader::new(file.take(4*1024*1024)).bytes(){
        let Ok(b)=byte else{return err("Erro de leitura nas chaves.")};
        if b==b'\n'{skip=false;name.clear();continue}
        if skip{continue}
        if b==b'='{
            if let Ok(raw)=std::str::from_utf8(&name){
                let k=raw.trim_start_matches('\u{feff}').trim();
                header |= k=="header_key";
                master |= k.starts_with("master_key_") && k.len()>"master_key_".len();
            }
            if header&&master{return ok("Nomes necessários presentes. Compatibilidade pendente.")}
            skip=true
        }else if name.len()<80{name.push(b)}else{skip=true}
    }
    err("Os nomes esperados não foram encontrados em prod.keys.")
}
fn firmware(p:Option<&Path>)->Report{
    let Some(p)=p.filter(|p|p.is_dir()) else{return err("Escolha a pasta da firmware.")};
    let mut n=0usize;
    if walk(p,|f|if ext(f)=="nca"&&readable(f){n+=1}).is_err(){return err("Leitura incompleta. Confira as permissões da pasta.")}
    if n==0 {err("Nenhum .nca legível nesta pasta ou nas subpastas.")}else{ok(format!("{n} arquivos .nca encontrados."))}
}
fn extra(paths:&Paths)->Report{
    let Some(p)=paths.extra.as_deref() else{return Report(State::Optional,"Opcional. Libera três opções adicionais.".into())};
    if p.is_dir(){
        let mut n=0;
        if walk(p,|d|if d.is_dir()&&readable(&d.join("meta/meta.xml"))&&d.join("content").is_dir(){n+=1}).is_err(){return err("Não foi possível conferir a pasta do Wii U.")}
        if n>0{return warn("Estrutura de Wii U encontrada. Confirmar título e v208 no builder.")}
        return err("Escolha uma pasta com meta/meta.xml e content/.")
    }
    if ext(p)=="3ds"{return err("Escolha a versão de Wii U.")}
    if !wux(paths)||!readable(p){return err("Escolha um disco .wux legível ou uma pasta do Wii U.")}
    if !paths.wii_keys.as_deref().map(readable).unwrap_or(false){return err("Selecione keys.txt ou limpe a origem opcional.")}
    warn("WUX e keys.txt presentes. Disco e chaves ainda sem validação.")
}
fn output(paths:&Paths)->Report{
    let Some(p)=paths.out.as_deref().filter(|p|p.is_dir())else{return err("Escolha uma pasta de destino existente.")};
    let Ok(out)=p.canonicalize()else{return err("Não foi possível acessar o destino.")};
    let dst=out.join("SMMP20001");
    if out.file_name().map(|n|n.to_string_lossy().eq_ignore_ascii_case("SMMP20001")).unwrap_or(false){
        return err("Escolha a pasta que conterá SMMP20001.")
    }
    for src in paths.game.iter().chain(paths.firmware.iter()).chain(paths.extra.iter()).chain(paths.keys.iter()).chain(paths.wii_keys.iter()){
        if let Ok(s)=src.canonicalize(){
            if s.starts_with(&dst)||(s.is_dir()&&out.starts_with(s)){return err("Separe o destino das pastas de origem.")}
        }
    }
    if matches!(fs::symlink_metadata(&dst),Ok(m) if !m.is_dir()||link(&m)){return err("O destino contém um arquivo ou link chamado SMMP20001.")}
    if !matches!(out.metadata(),Ok(m) if !m.permissions().readonly()){return err("A pasta está marcada como somente leitura.")}
    let Ok(free)=fs2::available_space(&out) else{return err("Não foi possível consultar o espaço livre.")};
    if free==0{return err("Sem espaço em disco.")}
    let suffix=if dst.exists(){"SMMP20001 já existe."}else{"Pico e escrita a confirmar."};
    warn(format!("{:.1} GB livres. {suffix}",free as f64/1e9))
}
pub fn check(p:&Paths)->[Report;5]{
    [game(&p.game),switch_keys(p.keys.as_deref()),firmware(p.firmware.as_deref()),extra(p),output(p)]
}
impl Paths{
    pub fn discover(root:&Path)->Self{
        let dir=|rel:&str|{let p=root.join(rel);p.is_dir().then_some(p)};
        let k=root.join("Keys/prod.keys");
        Self{game:dir("Rom").into_iter().collect(),keys:k.is_file().then_some(k),
             firmware:dir("Firmeware").or_else(||dir("Firmware")),out:dir("dist"),..Default::default()}
    }
}
#[cfg(test)]
mod tests{
    use super::*;
    #[test]fn empty_inputs(){let r=check(&Paths::default());assert_eq!(r[3].0,State::Optional);assert_eq!(r.iter().filter(|v|v.0==State::Error).count(),4);}
    #[test]fn local_fixtures(){
        let d=std::env::temp_dir().join(format!("builder-{}-{}",std::process::id(),std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap().as_nanos()));
        fs::create_dir(&d).unwrap();
        let write=|name:&str,data:&str|{let path=d.join(name);fs::write(&path,data).unwrap();path};
        let keys=write("prod.keys","header_key = TEST_ONLY\nmaster_key_demo = TEST_ONLY");
        let rep=switch_keys(Some(&keys)); assert_eq!(rep.0,State::Ok);assert!(!rep.1.contains("TEST_ONLY"));
        assert_eq!(firmware(Some(&d)).0,State::Error);
        write("a.NCA","demo");assert_eq!(firmware(Some(&d)).0,State::Ok);
        let b=write("jogo base.nsp","dummy");let u=write("atualização 3.0.3.nsp","dummy");
        assert_eq!(game(&[b.clone()]).0,State::Error);
        assert_eq!(game(&[u.clone()]).0,State::Error);
        assert_eq!(game(&[b,u]).0,State::Warning);
        assert_eq!(game(&[write("a.nsz","dummy")]).0,State::Error);
        assert_eq!(extra(&Paths{extra:Some(write("jogo.3ds","dummy")),..Default::default()}).0,State::Error);
        fs::remove_dir_all(d).unwrap();
    }
}
