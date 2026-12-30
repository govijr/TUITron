//! Native desktop features for terminal programs running in TUItron Desktop (docs/native-api.md).
//!
//! ```no_run
//! use serde_json::json;
//! let app = tuitron_native::connect();
//! app.send("menu", json!({"menus": [{"title": "File", "items": [{"id": "open", "title": "Open…", "key": "cmd+o"}]}]}));
//! while let Ok(m) = app.events.recv() { println!("{}", m["t"]); } // "menu", "notify", "setting" or "close"
//! ```
//!
//! In any other terminal `connect` still gives an `App`: `available()` is false, its calls do nothing, and `events` is
//! closed.
use serde_json::{json, Value};
use std::collections::{HashMap, HashSet};
use std::io::{BufRead, BufReader, Read, Write};
use std::sync::mpsc::{channel, Receiver, Sender};
use std::sync::{Arc, Mutex};
use std::time::Duration;

type Reader = Box<dyn Read + Send>;
type Writer = Box<dyn Write + Send>;

#[derive(Default)]
struct State {
    writer: Option<Writer>,
    features: HashSet<String>,
    waiting: HashMap<String, Sender<Value>>,
    next: u64,
}

/// The window a program runs in.
pub struct App {
    /// What the user does.
    pub events: Receiver<Value>,
    state: Arc<Mutex<State>>,
}

/// Connects to the window, or gives an `App` whose calls do nothing. Call it once, before starting other threads: it
/// changes the environment.
pub fn connect() -> App {
    let ends = std::env::var("TUITRON_DIRECT").ok().and_then(|place| open(&place));
    std::env::remove_var("TUITRON_DIRECT"); // so programs this one starts don't use it too
    start(ends)
}

#[cfg(unix)]
fn open(place: &str) -> Option<(Reader, Writer)> {
    use std::os::{fd::FromRawFd, unix::net::UnixStream};
    let fd = place.parse::<i32>().ok().filter(|fd| *fd >= 3)?;
    // SAFETY: the window opened this descriptor for this program, and nothing else here owns it. Cloning makes copies
    // that close when another program is started; the original is dropped.
    let stream = unsafe { UnixStream::from_raw_fd(fd) };
    Some((Box::new(stream.try_clone().ok()?), Box::new(stream.try_clone().ok()?)))
}

/// A pair of named pipes, one for each direction.
#[cfg(windows)]
fn open(place: &str) -> Option<(Reader, Writer)> {
    let reader = std::fs::File::open(format!("{place}-out")).ok()?;
    let writer = std::fs::OpenOptions::new().write(true).open(format!("{place}-in")).ok()?;
    Some((Box::new(reader), Box::new(writer)))
}

fn start(ends: Option<(Reader, Writer)>) -> App {
    let state = Arc::new(Mutex::new(State::default()));
    let (events_in, events) = channel();
    if let Some((reader, mut writer)) = ends {
        let (ready_in, ready) = channel();
        if writer.write_all(b"{\"t\":\"hello\",\"version\":1,\"draw\":false}\n").is_ok() {
            let shared = state.clone();
            std::thread::spawn(move || read(reader, writer, shared, events_in, ready_in));
            let _ = ready.recv_timeout(Duration::from_secs(2));
        }
    }
    App { events, state }
}

impl App {
    pub fn available(&self) -> bool {
        self.state.lock().unwrap().writer.is_some()
    }

    /// Sends any message: "menu", "badge", "progress", "notify", "settings", "window"… False if this window doesn't
    /// act on it.
    pub fn send(&self, t: &str, mut fields: Value) -> bool {
        let mut state = self.state.lock().unwrap();
        if !state.features.contains(t) || !fields.is_object() {
            return false;
        }
        fields["t"] = json!(t);
        state.writer.as_mut().is_some_and(|s| s.write_all(format!("{fields}\n").as_bytes()).is_ok())
    }

    /// Asks for a file and waits. `kind` is "open", "save" or "folder". No paths means the user chose none.
    pub fn dialog(&self, kind: &str, mut options: Value) -> Result<Vec<String>, String> {
        let (answer_in, answer) = channel();
        let id = {
            let mut state = self.state.lock().unwrap();
            state.next += 1;
            let id = format!("dialog-{}", state.next);
            state.waiting.insert(id.clone(), answer_in);
            id
        };
        options["id"] = json!(id);
        options["kind"] = json!(kind);
        if !self.send("dialog", options) {
            self.state.lock().unwrap().waiting.remove(&id);
            return Ok(vec![]);
        }
        let reply = answer.recv().unwrap_or(Value::Null);
        if let Some(e) = reply["error"].as_str() {
            return Err(e.to_string());
        }
        Ok(reply["paths"].as_array().into_iter().flatten().filter_map(|p| p.as_str().map(String::from)).collect())
    }
}

fn read(reader: Reader, writer: Writer, state: Arc<Mutex<State>>, events: Sender<Value>, ready: Sender<()>) {
    let mut writer = Some(writer);
    for line in BufReader::new(reader).lines().map_while(Result::ok) {
        let Ok(m) = serde_json::from_str::<Value>(&line) else { continue };
        match m["t"].as_str().unwrap_or("") {
            "hello" => {
                let mut state = state.lock().unwrap();
                state.features = m["features"].as_array().into_iter().flatten().filter_map(|f| f.as_str().map(String::from)).collect();
                if let Some(w) = writer.take() {
                    state.writer = Some(w);
                }
                let _ = ready.send(());
            }
            "dialog" => {
                let waiting = state.lock().unwrap().waiting.remove(m["id"].as_str().unwrap_or(""));
                if let Some(answer) = waiting {
                    let _ = answer.send(m);
                }
            }
            "menu" | "notify" | "setting" | "close" => {
                let _ = events.send(m);
            }
            _ => {}
        }
    }
    let mut state = state.lock().unwrap();
    state.writer = None;
    state.features.clear();
    state.waiting.clear(); // whoever waits is told by the channel closing
}

#[cfg(test)]
mod tests {
    use super::*;

    #[cfg(unix)]
    #[test]
    fn talks_to_a_window() {
        use std::os::unix::net::UnixStream;
        let (ours, theirs) = UnixStream::pair().unwrap();
        let window = std::thread::spawn(move || {
            let mut out = theirs.try_clone().unwrap();
            let mut lines = BufReader::new(theirs).lines();
            let mut next = || serde_json::from_str::<Value>(&lines.next().unwrap().unwrap()).unwrap();
            assert_eq!(next()["draw"], false);
            writeln!(out, "{}", json!({"t": "hello", "version": 1, "features": ["badge", "dialog"]})).unwrap();
            assert_eq!(next(), json!({"t": "badge", "text": "3"}));
            writeln!(out, "{}", json!({"t": "menu", "id": "open"})).unwrap();
            let asked = next();
            writeln!(out, "{}", json!({"t": "dialog", "id": asked["id"], "paths": ["/a"]})).unwrap();
        });
        let app = start(Some((Box::new(ours.try_clone().unwrap()), Box::new(ours))));
        assert!(app.available());
        assert!(app.send("badge", json!({"text": "3"})));
        assert!(!app.send("progress", json!({"value": 0.5}))); // not in this window's features
        assert_eq!(app.events.recv().unwrap()["id"], "open");
        assert_eq!(app.dialog("open", json!({})).unwrap(), ["/a"]);
        window.join().unwrap();
    }

    #[test]
    fn does_nothing_elsewhere() {
        let app = start(None);
        assert!(!app.available() && !app.send("badge", json!({})));
        assert!(app.dialog("open", json!({})).unwrap().is_empty());
        assert!(app.events.recv().is_err());
    }
}
