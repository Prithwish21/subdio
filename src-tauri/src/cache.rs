//! Everything kept on disk in %APPDATA%: settings, the last reading for each
//! place, the daily call counter and the alert cooldowns.

use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::{fs, io};

use chrono::{DateTime, FixedOffset};
use serde::{de::DeserializeOwned, Deserialize, Serialize};

use crate::weather::{AlertKind, Location, Reading, Thresholds};

pub const DAILY_LIMIT: u32 = 1000;
const MAX_PLACES: usize = 20;
const ALERT_COOLDOWN: i64 = 3 * 60 * 60;
const HISTORY_SPAN: i64 = 24 * 60 * 60;
/// Readings closer together than this share one place in the history.
const HISTORY_STEP: i64 = 9 * 60;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Theme {
    #[default]
    Black,
    White,
    Monsoon,
    Indigo,
    Marigold,
    Lotus,
}

impl Theme {
    /// Matches `--bg` in styles.css, for the native window behind the page.
    pub fn background(self) -> (u8, u8, u8) {
        match self {
            Theme::Black => (0x00, 0x00, 0x00),
            Theme::White => (0xff, 0xff, 0xff),
            Theme::Monsoon => (0x12, 0x30, 0x3a),
            Theme::Indigo => (0x20, 0x20, 0x5a),
            Theme::Marigold => (0xf6, 0xb1, 0x1f),
            Theme::Lotus => (0xf6, 0xcc, 0xd6),
        }
    }
}

/// Optional parts of the page, below the current weather.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct Extras {
    pub details: bool,
    pub map: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Motion {
    /// 30 frames a second.
    Normal,
    /// As many frames as the display can show.
    #[default]
    Smooth,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct Config {
    /// None until the user has been asked. Empty if they skipped the question.
    pub name: Option<String>,
    /// Empty until the user enters their own key.
    pub api_key: String,
    pub theme: Theme,
    pub motion: Motion,
    /// The top button steps through every theme instead of light and dark.
    pub cycle_themes: bool,
    pub extras: Extras,
    /// None until the user picks a place on first start.
    pub location: Option<Location>,
    pub notifications: bool,
    pub thresholds: Thresholds,
}

impl Default for Config {
    fn default() -> Self {
        Self {
            name: None,
            api_key: String::new(),
            theme: Theme::default(),
            motion: Motion::default(),
            cycle_themes: false,
            extras: Extras::default(),
            location: None,
            notifications: true,
            thresholds: Thresholds::default(),
        }
    }
}

impl Config {
    /// Enough of the key to recognise it, never the whole thing.
    pub fn key_hint(&self) -> String {
        if self.api_key.is_empty() {
            return String::new();
        }
        let chars: Vec<char> = self.api_key.chars().collect();
        if chars.len() < 12 {
            return "••••".into();
        }
        let part = |s: &[char]| s.iter().collect::<String>();
        format!("{}…{}", part(&chars[..4]), part(&chars[chars.len() - 4..]))
    }
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Entry {
    pub reading: Reading,
    pub fetched_at: i64,
}

/// Calls made since midnight IST, which is when Weather Union resets its quota.
#[derive(Debug, Clone, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct Quota {
    day: String,
    used: u32,
    exhausted: bool,
}

impl Quota {
    fn roll(&mut self, now: i64) {
        let today = ist_day(now);
        if self.day != today {
            *self = Quota { day: today, ..Quota::default() };
        }
    }

    pub fn record(&mut self, now: i64) {
        self.roll(now);
        self.used += 1;
    }

    pub fn exhaust(&mut self, now: i64) {
        self.roll(now);
        self.exhausted = true;
    }

    pub fn used(&self, now: i64) -> u32 {
        if self.day == ist_day(now) {
            self.used
        } else {
            0
        }
    }

    pub fn blocked(&self, now: i64) -> bool {
        self.day == ist_day(now) && (self.exhausted || self.used >= DAILY_LIMIT)
    }
}

fn ist_day(now: i64) -> String {
    let ist = FixedOffset::east_opt(5 * 3600 + 1800).expect("valid offset");
    DateTime::from_timestamp(now, 0).unwrap_or_default().with_timezone(&ist).format("%Y-%m-%d").to_string()
}

#[derive(Debug, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct Cache {
    places: HashMap<String, Entry>,
    /// The last day of readings, oldest first, for one place only.
    history: Vec<Entry>,
    history_place: String,
    pub quota: Quota,
    notified: HashMap<AlertKind, i64>,
}

impl Cache {
    pub fn get(&self, location: &Location) -> Option<&Entry> {
        self.places.get(&location.cache_key())
    }

    pub fn put(&mut self, location: &Location, entry: Entry) {
        let key = location.cache_key();
        if self.history_place != key {
            self.history.clear();
            self.history_place = key.clone();
        }
        let now = entry.fetched_at;
        self.history.retain(|e| (0..HISTORY_SPAN).contains(&(now - e.fetched_at)));
        // The newest reading always shows; it stays only if it is far enough from the one before.
        if let [.., before, last] = self.history.as_slice() {
            if last.fetched_at - before.fetched_at < HISTORY_STEP {
                self.history.pop();
            }
        }
        self.history.push(entry.clone());

        self.places.insert(key, entry);
        while self.places.len() > MAX_PLACES {
            let oldest = self.places.iter().min_by_key(|(_, e)| e.fetched_at).map(|(k, _)| k.clone());
            match oldest {
                Some(k) => self.places.remove(&k),
                None => break,
            };
        }
    }

    pub fn history(&self, location: &Location, now: i64) -> &[Entry] {
        if self.history_place != location.cache_key() {
            return &[];
        }
        let start = self.history.partition_point(|e| elapsed(now, e.fetched_at) >= HISTORY_SPAN);
        &self.history[start..]
    }

    /// True if a toast for this alert may go out now, and starts its cooldown.
    pub fn claim_notification(&mut self, kind: AlertKind, now: i64) -> bool {
        let ready = self.notified.get(&kind).is_none_or(|t| elapsed(now, *t) >= ALERT_COOLDOWN);
        if ready {
            self.notified.insert(kind, now);
        }
        ready
    }
}

/// Seconds since `then`. A timestamp in the future means the clock was moved
/// back, so it counts as infinitely old rather than blocking updates.
pub fn elapsed(now: i64, then: i64) -> i64 {
    if then > now {
        i64::MAX
    } else {
        now - then
    }
}

pub struct Disk {
    dir: PathBuf,
}

impl Disk {
    pub fn new(dir: PathBuf) -> Self {
        Self { dir }
    }

    /// A missing or damaged file falls back to defaults: the app must always start.
    pub fn load<T: DeserializeOwned + Default>(&self, name: &str) -> T {
        fs::read_to_string(self.dir.join(name)).ok().and_then(|s| serde_json::from_str(&s).ok()).unwrap_or_default()
    }

    pub fn save<T: Serialize>(&self, name: &str, value: &T) {
        if let Err(e) = self.try_save(&self.dir.join(name), value) {
            eprintln!("could not save {name}: {e}");
        }
    }

    /// Writes beside the target and renames, so a crash can't leave half a file.
    fn try_save<T: Serialize>(&self, path: &Path, value: &T) -> io::Result<()> {
        fs::create_dir_all(&self.dir)?;
        let tmp = path.with_extension("tmp");
        fs::write(&tmp, serde_json::to_vec(value)?)?;
        fs::rename(tmp, path)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    // 2026-12-23 18:29:59 UTC is one second before midnight in India.
    const BEFORE_MIDNIGHT: i64 = 1_798_050_599;

    #[test]
    fn quota_resets_at_midnight_ist() {
        let mut q = Quota::default();
        q.record(BEFORE_MIDNIGHT);
        q.exhaust(BEFORE_MIDNIGHT);
        assert_eq!(q.used(BEFORE_MIDNIGHT), 1);
        assert!(q.blocked(BEFORE_MIDNIGHT));
        assert_eq!(q.used(BEFORE_MIDNIGHT + 1), 0);
        assert!(!q.blocked(BEFORE_MIDNIGHT + 1));
    }

    #[test]
    fn quota_stops_at_the_limit() {
        let mut q = Quota::default();
        (0..DAILY_LIMIT).for_each(|_| q.record(0));
        assert!(q.blocked(0));
    }

    #[test]
    fn toasts_have_a_cooldown_per_kind() {
        let mut c = Cache::default();
        assert!(c.claim_notification(AlertKind::Rain, 1000));
        assert!(!c.claim_notification(AlertKind::Rain, 1000 + ALERT_COOLDOWN - 1));
        assert!(c.claim_notification(AlertKind::HeavyRain, 1001));
        assert!(c.claim_notification(AlertKind::Rain, 1000 + ALERT_COOLDOWN));
    }

    #[test]
    fn files_round_trip_and_survive_damage() {
        let dir = std::env::temp_dir().join(format!("subdio-cache-{}", std::process::id()));
        let disk = Disk::new(dir.clone());
        let place = Location::Locality { name: "X".into(), id: "ZWL1".into() };
        let mut cache = Cache::default();
        cache.put(&place, Entry { reading: Reading::default(), fetched_at: 7 });
        cache.claim_notification(AlertKind::Rain, 5);
        disk.save("cache.json", &cache);
        disk.save("cache.json", &cache);
        assert_eq!(disk.load::<Cache>("cache.json").get(&place).unwrap().fetched_at, 7);
        fs::write(dir.join("cache.json"), "{broken").unwrap();
        assert!(disk.load::<Cache>("cache.json").get(&place).is_none());
        fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn old_places_are_dropped() {
        let mut cache = Cache::default();
        let place = |i: usize| Location::Locality { name: String::new(), id: format!("Z{i}") };
        for i in 0..=MAX_PLACES {
            cache.put(&place(i), Entry { reading: Reading::default(), fetched_at: i as i64 });
        }
        assert!(cache.get(&place(0)).is_none());
        assert!(cache.get(&place(MAX_PLACES)).is_some());
    }

    #[test]
    fn key_is_masked() {
        let config = |key: &str| Config { api_key: key.into(), ..Config::default() };
        assert_eq!(config("abcd0123456789wxyz").key_hint(), "abcd…wxyz");
        assert_eq!(config("short").key_hint(), "••••");
        assert_eq!(config("").key_hint(), "");
    }

    #[test]
    fn history_keeps_one_day_for_one_place() {
        let mut cache = Cache::default();
        let place = |id: &str| Location::Locality { name: String::new(), id: id.into() };
        let at = |t: i64| Entry { reading: Reading::default(), fetched_at: t };
        for t in (0..=26 * 3600).step_by(300) {
            cache.put(&place("A"), at(t));
        }
        let now = 26 * 3600;
        let kept = cache.history(&place("A"), now);
        assert!(kept.first().unwrap().fetched_at > now - HISTORY_SPAN);
        assert_eq!(kept.last().unwrap().fetched_at, now);
        assert!((130..=161).contains(&kept.len()), "{} readings", kept.len());
        assert!(kept.windows(2).all(|w| w[0].fetched_at < w[1].fetched_at));
        assert!(cache.history(&place("B"), now).is_empty());
        cache.put(&place("B"), at(now + 1));
        assert_eq!(cache.history(&place("B"), now + 1).len(), 1);
    }
}
