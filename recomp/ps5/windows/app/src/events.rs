// What ps5/windows/build.py --events prints (its docstring has the grammar), and the words the window says it with.
// Nothing of a line is shown or kept before mask(): the builder never prints a key, and this makes sure of it.

pub const STEPS: [(&str, &str); 8] = [
    ("check", "Conferir ferramentas e arquivos"),
    ("extract", "Extrair o jogo 3.0.3"),
    ("firmware", "Preparar dados da firmware"),
    ("smm1", "Preparar arquivos do SMM1"),
    ("generate", "Gerar o código"),
    ("compile", "Compilar módulos"),
    ("link", "Ligar e assinar"),
    ("package", "Montar a pasta"),
];
pub const SMM1_STEP: usize = 3;

#[derive(Clone, Debug, PartialEq)]
pub enum Event {
    Step(usize),
    Progress { part: f32, units: Option<(u32, u32)> },
    Left(u32),
    Found(String),
    Log(String),
    Error(String),
    Done(String),
    /// The process and all it started are gone. true: exit code 0
    Exit(bool),
}

/// Runs of 24 or more hex digits (keys, title keys, hashes) never go on.
pub fn mask(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    let mut run = String::new();
    for c in text.chars().chain(['\0']) {
        if c.is_ascii_hexdigit() {
            run.push(c);
            continue;
        }
        if run.len() >= 24 {
            out.push_str("[oculto]");
        } else {
            out.push_str(&run);
        }
        run.clear();
        if c != '\0' && !c.is_control() {
            out.push(c);
        }
    }
    out
}

pub fn parse(line: &str) -> Option<Event> {
    let (kind, rest) = line.trim_end().strip_prefix('@')?.split_once(' ')?;
    let fields: Vec<&str> = rest.split('\t').collect();
    Some(match kind {
        "step" => Event::Step(STEPS.iter().position(|s| s.0 == fields[0])?),
        "progress" => {
            let part: f32 = fields[0].parse().ok().filter(|p: &f32| p.is_finite())?;
            let units = match fields[1..] {
                [done, total] => done.parse().ok().zip(total.parse().ok()),
                _ => None,
            };
            Event::Progress { part: part.clamp(0., 1.), units }
        }
        "left" => Event::Left(fields[0].parse().ok()?),
        "found" => Event::Found(mask(rest)),
        "log" => Event::Log(mask(rest)),
        "error" => {
            let code = fields[0];
            let plain = !code.is_empty() && code.len() <= 24 && code.chars().all(|c| c.is_ascii_uppercase() || c.is_ascii_digit() || c == '_');
            Event::Error(if plain { code } else { "INTERNAL" }.to_string())
        }
        "done" => Event::Done(rest.to_string()),
        _ => return None,
    })
}

/// (what happened, what to do) for a code of build.py, setup.py or sysdata.py
pub fn explain(code: &str) -> (&'static str, &'static str) {
    match code {
        "NOT_SMM2" | "NOT_NSO" | "NOT_CONTAINER" => ("Os arquivos escolhidos não são do Super Mario Maker 2.", "Escolha o NSP ou XCI do jogo e o da atualização 3.0.3."),
        "NO_BASE" => ("Falta o jogo base.", "Adicione também o NSP ou XCI do jogo: a atualização traz só o que mudou."),
        "WRONG_VERSION" => ("A versão do jogo não é a 3.0.3.", "Adicione o NSP da atualização 3.0.3."),
        "COMPRESSED" => ("Há um arquivo compactado (NSZ ou XCZ).", "Converta-o para NSP ou XCI e adicione de novo."),
        "MISSING" | "NO_EXEFS" | "NO_ROMFS" | "ROMFS_SMALL" => ("O jogo extraído está incompleto.", "Extraia o ExeFS e o RomFS inteiros, ou use os arquivos NSP."),
        "BAD_HASH" => ("Um arquivo do jogo está diferente do original 3.0.3.", "Use um dump sem modificações."),
        "TRUNCATED" | "INCOMPLETE" => ("O arquivo do jogo está cortado ou incompleto.", "Faça o dump de novo, ou copie o arquivo outra vez."),
        "PERSONAL_TICKET" => ("O NSP tem um ticket pessoal, que não pode ser aberto assim.", "Faça o dump de novo com um ticket comum."),
        "NOT_FOUND" => ("Um arquivo escolhido não existe mais.", "Volte e escolha os arquivos de novo."),
        "NO_KEYS" => ("O arquivo prod.keys não foi encontrado.", "Volte e escolha o prod.keys do seu console."),
        "KEYS" | "DECRYPT" => ("As chaves não abrem estes arquivos.", "Use o prod.keys completo e atual do seu console."),
        "KEYS_OLD" => ("As chaves são mais antigas que a firmware.", "Extraia o prod.keys de novo, com o console nessa firmware."),
        "NO_FIRMWARE" => ("A pasta da firmware não tem arquivos .nca.", "Volte e escolha a pasta da firmware."),
        "MII_DATA" | "FONTS_MISSING" | "FONT_EXT" => ("A firmware está incompleta: faltam as fontes ou os dados do Mii.", "Faça o dump da firmware inteira e escolha a pasta de novo."),
        "DISK" => ("Falta espaço em disco.", "Libere espaço, ou escolha outro disco na aba Destino."),
        "DENIED" => ("O Windows negou o acesso a um arquivo.", "Feche programas que usem a pasta do projeto ou a de destino e tente de novo."),
        "OVERLAP" => ("Os arquivos de origem, de trabalho e de destino se misturam.", "Escolha um destino fora das pastas de origem."),
        "BUSY" => ("Já há outro preparo em andamento neste projeto.", "Espere ele terminar, ou cancele-o na outra janela."),
        "NO_HACTOOL" | "HACTOOL" | "HACTOOL_CRASH" => ("A ferramenta de extração falhou.", "Tente de novo. Se repetir, abra o log."),
        "BUILD" => ("O build parou por causa das ferramentas ou do código do projeto.", "Abra o log: a última linha diz o motivo."),
        "WUX" => ("A imagem do disco de Wii U está incompleta ou danificada.", "Faça a cópia do disco de novo, ou limpe o item 04."),
        "WUX_GAME" => ("Este disco não é o Super Mario Maker de Wii U.", "Escolha o disco certo, ou limpe o item 04."),
        "WIIU_KEYS" => ("Faltam as chaves do Wii U.", "Escolha o keys.txt no item 04."),
        "WIIU_DISC_KEY" => ("Nenhuma chave do keys.txt abre o disco de Wii U.", "Use um keys.txt que tenha a chave deste disco."),
        "WIIU_COMMON_KEY" => ("Falta a common key do Wii U no keys.txt.", "Use um keys.txt que tenha também a common key."),
        "SMM1_FOLDER" => ("A pasta do SMM1 não tem o jogo de Wii U extraído.", "Escolha a pasta que tem meta e content, ou limpe o item 04."),
        "SMM1_INCOMPLETE" => ("Os arquivos do SMM1 não saíram completos.", "Confira se o jogo de Wii U está inteiro e tente de novo."),
        "IO" => ("Houve um erro ao ler ou gravar no disco.", "Confira o disco e tente de novo."),
        "RESULT" => ("O build terminou, mas a pasta não passou na conferência final.", "Tente de novo. Não copie essa pasta para o PS5."),
        _ => ("O preparo parou por um erro inesperado.", "Tente de novo. Se repetir, abra o log."),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lines() {
        assert_eq!(parse("@step compile\tCompilando"), Some(Event::Step(5)));
        assert_eq!(parse("@progress 0.4537\t412\t908"), Some(Event::Progress { part: 0.4537, units: Some((412, 908)) }));
        assert_eq!(parse("@progress 7"), Some(Event::Progress { part: 1., units: None }));
        assert_eq!(parse("@done C:\\com espaço\\SMMP20001\r\n"), Some(Event::Done("C:\\com espaço\\SMMP20001".into())));
        assert_eq!(parse("@error KEYS_OLD\ttexto\tdica"), Some(Event::Error("KEYS_OLD".into())));
        assert_eq!(parse("@error algo estranho\tx"), Some(Event::Error("INTERNAL".into())));
        for junk in ["", "texto", "@", "@step", "@step outra\tx", "@progress nan", "@progress x", "@novo x"] {
            assert_eq!(parse(junk), None, "{junk}");
        }
    }

    #[test]
    fn keys_never_pass() {
        let key = "0123456789abcdefABCDEF0123456789";
        for line in [format!("@log header_key = {key}"), format!("@found {key}"), format!("@log x{key}{key}y")] {
            match parse(&line) {
                Some(Event::Log(t) | Event::Found(t)) => assert!(!t.contains("0123456789abcdef") && t.contains("[oculto]"), "{t}"),
                other => panic!("{other:?}"),
            }
        }
        assert_eq!(mask("SDK 30617ca, fim 0xe360860"), "SDK 30617ca, fim 0xe360860");
    }

    #[test]
    fn every_code_of_the_scripts_is_explained() {
        let unknown = explain("?");
        let own = concat!(env!("CARGO_MANIFEST_DIR"), "/../../../");
        let mut seen = 0;
        for (file, call) in [("games/smm2/setup.py", "SetupError('"), ("games/smm2/sysdata.py", "fail('")] {
            let text = std::fs::read_to_string(format!("{own}{file}")).unwrap();
            for part in text.split(call).skip(1) {
                let code = part.split('\'').next().unwrap();
                assert_ne!(explain(code), unknown, "{code} ({file})");
                seen += 1;
            }
        }
        assert!(seen > 30, "{seen}");
        // (these two give the code after the text)
        for file in ["ps5/windows/build.py", "ps5/windows/wux.py"] {
            let text = std::fs::read_to_string(format!("{own}{file}")).unwrap();
            for line in text.lines().filter(|l| l.contains("Error(") || l.trim_start().starts_with('"')) {
                for code in line.split('"').filter(|c| c.len() > 3 && c.contains('_') && c.chars().all(|c| c.is_ascii_uppercase() || c == '_')) {
                    assert_ne!(explain(code), unknown, "{code} ({file})");
                    seen += 1;
                }
            }
        }
        assert!(seen > 45, "{seen}");
    }
}
