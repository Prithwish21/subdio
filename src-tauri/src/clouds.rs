//! Cloud cover, which Weather Union's stations don't measure. It comes from
//! Open-Meteo's weather models, hour by hour. Only a rounded position is sent.

use std::time::Duration;

use serde::{Deserialize, Serialize};

const FORECAST_URL: &str = "https://api.open-meteo.com/v1/forecast";

/// How much of the sky is covered, in percent, in total and at each height.
#[derive(Debug, PartialEq, Serialize)]
pub struct Hour {
    at: i64,
    cover: f32,
    low: f32,
    mid: f32,
    high: f32,
}

#[derive(Deserialize)]
struct Answer {
    hourly: Hourly,
}

#[derive(Deserialize)]
struct Hourly {
    time: Vec<i64>,
    cloud_cover: Vec<Option<f32>>,
    cloud_cover_low: Vec<Option<f32>>,
    cloud_cover_mid: Vec<Option<f32>>,
    cloud_cover_high: Vec<Option<f32>>,
}

/// The last 24 hours and the next few.
pub async fn fetch(http: &reqwest::Client, latitude: f64, longitude: f64) -> Result<Vec<Hour>, String> {
    // About a kilometre, which is finer than the models are.
    let query = [
        ("latitude", format!("{latitude:.2}")),
        ("longitude", format!("{longitude:.2}")),
        ("hourly", "cloud_cover,cloud_cover_low,cloud_cover_mid,cloud_cover_high".into()),
        ("past_hours", "25".into()),
        ("forecast_hours", "6".into()),
        ("timeformat", "unixtime".into()),
    ];
    let request = http
        .get(FORECAST_URL)
        .query(&query)
        .header("User-Agent", concat!("Subdio/", env!("CARGO_PKG_VERSION")))
        .timeout(Duration::from_secs(8));
    let failed = |_| "The cloud service didn't answer.".to_string();
    let answer = request.send().await.and_then(|r| r.error_for_status()).map_err(failed)?;
    parse(&answer.text().await.map_err(failed)?)
}

fn parse(body: &str) -> Result<Vec<Hour>, String> {
    let Answer { hourly: h } =
        serde_json::from_str(body).map_err(|_| "The cloud service gave an unreadable answer.".to_string())?;
    let value = |list: &[Option<f32>], i: usize| list.get(i).copied().flatten();
    let hours = h.time.iter().enumerate().filter_map(|(i, &at)| {
        Some(Hour {
            at,
            cover: value(&h.cloud_cover, i)?,
            low: value(&h.cloud_cover_low, i)?,
            mid: value(&h.cloud_cover_mid, i)?,
            high: value(&h.cloud_cover_high, i)?,
        })
    });
    Ok(hours.collect())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn skips_hours_without_a_value() {
        let body = r#"{"latitude":22.53,"hourly_units":{"time":"unixtime"},"hourly":{"time":[3600,7200,10800],
            "cloud_cover":[98,null,12],"cloud_cover_low":[0,1,2],"cloud_cover_mid":[5,1,0],"cloud_cover_high":[98,1,10]}}"#;
        let hour = |at, cover, low, mid, high| Hour { at, cover, low, mid, high };
        assert_eq!(parse(body).unwrap(), [hour(3600, 98.0, 0.0, 5.0, 98.0), hour(10800, 12.0, 2.0, 0.0, 10.0)]);
        assert!(parse("<html>").is_err());
    }
}
