import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";
import { distance, nearly, Places } from "../src/places.ts";

const places = new Places(readFileSync(new URL("../src/stations.txt", import.meta.url), "utf8"));
const titles = (typed: string) => places.search(typed, 5).map((s) => `${s.title}, ${s.detail}`);
const first = (typed: string) => places.search(typed, 5)[0]?.title;

test("every station has a place on the map near its city", () => {
  assert.equal(places.stations.length, 580);
  for (const s of places.stations) {
    assert.match(s.id, /^ZWL\d{6}$/);
    const city = places.city(s.city);
    assert.ok(city && city.stations.length > 0, `${s.city} has no stations within reach`);
    assert.ok(distance(s, city.stations[0]!) < 100, `${s.name} is not near ${s.city}`);
  }
});

test("a city comes before its areas, and those are the central ones", () => {
  const [city, ...areas] = places.search("kolkata", 5);
  assert.equal(city?.title, "Kolkata");
  assert.equal(areas.length, 4);
  assert.ok(areas.every((a) => a.detail === "Kolkata"));
});

test("a few letters are enough", () => {
  assert.equal(first("kol"), "Kolkata");
  assert.equal(first("beng"), "Bengaluru");
  assert.equal(first("kora"), "Koramangala");
  assert.equal(first("bandra"), "Bandra West");
  assert.equal(first("hauz"), "Hauz Khas");
});

test("old and other names work", () => {
  for (const [typed, name] of [
    ["calcutta", "Kolkata"], ["bombay", "Mumbai"], ["bangalore", "Bengaluru"], ["madras", "Chennai"],
    ["gurgaon", "Gurugram"], ["vizag", "Visakhapatnam"], ["trivandrum", "Thiruvananthapuram"], ["cochin", "Kochi"],
    ["new delhi", "Delhi"], ["baroda", "Vadodara"], ["mysore", "Mysuru"],
  ]) assert.equal(first(typed!), name, typed);
});

test("an area can be narrowed down by its city", () => {
  assert.equal(titles("sector 18 noida")[0], "Sector 18, Noida");
  assert.equal(titles("sector 18 gurgaon")[0], "Sector 18, Gurugram");
  assert.equal(titles("model town ludh")[0], "Model Town, Ludhiana");
  assert.equal(titles("mg road")[0], "MG Road, Bengaluru");
});

test("typos are forgiven, but only when nothing fits exactly", () => {
  assert.equal(first("kolkatta"), "Kolkata");
  assert.equal(first("banglore"), "Bengaluru");
  assert.equal(first("koramangla"), "Koramangala");
  assert.equal(first("hydrabad"), "Hyderabad");
  assert.equal(first("mumabi"), "Mumbai");
  assert.ok(!nearly("goa", "gota"), "short words are taken as they are");
  assert.ok(!nearly("sector5", "sector6"), "so are numbers");
});

test("nonsense finds nothing", () => {
  assert.deepEqual(places.search("zzzzqq", 5), []);
  assert.deepEqual(places.search("  ,. ", 5), []);
  assert.deepEqual(places.search("कोलकाता", 5), []);
});

test("a city prefers stations with a thermometer", () => {
  for (const name of ["Delhi", "Kolkata", "Mumbai", "Bengaluru", "Hyderabad", "Chennai", "Pune"]) {
    assert.equal(places.city(name)?.stations[0]?.kind, "full", name);
  }
  assert.equal(places.city("Jaipur")?.rainOnly, true);
  assert.equal(places.city("Jaipur")?.stations.length, 1);
});

test("a landmark uses stations nearby, once, and only if there are any", () => {
  const gate = { name: "India Gate", context: "New Delhi", latitude: 28.6129, longitude: 77.2295 };
  const twin = { ...gate, latitude: 28.614 };
  const far = { name: "Leh", context: "Ladakh", latitude: 34.1526, longitude: 77.5771 };
  const found = places.locate([gate, twin, far], 5);
  assert.equal(found.length, 1);
  assert.ok(found[0]!.stations.every((s) => distance(gate, s) <= 8));
});

test("searching is far quicker than a frame", () => {
  const typed = ["k", "ko", "kol", "sector 1", "kolkatta", "xyzzyplugh"];
  const began = performance.now();
  for (let i = 0; i < 50; i++) for (const t of typed) places.search(t, 5);
  const each = (performance.now() - began) / (50 * typed.length);
  console.log(`${each.toFixed(2)} ms per search`);
  assert.ok(each < 8);
});
