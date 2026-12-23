//! Finds places that are not in the built-in station list, with Photon, a free
//! search over OpenStreetMap. Only the typed words are sent.

use std::time::Duration;

use serde::{Deserialize, Serialize};

const PHOTON_URL: &str = "https://photon.komoot.io/api/";

#[derive(Debug, PartialEq, Serialize)]
pub struct Place {
    name: String,
    /// The district, city or state it is in.
    context: String,
    latitude: f64,
    longitude: f64,
}

#[derive(Deserialize)]
struct Answer {
    features: Vec<Feature>,
}

#[derive(Deserialize)]
struct Feature {
    properties: Properties,
    geometry: Geometry,
}

#[derive(Deserialize)]
struct Properties {
    name: Option<String>,
    city: Option<String>,
    county: Option<String>,
    state: Option<String>,
    countrycode: Option<String>,
}

#[derive(Deserialize)]
struct Geometry {
    /// Longitude first.
    coordinates: (f64, f64),
}

pub async fn find(http: &reqwest::Client, words: &str) -> Result<Vec<Place>, String> {
    let words: String = words.trim().chars().take(80).collect();
    let query = [
        ("q", words.as_str()),
        ("limit", "10"),
        ("lang", "en"),
        // India, the only country Weather Union covers.
        ("bbox", "68,6,98,37"),
        ("layer", "city"),
        ("layer", "district"),
        ("layer", "locality"),
        ("layer", "house"),
    ];
    let request = http
        .get(PHOTON_URL)
        .query(&query)
        .header("User-Agent", concat!("Subdio/", env!("CARGO_PKG_VERSION")))
        .timeout(Duration::from_secs(6));
    let failed = |_| "The online place search didn't answer.".to_string();
    let answer = request.send().await.and_then(|r| r.error_for_status()).map_err(failed)?;
    parse(&answer.text().await.map_err(failed)?)
}

fn parse(body: &str) -> Result<Vec<Place>, String> {
    let answer: Answer =
        serde_json::from_str(body).map_err(|_| "The online place search gave an unreadable answer.".to_string())?;
    let places = answer.features.into_iter().filter(|f| f.properties.countrycode.as_deref() == Some("IN"));
    Ok(places
        .filter_map(|Feature { properties: p, geometry: Geometry { coordinates: (longitude, latitude) } }| {
            let context = p.city.or(p.county).or(p.state).unwrap_or_default();
            Some(Place { name: p.name?, context, latitude, longitude })
        })
        .collect())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn keeps_named_places_in_india() {
        let body = r#"{"type":"FeatureCollection","features":[
            {"type":"Feature","properties":{"osm_id":1,"name":"India Gate","city":"New Delhi","state":"Delhi","countrycode":"IN"},"geometry":{"type":"Point","coordinates":[77.229,28.613]}},
            {"type":"Feature","properties":{"name":"Howrah","state":"West Bengal","countrycode":"IN"},"geometry":{"type":"Point","coordinates":[88.325,22.574]}},
            {"type":"Feature","properties":{"city":"Delhi","countrycode":"IN"},"geometry":{"type":"Point","coordinates":[77.2,28.6]}},
            {"type":"Feature","properties":{"name":"Lahore Gate","countrycode":"PK"},"geometry":{"type":"Point","coordinates":[74.3,31.5]}}]}"#;
        let place = |name: &str, context: &str, latitude, longitude| Place {
            name: name.into(),
            context: context.into(),
            latitude,
            longitude,
        };
        assert_eq!(
            parse(body).unwrap(),
            [place("India Gate", "New Delhi", 28.613, 77.229), place("Howrah", "West Bengal", 22.574, 88.325)]
        );
        assert_eq!(parse(r#"{"features":[]}"#).unwrap(), []);
        assert!(parse("<html>").is_err());
    }
}
