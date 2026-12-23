import assert from "node:assert/strict";
import { test } from "node:test";
import { cloudChange, cloudHeight, cloudsNear, cloudWord } from "../src/details.ts";

const hour = (at: number, cover = 50, low = 0, mid = 0, high = 0) => ({ at, cover, low, mid, high });

test("clouds come from the closest hour, never one far away", () => {
  const hours = [hour(0), hour(3600), hour(7200)];
  assert.equal(cloudsNear(hours, 5000)?.at, 3600);
  assert.equal(cloudsNear(hours, 12_600)?.at, 7200);
  assert.equal(cloudsNear(hours, 20_000), null);
  assert.equal(cloudsNear([], 0), null);
});

test("cloud cover in words", () => {
  assert.deepEqual([0, 20, 50, 80, 98].map(cloudWord), ["Clear", "Mostly clear", "Partly cloudy", "Mostly cloudy", "Overcast"]);
  assert.equal(cloudHeight(hour(0, 98, 0, 0, 98))[0], "High");
  assert.equal(cloudHeight(hour(0, 98, 90, 20, 98))[0], "High");
  assert.equal(cloudHeight(hour(0, 98, 98, 20, 98))[0], "Low");
  assert.equal(cloudHeight(hour(0, 4, 4, 0, 0))[0], "—");
  assert.deepEqual([20, 55, 90].map((later) => cloudChange(55, later)), ["Less cloud", "About the same", "More cloud"]);
});
