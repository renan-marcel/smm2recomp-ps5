// "Simular preparo": made-up events through the same screens as a real build, for a window without the builder beside
// it. It opens, runs and writes nothing.
use crate::events::{Event, SMM1_STEP, STEPS};
use std::time::Instant;

const SECONDS: [f32; 8] = [0.8, 1.4, 0.9, 0.9, 1.1, 4.0, 0.8, 1.0];
const COMPILE: usize = 5;
const UNITS: f32 = 908.;

pub struct Sim {
    step: usize,
    since: Instant,
    fail: bool,
    smm1: bool,
    started: bool,
}

impl Sim {
    pub fn new(fail: bool, smm1: bool) -> Self {
        Self { step: 0, since: Instant::now(), fail, smm1, started: false }
    }

    pub fn poll(&mut self) -> Vec<Event> {
        let mut out = vec![];
        if !self.started {
            self.started = true;
            self.since = Instant::now();
            out.push(Event::Step(0));
        }
        if self.step == STEPS.len() {
            return out;
        }
        let part = (self.since.elapsed().as_secs_f32() / SECONDS[self.step]).min(1.);
        // (the first and the last ones have no measure, as in the real one)
        if matches!(self.step, 1 | COMPILE | 7) {
            let units = (self.step == COMPILE).then_some(((part * UNITS) as u32, UNITS as u32));
            out.push(Event::Progress { part, units });
        }
        if part < 1. {
            return out;
        }
        if self.step == 2 && self.fail {
            self.step = STEPS.len();
            out.extend([Event::Error("NO_FIRMWARE".into()), Event::Exit(false)]);
            return out;
        }
        self.step += 1;
        self.step += (self.step == SMM1_STEP && !self.smm1) as usize;
        self.since = Instant::now();
        out.push(if self.step == STEPS.len() { Event::Exit(true) } else { Event::Step(self.step) });
        out
    }
}
