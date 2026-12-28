// ps5/windows/build.py as the window runs it: its command line, its events and its end. No drawing here.
//
// The builder and everything it starts (make, clang, hactool, ...) live in a Windows job of ours: cancelling ends the
// whole tree and waits for it, and if the window itself dies the system ends the job. The builder waits for a line on
// its input before it starts anything, so nothing can be started before it is in the job.
use crate::{check::{Paths, TITLE}, events::{self, Event}};
use std::{
    ffi::OsString,
    fs,
    io::{BufRead, BufReader, Write},
    path::{Path, PathBuf},
    process::{Command, Stdio},
    sync::{mpsc, Arc},
};

/// A checkout with the builder in it.
#[derive(Clone, Debug)]
pub struct Project {
    pub root: PathBuf,
    python: PathBuf,
    script: PathBuf,
}

impl Project {
    pub fn at(root: &Path) -> Option<Self> {
        let builder = std::env::var_os("SMM2_BUILDER").map(PathBuf::from).unwrap_or_else(|| root.join("builder"));
        let p = Self { root: root.to_path_buf(), python: builder.join("python").join("python.exe"), script: root.join("recomp/ps5/windows/build.py") };
        (p.python.is_file() && p.script.is_file()).then_some(p)
    }

    /// Up from where the window's file is, then from where it was started.
    pub fn find() -> Option<Self> {
        let starts = [std::env::current_exe().ok(), std::env::current_dir().ok()];
        starts.iter().flatten().flat_map(|s| s.ancestors().take(10)).find_map(Self::at)
    }

    fn arguments(&self, p: &Paths, options: &[bool; 5], clean: bool) -> Vec<OsString> {
        let mut a: Vec<OsString> = ["-X", "utf8", "-B"].map(Into::into).into();
        a.push(self.script.clone().into());
        a.push("--events".into());
        // (--name=value: a path that starts with a dash is still a path)
        let mut put = |name: &str, value: &Path| {
            let mut one = OsString::from(format!("--{name}="));
            one.push(value);
            a.push(one);
        };
        p.game.iter().for_each(|g| put("source", g));
        for (name, value) in [("keys", &p.keys), ("firmware", &p.firmware), ("out", &p.out)] {
            value.iter().for_each(|v| put(name, v));
        }
        let smm1 = p.extra.is_some();
        if let Some(e) = &p.extra {
            put("smm1", e);
            p.wii_keys.iter().for_each(|k| put("wiiu-keys", k));
        }
        for (name, on) in [("hundred", options[0]), ("unlock-all", options[1]), ("costumes", smm1 && options[2]),
                           ("lanky", smm1 && options[3]), ("title-letters", smm1 && options[4])] {
            a.push(format!("--{name}={}", on as u8).into());
        }
        if clean {
            a.push("--clean".into());
        }
        a
    }

    /// Tries the keys on the disc image (ps5/windows/wux.py): "OK" or a code of events::explain.
    pub fn open_disc(&self, image: &Path, keys: &Path) -> Option<String> {
        let mut c = Command::new(&self.python);
        c.args(["-I", "-X", "utf8", "-B"]).arg(self.script.with_file_name("wux.py")).arg("--check").arg(image).arg(keys);
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            c.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
        }
        let out = c.stdin(Stdio::null()).stderr(Stdio::null()).output().ok()?;
        let code = String::from_utf8_lossy(&out.stdout).trim().to_string();
        (out.status.success() && code.len() <= 24 && code.chars().all(|c| c.is_ascii_uppercase() || c == '_' || c.is_ascii_digit()) && !code.is_empty()).then_some(code)
    }

    /// Runs the Online tab's script (online.py), the request on its input: a token never goes on a command line.
    pub fn online(&self, request: &str, mut line: impl FnMut(&str)) -> std::io::Result<()> {
        let mut c = Command::new(&self.python);
        c.args(["-I", "-X", "utf8", "-B"]).arg(self.script.with_file_name("online.py"));
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            c.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
        }
        let mut child = c.stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null()).spawn()?;
        // (closed after it: that is the request's end)
        let asked = child.stdin.take().unwrap().write_all(request.as_bytes());
        BufReader::new(child.stdout.take().unwrap()).lines().map_while(Result::ok).for_each(|l| line(&l));
        child.wait()?;
        asked
    }

    pub fn start(&self, p: &Paths, options: &[bool; 5], clean: bool, wake: impl Fn() + Send + 'static) -> std::io::Result<Build> {
        let mut c = Command::new(&self.python);
        c.args(self.arguments(p, options, clean)).current_dir(&self.root);
        for v in ["PYTHONHOME", "PYTHONPATH", "PYTHONSTARTUP"] {
            c.env_remove(v);
        }
        Build::spawn(c, wake)
    }
}

pub struct Build {
    pub events: mpsc::Receiver<Event>,
    job: Arc<job::Job>,
}

impl Build {
    fn spawn(mut c: Command, wake: impl Fn() + Send + 'static) -> std::io::Result<Self> {
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            c.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
        }
        let job = Arc::new(job::Job::new()?);
        let mut child = c.stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null()).spawn()?;
        if let Err(e) = job.add(&child) {
            let _ = child.kill();
            let _ = child.wait();
            return Err(e);
        }
        if let Some(mut go) = child.stdin.take() {
            let _ = go.write_all(b"\n");
        }
        let (tx, events) = mpsc::channel();
        let (lines, ours) = (child.stdout.take().unwrap(), job.clone());
        std::thread::spawn(move || {
            let mut lines = BufReader::new(lines);
            let mut raw = vec![];
            while matches!(lines.read_until(b'\n', &mut raw), Ok(n) if n > 0) {
                if let Some(e) = events::parse(&String::from_utf8_lossy(&raw)) {
                    let _ = tx.send(e);
                    wake();
                }
                raw.clear();
            }
            let good = child.wait().is_ok_and(|s| s.success());
            ours.end(); // (whatever it left running)
            let _ = tx.send(Event::Exit(good));
            wake();
        });
        Ok(Self { events, job })
    }

    /// Ends the whole tree; Event::Exit comes when it is gone.
    pub fn cancel(&self) {
        self.job.kill();
    }
}

/// The builder said it was done: is the package really there, whole, where we asked for it?
pub fn verified(said: &str, out: &Path, smm1: bool) -> bool {
    let app = out.join(TITLE);
    let filled = |f: &str| fs::metadata(app.join(f)).is_ok_and(|m| m.is_file() && m.len() > 0);
    crate::check::same(Path::new(said), &app)
        && !app.join("PREPARO-INCOMPLETO.txt").exists()
        && ["eboot.bin", "sce_module/libc.prx", "extracted/exefs/main", "fonts/nintendo_ext_003.bfttf"].into_iter().all(filled)
        && (!smm1 || filled("mods-generated/costumes.txt"))
        && fs::read_to_string(app.join("sce_sys/param.json")).is_ok_and(|t| t.contains(TITLE))
}

#[cfg(windows)]
mod job {
    use std::{io, os::windows::io::AsRawHandle, process::Child, time::{Duration, Instant}};
    use windows_sys::Win32::{Foundation::{CloseHandle, HANDLE}, System::JobObjects::*};

    pub struct Job(HANDLE);
    // (a kernel handle: any thread may use it)
    unsafe impl Send for Job {}
    unsafe impl Sync for Job {}

    impl Job {
        pub fn new() -> io::Result<Self> {
            unsafe {
                let h = CreateJobObjectW(std::ptr::null(), std::ptr::null());
                if h.is_null() {
                    return Err(io::Error::last_os_error());
                }
                let job = Self(h);
                let mut limits: JOBOBJECT_EXTENDED_LIMIT_INFORMATION = std::mem::zeroed();
                limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                let size = std::mem::size_of_val(&limits) as u32;
                if SetInformationJobObject(h, JobObjectExtendedLimitInformation, (&raw const limits).cast(), size) == 0 {
                    return Err(io::Error::last_os_error());
                }
                Ok(job)
            }
        }

        pub fn add(&self, child: &Child) -> io::Result<()> {
            match unsafe { AssignProcessToJobObject(self.0, child.as_raw_handle()) } {
                0 => Err(io::Error::last_os_error()),
                _ => Ok(()),
            }
        }

        pub fn kill(&self) {
            unsafe { TerminateJobObject(self.0, 1) };
        }

        pub fn running(&self) -> u32 {
            unsafe {
                let mut now: JOBOBJECT_BASIC_ACCOUNTING_INFORMATION = std::mem::zeroed();
                let size = std::mem::size_of_val(&now) as u32;
                QueryInformationJobObject(self.0, JobObjectBasicAccountingInformation, (&raw mut now).cast(), size, std::ptr::null_mut());
                now.ActiveProcesses
            }
        }

        /// Kill, and wait until nothing of it runs.
        pub fn end(&self) {
            self.kill();
            let since = Instant::now();
            while self.running() > 0 && since.elapsed() < Duration::from_secs(20) {
                std::thread::sleep(Duration::from_millis(20));
            }
        }
    }

    impl Drop for Job {
        fn drop(&mut self) {
            unsafe { CloseHandle(self.0) };
        }
    }
}

#[cfg(not(windows))]
mod job {
    pub struct Job;
    impl Job {
        pub fn new() -> std::io::Result<Self> {
            Err(std::io::Error::new(std::io::ErrorKind::Unsupported, "só no Windows"))
        }
        pub fn add(&self, _: &std::process::Child) -> std::io::Result<()> {
            Ok(())
        }
        pub fn kill(&self) {}
        pub fn end(&self) {}
    }
}

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use crate::check::tests::Temp;
    use std::time::{Duration, Instant};

    fn fake(t: &Temp, script: &str) -> Build {
        // (the project's own Python if it's here, else the PATH's)
        let own = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../../../builder/python/python.exe");
        let file = t.file("falso.py", script.as_bytes());
        let mut c = Command::new(if own.is_file() { own } else { "python".into() });
        c.arg("-I").arg(file);
        Build::spawn(c, || {}).unwrap()
    }

    #[test]
    fn events_then_the_end() {
        let t = Temp::new();
        let b = fake(&t, "import sys\nsys.stdin.readline()\nprint('ruído')\nprint('@step check\\tx')\nprint('@done C:/x', flush=True)\n");
        let all: Vec<_> = b.events.iter().collect();
        assert_eq!(all, [Event::Step(0), Event::Done("C:/x".into()), Event::Exit(true)]);
        let b = fake(&t, "print('@error KEYS\\tx')\nraise SystemExit(1)\n");
        assert_eq!(b.events.iter().collect::<Vec<_>>(), [Event::Error("KEYS".into()), Event::Exit(false)]);
    }

    #[test]
    fn cancel_ends_the_whole_tree() {
        let t = Temp::new();
        let b = fake(&t, "import subprocess,sys,time\nsys.stdin.readline()\nsubprocess.Popen([sys.executable,'-c','import time;time.sleep(60)'])\nprint('@step check\\tx',flush=True)\ntime.sleep(60)\n");
        assert_eq!(b.events.recv_timeout(Duration::from_secs(20)), Ok(Event::Step(0)));
        assert!(b.job.running() >= 2, "{}", b.job.running());
        let since = Instant::now();
        b.cancel();
        assert_eq!(b.events.recv_timeout(Duration::from_secs(20)), Ok(Event::Exit(false)));
        assert!(b.job.running() == 0 && since.elapsed() < Duration::from_secs(10));
    }

    #[test]
    fn the_online_script_answers() {
        // (the project's own Python and script, when they are here; a request it refuses before any connection)
        let Some(p) = Project::at(&Path::new(env!("CARGO_MANIFEST_DIR")).join("../../../..")) else { return };
        let mut said = vec![];
        p.online("{\"action\":\"test\",\"service\":\"ocw\",\"token\":\"curto-ã\"}", |l| said.push(l.to_string())).unwrap();
        assert!(said.len() == 1 && said[0].contains("\"error\"") && said[0].contains("22 caracteres") && !said[0].contains("curto"), "{said:?}");
    }

    #[test]
    fn arguments_are_whole() {
        let p = Project { root: "C:/p".into(), python: "py".into(), script: "b.py".into() };
        let paths = Paths { game: vec!["C:/com espaço/ção & \"x\".nsp".into(), "-y.nsp".into()], out: Some("D:/s".into()), ..Default::default() };
        let a = p.arguments(&paths, &[false, true, true, true, true], true);
        for want in ["--source=C:/com espaço/ção & \"x\".nsp", "--source=-y.nsp", "--out=D:/s", "--hundred=0", "--unlock-all=1", "--clean", "--events"] {
            assert!(a.iter().any(|x| x == want), "{want}: {a:?}");
        }
        assert!(!p.arguments(&paths, &[true; 5], false).iter().any(|x| x == "--clean"));
        assert!(a.iter().any(|x| x == "--costumes=0") && !a.iter().any(|x| x.to_string_lossy().starts_with("--smm1")), "no SMM1: no mods of it");
        let paths = Paths { extra: Some("E:/d.wux".into()), wii_keys: Some("E:/keys.txt".into()), ..Default::default() };
        let a = p.arguments(&paths, &[true, true, true, false, true], false);
        for want in ["--smm1=E:/d.wux", "--wiiu-keys=E:/keys.txt", "--costumes=1", "--lanky=0", "--title-letters=1"] {
            assert!(a.iter().any(|x| x == want), "{want}: {a:?}");
        }
    }

    #[test]
    fn a_package_is_ready_only_when_whole() {
        let t = Temp::new();
        let out = t.0.clone();
        let app = out.join(TITLE);
        let said = app.to_string_lossy().into_owned();
        assert!(!verified(&said, &out, false));
        for f in ["eboot.bin", "sce_module/libc.prx", "extracted/exefs/main", "fonts/nintendo_ext_003.bfttf"] {
            t.file(&format!("{TITLE}/{f}"), b"x");
        }
        t.file(&format!("{TITLE}/sce_sys/param.json"), b"{\"titleId\":\"SMMP20001\"}");
        assert!(verified(&said, &out, false));
        assert!(!verified("C:/outra", &out, false));
        assert!(!verified(&said, &out, true), "asked for the SMM1 mods, and they are not there");
        t.file(&format!("{TITLE}/PREPARO-INCOMPLETO.txt"), b"x");
        assert!(!verified(&said, &out, false));
    }
}
