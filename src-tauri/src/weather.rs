//! Weather Union client, response parsing, derived conditions and alert rules.

use std::time::Duration;

use serde::{Deserialize, Serialize};

pub const BASE_URL: &str = "https://www.weatherunion.com/gw/weather/external/v0";

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(tag = "kind", rename_all = "snake_case")]
pub enum Location {
    Coords { name: String, latitude: f64, longitude: f64 },
    Locality { name: String, id: String },
}

impl Location {
    /// Trims and validates user input, and fills in a name when none was given.
    pub fn normalised(self) -> Result<Self, String> {
        match self {
            Location::Coords { name, latitude, longitude } => {
                if !(-90.0..=90.0).contains(&latitude) {
                    return Err("Latitude must be between -90 and 90.".into());
                }
                if !(-180.0..=180.0).contains(&longitude) {
                    return Err("Longitude must be between -180 and 180.".into());
                }
                let name = match name.trim() {
                    "" => format!("{latitude:.4}, {longitude:.4}"),
                    n => n.to_string(),
                };
                Ok(Location::Coords { name, latitude, longitude })
            }
            Location::Locality { name, id } => {
                let id = id.trim().to_string();
                if id.is_empty() || !id.chars().all(|c| c.is_ascii_alphanumeric()) {
                    return Err("Enter a locality ID such as ZWL005764.".into());
                }
                let name = match name.trim() {
                    "" => id.clone(),
                    n => n.to_string(),
                };
                Ok(Location::Locality { name, id })
            }
        }
    }

    /// Identifies the place in the cache, regardless of its display name.
    pub fn cache_key(&self) -> String {
        match self {
            Location::Coords { latitude, longitude, .. } => format!("c:{latitude:.4},{longitude:.4}"),
            Location::Locality { id, .. } => format!("l:{id}"),
        }
    }
}

/// One set of measurements. Any field can be missing: rain gauges only report
/// rain, and full stations regularly drop individual sensors.
#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
pub struct Reading {
    /// 1 = automated weather station, 2 = rain gauge.
    pub device_type: u8,
    pub temperature: Option<f64>,
    pub humidity: Option<f64>,
    pub wind_speed: Option<f64>,
    pub wind_direction: Option<f64>,
    pub rain_intensity: Option<f64>,
    pub rain_accumulation: Option<f64>,
    /// Air quality. Only some stations measure it.
    pub pm_2_5: Option<f64>,
    pub pm_10: Option<f64>,
}

impl Reading {
    pub fn is_raining(&self) -> bool {
        self.rain_intensity.is_some_and(|r| r > 0.0)
    }

    fn is_empty(&self) -> bool {
        [
            self.temperature,
            self.humidity,
            self.wind_speed,
            self.wind_direction,
            self.rain_intensity,
            self.rain_accumulation,
        ]
        .iter()
        .all(Option::is_none)
    }
}

/// Why there is no fresh reading.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Problem {
    /// Outside Weather Union's coverage, or an unknown locality ID.
    Unsupported,
    InvalidKey,
    QuotaExceeded,
    /// The firewall in front of the service turned this PC away for a while. It
    /// answers before the key is looked at, so this says nothing about the key.
    Refused,
    /// The station or the service is having trouble.
    Unavailable,
    /// The request never got an answer.
    Offline,
}

#[derive(Deserialize)]
struct RawResponse {
    #[serde(default)]
    message: String,
    #[serde(default)]
    device_type: u8,
    locality_weather_data: Option<RawData>,
}

#[derive(Deserialize)]
struct RawData {
    temperature: Option<f64>,
    humidity: Option<f64>,
    wind_speed: Option<f64>,
    wind_direction: Option<f64>,
    rain_intensity: Option<f64>,
    rain_accumulation: Option<f64>,
    aqi_pm_2_point_5: Option<f64>,
    aqi_pm_10: Option<f64>,
}

pub fn parse_response(status: u16, body: &str) -> Result<Reading, Problem> {
    match status {
        // The firewall answers with a web page, the service itself with JSON.
        403 if body.trim_start().starts_with('<') => return Err(Problem::Refused),
        401 | 403 => return Err(Problem::InvalidKey),
        429 => return Err(Problem::QuotaExceeded),
        400 | 404 => return Err(Problem::Unsupported),
        200 => {}
        _ => return Err(Problem::Unavailable),
    }
    let raw: RawResponse = serde_json::from_str(body).map_err(|_| Problem::Unavailable)?;
    let message = raw.message.to_ascii_lowercase();
    // "Not supported" replies carry zeros in place of data, so the message has
    // to be checked before the numbers are trusted.
    if message.contains("not supported") {
        return Err(Problem::Unsupported);
    }
    if message.contains("temporarily unavailable") {
        return Err(Problem::Unavailable);
    }
    let data = raw.locality_weather_data.ok_or(Problem::Unavailable)?;
    let reading = Reading {
        device_type: raw.device_type,
        temperature: data.temperature,
        humidity: data.humidity,
        wind_speed: data.wind_speed,
        wind_direction: data.wind_direction,
        rain_intensity: data.rain_intensity,
        rain_accumulation: data.rain_accumulation,
        pm_2_5: data.aqi_pm_2_point_5,
        pm_10: data.aqi_pm_10,
    };
    if reading.is_empty() {
        return Err(Problem::Unavailable);
    }
    Ok(reading)
}

pub struct Client {
    http: reqwest::Client,
    base: String,
}

impl Client {
    pub fn new(base: &str) -> Self {
        let http = reqwest::Client::builder()
            .connect_timeout(Duration::from_secs(8))
            .timeout(Duration::from_secs(15))
            .build()
            .expect("the TLS backend is compiled in");
        Self { http, base: base.to_string() }
    }

    pub fn http(&self) -> &reqwest::Client {
        &self.http
    }

    pub async fn fetch(&self, api_key: &str, location: &Location) -> Result<Reading, Problem> {
        let request = match location {
            Location::Coords { latitude, longitude, .. } => self
                .http
                .get(format!("{}/get_weather_data", self.base))
                .query(&[("latitude", latitude), ("longitude", longitude)]),
            Location::Locality { id, .. } => {
                self.http.get(format!("{}/get_locality_weather_data", self.base)).query(&[("locality_id", id)])
            }
        };
        let response = request.header("X-Zomato-Api-Key", api_key).send().await.map_err(|_| Problem::Offline)?;
        let status = response.status().as_u16();
        let body = response.text().await.map_err(|_| Problem::Offline)?;
        parse_response(status, &body)
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Condition {
    ClearDay,
    ClearNight,
    Rain,
    HeavyRain,
    Windy,
    HumidHaze,
}

const HEAVY_RAIN: f64 = 0.25; // mm/min
const WINDY: f64 = 8.0; // m/s
const HUMID: f64 = 85.0; // %

/// Picks the most noticeable condition. `hour` is the local hour, 0 to 23.
pub fn derive_condition(r: &Reading, hour: u32) -> Condition {
    let rain = r.rain_intensity.unwrap_or(0.0);
    if rain > HEAVY_RAIN {
        Condition::HeavyRain
    } else if rain > 0.0 {
        Condition::Rain
    } else if r.wind_speed.is_some_and(|w| w >= WINDY) {
        Condition::Windy
    } else if r.humidity.is_some_and(|h| h >= HUMID) {
        Condition::HumidHaze
    } else if (6..18).contains(&hour) {
        Condition::ClearDay
    } else {
        Condition::ClearNight
    }
}

/// The words under the big number. With no humidity sensor all we know is that
/// it isn't raining, so the label says only that.
pub fn condition_label(c: Condition, r: &Reading) -> &'static str {
    match c {
        Condition::HeavyRain => "Heavy rain",
        Condition::Rain => "Rain",
        Condition::Windy => "Windy",
        Condition::HumidHaze => "Humid haze",
        _ if r.humidity.is_none() => "No rain",
        Condition::ClearDay => "Clear",
        Condition::ClearNight => "Clear night",
    }
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct Thresholds {
    pub rain: f64,
    pub heavy_rain: f64,
    pub heat: f64,
    pub cold: f64,
    pub wind: f64,
}

impl Default for Thresholds {
    fn default() -> Self {
        Self { rain: 0.05, heavy_rain: 0.25, heat: 38.0, cold: 8.0, wind: 10.0 }
    }
}

impl Thresholds {
    pub fn validate(&self) -> Result<(), String> {
        let all = [self.rain, self.heavy_rain, self.heat, self.cold, self.wind];
        if all.iter().any(|v| !v.is_finite()) {
            return Err("Every alert level needs a number.".into());
        }
        if self.rain < 0.0 || self.heavy_rain < self.rain {
            return Err("Heavy rain must be at or above the rain level.".into());
        }
        if self.cold >= self.heat {
            return Err("The cold level must be below the heat level.".into());
        }
        if self.wind <= 0.0 {
            return Err("The wind level must be above zero.".into());
        }
        Ok(())
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, PartialOrd, Ord, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum AlertKind {
    HeavyRain,
    Rain,
    Heat,
    Cold,
    Wind,
}

#[derive(Debug, Clone, PartialEq, Serialize)]
pub struct Alert {
    pub kind: AlertKind,
    pub title: &'static str,
    pub detail: String,
}

/// Active alerts, most urgent first.
pub fn evaluate_alerts(r: &Reading, t: &Thresholds) -> Vec<Alert> {
    let mut out = Vec::new();
    let mut push = |kind, title, detail| out.push(Alert { kind, title, detail });
    match r.rain_intensity {
        Some(v) if v > t.heavy_rain => push(AlertKind::HeavyRain, "Heavy rain", format!("{v:.2} mm/min")),
        Some(v) if v > t.rain => push(AlertKind::Rain, "Rain starting", format!("{v:.2} mm/min")),
        _ => {}
    }
    if let Some(v) = r.temperature {
        if v >= t.heat {
            push(AlertKind::Heat, "Extreme heat", format!("{v:.1}°C"));
        } else if v <= t.cold {
            push(AlertKind::Cold, "Cold wave", format!("{v:.1}°C"));
        }
    }
    if let Some(v) = r.wind_speed.filter(|v| *v >= t.wind) {
        push(AlertKind::Wind, "High wind", format!("{:.0} km/h", v * 3.6));
    }
    out
}

/// Sample readings for Demo Mode, run through the same alert rules as live data.
pub fn demo_reading(scene: &str) -> Option<(Reading, Condition)> {
    let station = |t, h, w, d, rain, acc| Reading {
        device_type: 1,
        temperature: Some(t),
        humidity: Some(h),
        wind_speed: Some(w),
        wind_direction: Some(d),
        rain_intensity: Some(rain),
        rain_accumulation: Some(acc),
        pm_2_5: Some(38.0),
        pm_10: Some(72.0),
    };
    Some(match scene {
        "clear_day" => (station(27.4, 48.0, 2.1, 140.0, 0.0, 0.0), Condition::ClearDay),
        "clear_night" => (station(19.2, 61.0, 1.2, 20.0, 0.0, 0.0), Condition::ClearNight),
        "rain" => (station(24.6, 88.0, 3.8, 200.0, 0.12, 6.4), Condition::Rain),
        "heavy_rain" => (station(23.1, 96.0, 6.5, 215.0, 0.62, 41.8), Condition::HeavyRain),
        "windy" => (station(25.8, 55.0, 12.4, 285.0, 0.0, 0.0), Condition::Windy),
        "humid_haze" => (station(31.3, 91.0, 0.6, 90.0, 0.0, 0.0), Condition::HumidHaze),
        "extreme_heat" => (station(41.7, 22.0, 3.0, 300.0, 0.0, 0.0), Condition::ClearDay),
        "cold_wave" => (station(5.9, 70.0, 2.4, 350.0, 0.0, 0.0), Condition::ClearNight),
        "rain_gauge" => (
            Reading { device_type: 2, rain_intensity: Some(0.0), rain_accumulation: Some(3.2), ..Reading::default() },
            Condition::ClearDay,
        ),
        _ => return None,
    })
}

/// A made-up day leading up to a demo reading: (seconds ago, reading) pairs,
/// oldest first. Warm in the afternoon, with a shower a few hours back.
pub fn demo_day(now: &Reading) -> Vec<(i64, Reading)> {
    (0..=47)
        .rev()
        .map(|slot| {
            let ago = slot as f64 / 2.0;
            let swing = ((ago / 24.0) * std::f64::consts::TAU).cos() - 1.0;
            let shower = if (5.0..8.5).contains(&ago) { 0.3 - (ago - 6.5).abs() * 0.1 } else { 0.0 };
            let earlier = Reading {
                temperature: now.temperature.map(|t| t - swing * 3.4),
                humidity: now.humidity.map(|h| (h + swing * 9.0).clamp(20.0, 100.0)),
                wind_direction: now.wind_direction.map(|d| (d + ago * 4.0) % 360.0),
                rain_intensity: Some(shower),
                rain_accumulation: now.rain_accumulation.map(|a| if ago < 5.0 { a } else { 0.0 }),
                ..now.clone()
            };
            (slot * 30 * 60, if slot == 0 { now.clone() } else { earlier })
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    // Bodies captured from the live API on 2026-12-23.
    const STATION: &str = r#"{"status":"200","message":"","device_type":1,"locality_weather_data":{"temperature":19.15,"humidity":90.87,"wind_speed":null,"wind_direction":270,"rain_intensity":0,"rain_accumulation":0,"aqi_pm_10":null,"aqi_pm_2_point_5":null}}"#;
    const GAUGE: &str = r#"{"status":"200","message":"","device_type":2,"locality_weather_data":{"temperature":null,"humidity":null,"wind_speed":null,"wind_direction":null,"rain_intensity":0,"rain_accumulation":0.2,"aqi_pm_10":null,"aqi_pm_2_point_5":null}}"#;
    const UNSUPPORTED: &str = r#"{"status":"400","message":"latitude longitude not supported. refer to the api doc for supported areas","device_type":0,"locality_weather_data":{"temperature":null,"humidity":0,"wind_speed":0,"wind_direction":0,"rain_intensity":0,"rain_accumulation":0,"aqi_pm_10":0,"aqi_pm_2_point_5":0}}"#;
    const DOWN: &str = r#"{"status":"200","message":"temporarily unavailable","device_type":1,"locality_weather_data":{"temperature":null,"humidity":null,"wind_speed":null,"wind_direction":null,"rain_intensity":null,"rain_accumulation":null}}"#;

    #[test]
    fn parses_station_with_a_missing_sensor() {
        let r = parse_response(200, STATION).unwrap();
        assert_eq!((r.device_type, r.temperature, r.wind_speed), (1, Some(19.15), None));
        assert_eq!(r.pm_2_5, None);
    }

    #[test]
    fn parses_air_quality() {
        let body = STATION.replace(r#""aqi_pm_10":null"#, r#""aqi_pm_10":80"#);
        assert_eq!(parse_response(200, &body).unwrap().pm_10, Some(80.0));
    }

    #[test]
    fn parses_rain_gauge() {
        let r = parse_response(200, GAUGE).unwrap();
        assert_eq!((r.device_type, r.temperature, r.rain_accumulation), (2, None, Some(0.2)));
    }

    #[test]
    fn maps_every_failure() {
        assert_eq!(parse_response(400, UNSUPPORTED), Err(Problem::Unsupported));
        // The documented form: the same message under HTTP 200, with zeros for data.
        assert_eq!(parse_response(200, UNSUPPORTED), Err(Problem::Unsupported));
        assert_eq!(parse_response(200, DOWN), Err(Problem::Unavailable));
        assert_eq!(parse_response(403, "{}"), Err(Problem::InvalidKey));
        assert_eq!(parse_response(403, "<HTML><HEAD>\n<TITLE>Access Denied"), Err(Problem::Refused));
        assert_eq!(parse_response(429, ""), Err(Problem::QuotaExceeded));
        assert_eq!(parse_response(500, "oops"), Err(Problem::Unavailable));
        assert_eq!(parse_response(200, "<html>"), Err(Problem::Unavailable));
    }

    fn reading(rain: f64, wind: f64, humidity: f64) -> Reading {
        Reading {
            device_type: 1,
            rain_intensity: Some(rain),
            wind_speed: Some(wind),
            humidity: Some(humidity),
            ..Reading::default()
        }
    }

    #[test]
    fn conditions_follow_priority() {
        assert_eq!(derive_condition(&reading(0.3, 20.0, 99.0), 12), Condition::HeavyRain);
        assert_eq!(derive_condition(&reading(0.01, 20.0, 99.0), 12), Condition::Rain);
        assert_eq!(derive_condition(&reading(0.0, 9.0, 99.0), 12), Condition::Windy);
        assert_eq!(derive_condition(&reading(0.0, 1.0, 90.0), 12), Condition::HumidHaze);
        assert_eq!(derive_condition(&reading(0.0, 1.0, 50.0), 12), Condition::ClearDay);
        assert_eq!(derive_condition(&reading(0.0, 1.0, 50.0), 23), Condition::ClearNight);
    }

    #[test]
    fn gauge_never_claims_a_clear_sky() {
        let r = parse_response(200, GAUGE).unwrap();
        assert_eq!(condition_label(derive_condition(&r, 12), &r), "No rain");
    }

    #[test]
    fn alert_boundaries() {
        let t = Thresholds::default();
        let kinds = |r: &Reading| evaluate_alerts(r, &t).iter().map(|a| a.kind).collect::<Vec<_>>();
        assert!(kinds(&reading(0.05, 9.9, 50.0)).is_empty());
        assert_eq!(kinds(&reading(0.06, 10.0, 50.0)), [AlertKind::Rain, AlertKind::Wind]);
        assert_eq!(kinds(&reading(0.25, 0.0, 50.0)), [AlertKind::Rain]);
        assert_eq!(kinds(&reading(0.26, 0.0, 50.0)), [AlertKind::HeavyRain]);
        let temp = |v| Reading { temperature: Some(v), ..Reading::default() };
        assert_eq!(kinds(&temp(38.0)), [AlertKind::Heat]);
        assert_eq!(kinds(&temp(8.0)), [AlertKind::Cold]);
        assert!(kinds(&temp(37.9)).is_empty());
        assert!(kinds(&Reading::default()).is_empty());
    }

    #[test]
    fn locations_are_validated() {
        let coords = |latitude| Location::Coords { name: " ".into(), latitude, longitude: 88.363 };
        assert!(coords(91.0).normalised().is_err());
        assert!(coords(f64::NAN).normalised().is_err());
        assert!(matches!(coords(22.518).normalised().unwrap(),
            Location::Coords { name, .. } if name == "22.5180, 88.3630"));
        assert!(Location::Locality { name: String::new(), id: "a&b".into() }.normalised().is_err());
    }
}
