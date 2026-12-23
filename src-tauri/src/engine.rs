//! Decides when to call the API, and holds the state the window shows.
//! It knows nothing about Tauri, so all of it can be tested directly.

use std::path::PathBuf;
use std::sync::{Mutex, MutexGuard};
use std::time::{SystemTime, UNIX_EPOCH};

use chrono::{Local, TimeZone, Timelike};
use serde::Serialize;

use crate::cache::{elapsed, Cache, Config, Disk, Entry, Extras, Motion, Theme, DAILY_LIMIT};
use crate::weather::{
    condition_label, demo_day, demo_reading, derive_condition, evaluate_alerts, Alert, Client, Condition, Location,
    Problem, Reading, Thresholds,
};

const MIN: i64 = 60;
/// A reading younger than this is shown as is when the window opens.
const CACHE_TTL: i64 = 15 * MIN;
const MANUAL_COOLDOWN: i64 = 2 * MIN;
/// The most calls one search result can cost, on top of the first.
const MAX_FALLBACKS: usize = 3;
const BACKOFF: [i64; 4] = [2 * MIN, 5 * MIN, 15 * MIN, 30 * MIN];
/// Older readings no longer count as "it is raining now" or as a live alert.
const ALERT_MAX_AGE: i64 = 45 * MIN;

const CONFIG_FILE: &str = "config.json";
const CACHE_FILE: &str = "cache.json";

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Trigger {
    /// The background loop.
    Poll,
    /// The window was opened or restored.
    Opened,
    /// The refresh button.
    Manual,
}

/// Seconds between background polls.
pub fn poll_interval(raining: bool, alert: bool, hidden: bool, hour: u32) -> i64 {
    if raining {
        5 * MIN
    } else if hidden || hour < 6 {
        30 * MIN
    } else if alert {
        5 * MIN
    } else {
        15 * MIN
    }
}

fn backoff(failures: u32) -> i64 {
    BACKOFF[(failures.max(1) as usize - 1).min(BACKOFF.len() - 1)]
}

/// How requests have gone for the current place since the app started.
#[derive(Default)]
struct Attempts {
    last: Option<i64>,
    failures: u32,
    problem: Option<Problem>,
}

struct State {
    config: Config,
    cache: Cache,
    attempts: Attempts,
    demo: Option<(Reading, Condition)>,
    hidden: bool,
}

impl State {
    fn current(&self) -> Option<&Entry> {
        self.cache.get(self.config.location.as_ref()?)
    }

    fn live_alerts(&self, now: i64) -> Vec<Alert> {
        self.current()
            .filter(|e| elapsed(now, e.fetched_at) <= ALERT_MAX_AGE)
            .map(|e| evaluate_alerts(&e.reading, &self.config.thresholds))
            .unwrap_or_default()
    }

    fn should_fetch(&self, trigger: Trigger, now: i64, hour: u32) -> bool {
        let ready = self.config.location.is_some() && !self.config.api_key.is_empty();
        if !ready || self.demo.is_some() || self.cache.quota.blocked(now) {
            return false;
        }
        let entry = self.current();
        let since_success = entry.map_or(i64::MAX, |e| elapsed(now, e.fetched_at));
        let since_attempt = self.attempts.last.map_or(i64::MAX, |t| elapsed(now, t));
        match trigger {
            Trigger::Manual => since_success.min(since_attempt) >= MANUAL_COOLDOWN,
            Trigger::Poll | Trigger::Opened => {
                // Asking again can't fix a wrong key or an uncovered place.
                if matches!(self.attempts.problem, Some(Problem::InvalidKey | Problem::Unsupported)) {
                    return false;
                }
                if self.attempts.failures > 0 {
                    return since_attempt >= backoff(self.attempts.failures);
                }
                let raining =
                    entry.is_some_and(|e| e.reading.is_raining() && elapsed(now, e.fetched_at) <= ALERT_MAX_AGE);
                let interval = poll_interval(raining, !self.live_alerts(now).is_empty(), self.hidden, hour);
                let limit = if trigger == Trigger::Opened { interval.min(CACHE_TTL) } else { interval };
                since_success >= limit
            }
        }
    }
}

/// A reading with the words and picture that go with it.
#[derive(Debug, Clone, Serialize)]
pub struct Moment {
    at: i64,
    reading: Reading,
    condition: Condition,
    label: &'static str,
}

impl Moment {
    fn new(at: i64, reading: Reading) -> Self {
        let hour = Local.timestamp_opt(at, 0).single().map_or(12, |t| t.hour());
        Self::with_condition(at, derive_condition(&reading, hour), reading)
    }

    fn with_condition(at: i64, condition: Condition, reading: Reading) -> Self {
        Self { at, label: condition_label(condition, &reading), condition, reading }
    }
}

/// Everything the window needs to draw itself.
#[derive(Debug, Clone, Serialize)]
pub struct Snapshot {
    name: Option<String>,
    location: Option<Location>,
    now: Option<Moment>,
    /// The last 24 hours, oldest first.
    history: Vec<Moment>,
    alerts: Vec<Alert>,
    problem: Option<Problem>,
    demo: bool,
    theme: Theme,
    motion: Motion,
    cycle_themes: bool,
    extras: Extras,
    calls_today: u32,
    daily_limit: u32,
    key_hint: String,
    notifications: bool,
    thresholds: Thresholds,
}

#[derive(Debug, Default)]
pub struct Outcome {
    pub fetched: bool,
    /// Alerts that should be shown as a Windows toast now.
    pub toasts: Vec<Alert>,
}

pub struct Engine {
    state: Mutex<State>,
    /// Held for the length of a request. Whoever waits here re-checks whether a
    /// request is still needed, so overlapping triggers share one call.
    in_flight: tokio::sync::Mutex<()>,
    client: Client,
    disk: Disk,
}

fn now() -> i64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_secs() as i64)
}

fn local_hour() -> u32 {
    Local::now().hour()
}

impl Engine {
    pub fn new(dir: PathBuf, base_url: &str) -> Self {
        let disk = Disk::new(dir);
        Self {
            state: Mutex::new(State {
                config: disk.load(CONFIG_FILE),
                cache: disk.load(CACHE_FILE),
                attempts: Attempts::default(),
                demo: None,
                hidden: false,
            }),
            in_flight: tokio::sync::Mutex::new(()),
            client: Client::new(base_url),
            disk,
        }
    }

    fn state(&self) -> MutexGuard<'_, State> {
        self.state.lock().unwrap_or_else(|e| e.into_inner())
    }

    pub fn snapshot(&self) -> Snapshot {
        let s = self.state();
        let now = now();
        let (current, history, alerts) = match &s.demo {
            Some((r, c)) => (
                Some(Moment::with_condition(now, *c, r.clone())),
                demo_day(r).into_iter().map(|(ago, r)| Moment::new(now - ago, r)).collect(),
                evaluate_alerts(r, &Thresholds::default()),
            ),
            None => {
                let history = s.config.location.as_ref().map_or(&[][..], |l| s.cache.history(l, now));
                // The sky is drawn for the current hour, not the hour of the reading.
                let current = s.current().map(|e| Moment { at: e.fetched_at, ..Moment::new(now, e.reading.clone()) });
                let history = history.iter().map(|e| Moment::new(e.fetched_at, e.reading.clone())).collect();
                (current, history, s.live_alerts(now))
            }
        };
        let demo = s.demo.is_some();
        let problem = if demo {
            None
        } else if s.cache.quota.blocked(now) {
            Some(Problem::QuotaExceeded)
        } else {
            s.attempts.problem.filter(|p| *p != Problem::QuotaExceeded)
        };
        Snapshot {
            name: s.config.name.clone(),
            location: s.config.location.clone(),
            now: current,
            history,
            alerts,
            problem,
            demo,
            theme: s.config.theme,
            motion: s.config.motion,
            cycle_themes: s.config.cycle_themes,
            extras: s.config.extras,
            calls_today: s.cache.quota.used(now),
            daily_limit: DAILY_LIMIT,
            key_hint: s.config.key_hint(),
            notifications: s.config.notifications,
            thresholds: s.config.thresholds.clone(),
        }
    }

    pub async fn refresh(&self, trigger: Trigger) -> Outcome {
        let _guard = self.in_flight.lock().await;
        let (key, location) = {
            let s = self.state();
            match &s.config.location {
                Some(l) if s.should_fetch(trigger, now(), local_hour()) => (s.config.api_key.clone(), l.clone()),
                _ => return Outcome::default(),
            }
        };
        let result = self.client.fetch(&key, &location).await;
        self.record(&location, result)
    }

    /// Checks a new place against the API before saving it, so a typo or an
    /// uncovered area is reported while the form is still open.
    ///
    /// `fallbacks` are other stations for the same place. They are asked in turn
    /// until one reports a temperature, since any station can be down or have
    /// lost its thermometer.
    pub async fn set_location(&self, location: Location, fallbacks: Vec<Location>) -> Result<Outcome, String> {
        let mut places = vec![location.normalised()?];
        for fallback in fallbacks.into_iter().take(MAX_FALLBACKS) {
            places.push(fallback.normalised()?);
        }
        let _guard = self.in_flight.lock().await;
        let key = {
            let mut s = self.state();
            if s.config.api_key.is_empty() {
                return Err("Add your Weather Union key first.".into());
            }
            let known = places.iter().position(|l| {
                s.cache.get(l).is_some_and(|e| {
                    let good_enough = places.len() == 1 || e.reading.temperature.is_some();
                    good_enough && elapsed(now(), e.fetched_at) < CACHE_TTL
                })
            });
            if known.is_some() || s.cache.quota.blocked(now()) {
                self.adopt(&mut s, places.swap_remove(known.unwrap_or(0)));
                return Ok(Outcome::default());
            }
            s.config.api_key.clone()
        };

        let mut best: Option<(Location, Result<Reading, Problem>)> = None;
        for place in places {
            let result = self.client.fetch(&key, &place).await;
            // Asking another station can't help with these.
            let hopeless = matches!(
                result,
                Err(Problem::InvalidKey | Problem::QuotaExceeded | Problem::Refused | Problem::Offline)
            );
            let done = hopeless || usefulness(&result) == 3;
            let spare = match &best {
                Some((_, kept)) if usefulness(kept) >= usefulness(&result) => Some(result),
                _ => best.replace((place, result)).map(|(_, replaced)| replaced),
            };
            // `record` counts the call that is kept, so only count the others here.
            if spare.is_some_and(|r| r != Err(Problem::Offline)) {
                self.state().cache.quota.record(now());
            }
            if done {
                break;
            }
        }
        let (location, result) = best.expect("there is always one place to ask");
        if result == Err(Problem::Unsupported) {
            let mut s = self.state();
            s.cache.quota.record(now());
            self.disk.save(CACHE_FILE, &s.cache);
            return Err("Weather Union has no station there. Try a nearby point.".into());
        }
        self.adopt(&mut self.state(), location.clone());
        Ok(self.record(&location, result))
    }

    pub fn http(&self) -> &reqwest::Client {
        self.client.http()
    }

    fn adopt(&self, s: &mut State, location: Location) {
        s.config.location = Some(location);
        s.attempts = Attempts::default();
        s.demo = None;
        self.disk.save(CONFIG_FILE, &s.config);
    }

    fn record(&self, location: &Location, result: Result<Reading, Problem>) -> Outcome {
        let mut s = self.state();
        let now = now();
        if result != Err(Problem::Offline) {
            s.cache.quota.record(now);
        }
        s.attempts.last = Some(now);
        s.attempts.problem = result.as_ref().err().copied();
        let mut toasts = Vec::new();
        match result {
            Ok(reading) => {
                s.attempts.failures = 0;
                if s.config.notifications && s.demo.is_none() {
                    for alert in evaluate_alerts(&reading, &s.config.thresholds) {
                        if s.cache.claim_notification(alert.kind, now) {
                            toasts.push(alert);
                        }
                    }
                }
                s.cache.put(location, Entry { reading, fetched_at: now });
            }
            Err(Problem::QuotaExceeded) => s.cache.quota.exhaust(now),
            Err(_) => s.attempts.failures += 1,
        }
        self.disk.save(CACHE_FILE, &s.cache);
        Outcome { fetched: true, toasts }
    }

    pub fn set_theme(&self, theme: Theme) {
        let mut s = self.state();
        s.config.theme = theme;
        self.disk.save(CONFIG_FILE, &s.config);
    }

    pub fn set_motion(&self, motion: Motion) {
        let mut s = self.state();
        s.config.motion = motion;
        self.disk.save(CONFIG_FILE, &s.config);
    }

    pub fn set_cycle_themes(&self, cycle: bool) {
        let mut s = self.state();
        s.config.cycle_themes = cycle;
        self.disk.save(CONFIG_FILE, &s.config);
    }

    pub fn set_extras(&self, extras: Extras) {
        let mut s = self.state();
        s.config.extras = extras;
        self.disk.save(CONFIG_FILE, &s.config);
    }

    pub fn set_name(&self, name: &str) {
        let mut s = self.state();
        s.config.name = Some(name.trim().chars().take(40).collect());
        self.disk.save(CONFIG_FILE, &s.config);
    }

    pub fn theme(&self) -> Theme {
        self.state().config.theme
    }

    pub fn set_alerts(&self, notifications: bool, thresholds: Thresholds) -> Result<(), String> {
        thresholds.validate()?;
        let mut s = self.state();
        s.config.notifications = notifications;
        s.config.thresholds = thresholds;
        self.disk.save(CONFIG_FILE, &s.config);
        Ok(())
    }

    /// Tries a key with one request, and saves it unless it is refused, so a
    /// typo never replaces a key that works.
    pub async fn set_api_key(&self, key: &str) -> Result<Outcome, String> {
        let key = key.trim();
        if key.is_empty() || !key.chars().all(|c| c.is_ascii_graphic()) {
            return Err("Paste the key from your Weather Union dashboard.".into());
        }
        let _guard = self.in_flight.lock().await;
        let location = {
            let s = self.state();
            if s.config.api_key == key {
                return Ok(Outcome::default());
            }
            s.config.location.clone()
        };
        // On first start there is no place yet; any covered point will do.
        let probe =
            location.clone().unwrap_or(Location::Coords { name: String::new(), latitude: 12.9784, longitude: 77.6408 });
        let result = self.client.fetch(key, &probe).await;
        if result == Err(Problem::InvalidKey) {
            return Err("Weather Union didn't accept this key. Check that you copied all of it.".into());
        }
        {
            // Each key has its own quota, so the count starts again.
            let mut s = self.state();
            s.config.api_key = key.to_string();
            s.cache.quota = Default::default();
            s.attempts = Attempts::default();
            self.disk.save(CONFIG_FILE, &s.config);
        }
        match location {
            Some(location) => Ok(self.record(&location, result)),
            None => {
                let mut s = self.state();
                s.cache.quota.record(now());
                self.disk.save(CACHE_FILE, &s.cache);
                Ok(Outcome::default())
            }
        }
    }

    /// Starts a demo scene, or goes back to live data with None. Returns the
    /// alerts to preview as toasts.
    pub fn set_demo(&self, scene: Option<&str>) -> Vec<Alert> {
        let mut s = self.state();
        s.demo = scene.and_then(demo_reading);
        match &s.demo {
            Some((r, _)) if s.config.notifications => evaluate_alerts(r, &Thresholds::default()),
            _ => Vec::new(),
        }
    }

    pub fn is_hidden(&self) -> bool {
        self.state().hidden
    }

    /// Returns true if this changed anything.
    pub fn set_hidden(&self, hidden: bool) -> bool {
        std::mem::replace(&mut self.state().hidden, hidden) != hidden
    }
}

/// Ranks answers for choosing between stations. A temperature is worth the most.
fn usefulness(result: &Result<Reading, Problem>) -> u8 {
    match result {
        Ok(reading) if reading.temperature.is_some() => 3,
        Ok(_) => 2,
        Err(Problem::Unsupported) => 0,
        Err(_) => 1,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicU32, Ordering};
    use std::sync::Arc;
    use std::time::Duration;
    use tokio::io::{AsyncReadExt, AsyncWriteExt};

    const T: i64 = 1_798_000_000;
    const KEY: &str = "test-key";

    fn place() -> Location {
        Location::Coords { name: "Test".into(), latitude: 22.518, longitude: 88.363 }
    }

    fn state(reading: Reading, age: i64) -> State {
        let mut cache = Cache::default();
        cache.put(&place(), Entry { reading, fetched_at: T - age });
        State {
            config: Config { location: Some(place()), api_key: KEY.into(), ..Config::default() },
            cache,
            attempts: Attempts::default(),
            demo: None,
            hidden: false,
        }
    }

    fn dry() -> Reading {
        Reading { device_type: 1, temperature: Some(20.0), rain_intensity: Some(0.0), ..Reading::default() }
    }

    fn wet() -> Reading {
        Reading { rain_intensity: Some(0.1), ..dry() }
    }

    #[test]
    fn interval_table() {
        assert_eq!(poll_interval(false, false, false, 12), 15 * MIN);
        assert_eq!(poll_interval(true, false, true, 3), 5 * MIN);
        assert_eq!(poll_interval(false, true, false, 12), 5 * MIN);
        assert_eq!(poll_interval(false, true, true, 12), 30 * MIN);
        assert_eq!(poll_interval(false, false, true, 12), 30 * MIN);
        assert_eq!(poll_interval(false, false, false, 5), 30 * MIN);
        assert_eq!(poll_interval(false, false, false, 6), 15 * MIN);
    }

    #[test]
    fn polls_only_when_due() {
        assert!(!state(dry(), 15 * MIN - 1).should_fetch(Trigger::Poll, T, 12));
        assert!(state(dry(), 15 * MIN).should_fetch(Trigger::Poll, T, 12));
        assert!(state(wet(), 5 * MIN).should_fetch(Trigger::Poll, T, 12));
    }

    #[test]
    fn opening_at_night_uses_the_cache_ttl() {
        assert!(!state(dry(), 14 * MIN).should_fetch(Trigger::Opened, T, 2));
        assert!(state(dry(), 16 * MIN).should_fetch(Trigger::Opened, T, 2));
        assert!(!state(dry(), 16 * MIN).should_fetch(Trigger::Poll, T, 2));
    }

    #[test]
    fn manual_refresh_has_a_cooldown() {
        assert!(!state(dry(), 2 * MIN - 1).should_fetch(Trigger::Manual, T, 12));
        assert!(state(dry(), 2 * MIN).should_fetch(Trigger::Manual, T, 12));
    }

    #[test]
    fn failures_back_off() {
        let mut s = state(dry(), 60 * MIN);
        for (failures, wait) in [(1, 2), (2, 5), (3, 15), (4, 30), (9, 30)] {
            s.attempts = Attempts { last: Some(T), failures, problem: Some(Problem::Unavailable) };
            assert!(!s.should_fetch(Trigger::Poll, T + wait * MIN - 1, 12));
            assert!(s.should_fetch(Trigger::Poll, T + wait * MIN, 12));
        }
    }

    #[test]
    fn never_calls_when_it_cannot_help() {
        let mut s = state(dry(), 60 * MIN);
        s.attempts = Attempts { last: Some(T - 9999), failures: 1, problem: Some(Problem::InvalidKey) };
        assert!(!s.should_fetch(Trigger::Poll, T, 12));

        let mut s = state(dry(), 60 * MIN);
        s.cache.quota.exhaust(T);
        assert!(!s.should_fetch(Trigger::Manual, T, 12));
        assert!(s.should_fetch(Trigger::Poll, T + 86_400, 12));

        let mut s = state(dry(), 60 * MIN);
        s.demo = demo_reading("rain");
        assert!(!s.should_fetch(Trigger::Manual, T, 12));

        let mut s = state(dry(), 60 * MIN);
        s.config.location = None;
        assert!(!s.should_fetch(Trigger::Poll, T, 12));

        let mut s = state(dry(), 60 * MIN);
        s.config.api_key.clear();
        assert!(!s.should_fetch(Trigger::Manual, T, 12));
    }

    #[test]
    fn clock_moved_back_does_not_stall_updates() {
        assert!(state(dry(), -86_400).should_fetch(Trigger::Poll, T, 12));
    }

    /// A slow local stand-in for the API that counts requests.
    async fn server(status: &'static str, body: &'static str) -> (String, Arc<AtomicU32>) {
        serve(move |_| (status, body)).await
    }

    async fn serve(answer: impl Fn(&str) -> (&'static str, &'static str) + Copy + Send + 'static) -> (String, Arc<AtomicU32>) {
        let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let url = format!("http://{}", listener.local_addr().unwrap());
        let hits = Arc::new(AtomicU32::new(0));
        let counter = hits.clone();
        tokio::spawn(async move {
            while let Ok((mut socket, _)) = listener.accept().await {
                counter.fetch_add(1, Ordering::SeqCst);
                tokio::spawn(async move {
                    let mut buf = [0u8; 4096];
                    let n = socket.read(&mut buf).await.unwrap();
                    let request = String::from_utf8_lossy(&buf[..n]).to_ascii_lowercase();
                    assert!(request.contains("x-zomato-api-key: test-key"));
                    let (status, body) = answer(&request);
                    tokio::time::sleep(Duration::from_millis(50)).await;
                    let reply = format!(
                        "HTTP/1.1 {status}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{body}",
                        body.len()
                    );
                    socket.write_all(reply.as_bytes()).await.unwrap();
                });
            }
        });
        (url, hits)
    }

    fn temp_dir(name: &str) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("subdio-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        dir
    }

    fn engine(dir: &std::path::Path, url: &str) -> Engine {
        let e = Engine::new(dir.to_path_buf(), url);
        e.state().config.api_key = KEY.into();
        e
    }

    #[tokio::test(flavor = "multi_thread")]
    async fn refused_key_is_not_saved() {
        let (url, _) = server("403 Forbidden", "{}").await;
        let dir = temp_dir("bad-key");
        let e = Engine::new(dir.clone(), &url);
        assert!(e.set_api_key("  ").await.is_err());
        assert!(e.set_api_key(KEY).await.is_err());
        assert_eq!(e.snapshot().key_hint, "");
        let _ = std::fs::remove_dir_all(dir);
    }

    #[tokio::test(flavor = "multi_thread")]
    async fn first_start_goes_key_then_place() {
        let (url, hits) = server("200 OK", WET_BODY).await;
        let dir = temp_dir("first-start");
        let e = Engine::new(dir.clone(), &url);
        assert!(e.set_location(place(), vec![]).await.is_err());
        assert_eq!(hits.load(Ordering::SeqCst), 0);
        e.set_api_key(KEY).await.unwrap();
        assert!(e.snapshot().now.is_none());
        e.set_location(place(), vec![]).await.unwrap();
        assert_eq!(e.snapshot().history.len(), 1);
        assert_eq!(e.snapshot().calls_today, 2);
        std::fs::remove_dir_all(dir).unwrap();
    }

    const WET_BODY: &str = r#"{"status":"200","message":"","device_type":1,"locality_weather_data":{"temperature":24.0,"humidity":80,"wind_speed":1,"wind_direction":10,"rain_intensity":0.3,"rain_accumulation":2}}"#;

    #[tokio::test(flavor = "multi_thread")]
    async fn overlapping_triggers_share_one_request_and_one_toast() {
        let (url, hits) = server("200 OK", WET_BODY).await;
        let dir = temp_dir("dedupe");
        let e = engine(&dir, &url);
        e.state().config.location = Some(place());
        let (a, b, c) = tokio::join!(e.refresh(Trigger::Manual), e.refresh(Trigger::Poll), e.refresh(Trigger::Opened));
        assert_eq!(hits.load(Ordering::SeqCst), 1);
        assert_eq!(a.toasts.len() + b.toasts.len() + c.toasts.len(), 1);
        assert_eq!(e.snapshot().calls_today, 1);

        // A restart keeps the reading and the count, and does not call again.
        drop(e);
        let e = engine(&dir, &url);
        e.state().config.location = Some(place());
        assert!(!e.refresh(Trigger::Opened).await.fetched);
        assert_eq!(e.snapshot().calls_today, 1);
        assert_eq!(e.snapshot().now.unwrap().reading.temperature, Some(24.0));
        std::fs::remove_dir_all(dir).unwrap();
    }

    fn station(id: &str) -> Location {
        Location::Locality { name: "Town".into(), id: id.into() }
    }

    /// Stands in for four stations, each with its own trouble.
    fn town(request: &str) -> (&'static str, &'static str) {
        const DOWN: &str = r#"{"message":"temporarily unavailable","device_type":1,"locality_weather_data":{}}"#;
        const GAUGE: &str = r#"{"message":"","device_type":2,"locality_weather_data":{"rain_intensity":0,"rain_accumulation":3}}"#;
        match request {
            r if r.contains("locality_id=down") => ("200 OK", DOWN),
            r if r.contains("locality_id=gauge") => ("200 OK", GAUGE),
            r if r.contains("locality_id=full") => ("200 OK", WET_BODY),
            _ => ("403 Forbidden", "<HTML>Access Denied</HTML>"),
        }
    }

    #[tokio::test(flavor = "multi_thread")]
    async fn a_place_uses_its_first_station_with_a_temperature() {
        let (url, hits) = serve(town).await;
        let dir = temp_dir("fallbacks");
        let e = engine(&dir, &url);
        e.set_location(station("down"), vec![station("gauge"), station("full"), station("down")]).await.unwrap();
        assert_eq!(e.snapshot().location, Some(station("full")));
        assert_eq!(e.snapshot().now.unwrap().reading.temperature, Some(24.0));
        assert_eq!(e.snapshot().problem, None);
        // Three stations were asked, and every call counts.
        assert_eq!(hits.load(Ordering::SeqCst), 3);
        assert_eq!(e.snapshot().calls_today, 3);

        // Picked again within the cache time, it costs nothing.
        e.set_location(station("down"), vec![station("gauge"), station("full")]).await.unwrap();
        assert_eq!(e.snapshot().location, Some(station("full")));
        assert_eq!(hits.load(Ordering::SeqCst), 3);
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[tokio::test(flavor = "multi_thread")]
    async fn a_place_makes_do_with_a_rain_gauge() {
        let (url, _) = serve(town).await;
        let dir = temp_dir("gauge");
        let e = engine(&dir, &url);
        e.set_location(station("down"), vec![station("gauge"), station("down")]).await.unwrap();
        assert_eq!(e.snapshot().location, Some(station("gauge")));
        assert_eq!(e.snapshot().calls_today, 3);
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[tokio::test(flavor = "multi_thread")]
    async fn a_firewall_page_is_not_a_wrong_key() {
        let (url, hits) = serve(town).await;
        let dir = temp_dir("firewall");
        let e = engine(&dir, &url);
        // Asking the other stations would only make it worse.
        e.set_location(station("blocked"), vec![station("full")]).await.unwrap();
        assert_eq!(hits.load(Ordering::SeqCst), 1);
        assert_eq!(e.snapshot().problem, Some(Problem::Refused));
        // It is asked again later, which a wrong key is not.
        assert!(e.state().should_fetch(Trigger::Poll, now() + 2 * MIN, 12));
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[tokio::test(flavor = "multi_thread")]
    async fn quota_reply_trips_the_breaker() {
        let (url, hits) = server("429 Too Many Requests", "").await;
        let dir = temp_dir("quota");
        let e = engine(&dir, &url);
        e.set_location(place(), vec![]).await.unwrap();
        e.refresh(Trigger::Manual).await;
        e.refresh(Trigger::Poll).await;
        assert_eq!(hits.load(Ordering::SeqCst), 1);
        assert_eq!(e.snapshot().problem, Some(Problem::QuotaExceeded));
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[tokio::test(flavor = "multi_thread")]
    async fn uncovered_place_is_rejected_and_not_saved() {
        let (url, _) = server("400 Bad Request", "{}").await;
        let dir = temp_dir("unsupported");
        let e = engine(&dir, &url);
        assert!(e.set_location(place(), vec![]).await.is_err());
        assert!(e.snapshot().location.is_none());
        assert_eq!(e.snapshot().calls_today, 1);
        std::fs::remove_dir_all(dir).unwrap();
    }
}
