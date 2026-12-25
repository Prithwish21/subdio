<?php
/* Live weather for the app's window on the first page. The key stays on this
   server. Every answer is kept for a while, so many visitors cost few requests. */

declare(strict_types=1);
require __DIR__ . '/puzzle/lib.php';

const FRESH = 15 * 60;
/* The six cities further down the first page (in build.mjs) take turns less often. */
const CITIES = ['ZWL004692', 'ZWL005190', 'ZWL003387', 'ZWL002918', 'ZWL009194', 'ZWL009096', 'ZWL004800', 'ZWL004079', 'ZWL008208', 'ZWL003467', 'ZWL004924'];
const CITIES_FRESH = 30 * 60;
const RETRY = 5 * 60;
/* After a refusal or a used-up quota nobody asks again for this long. */
const PAUSE = 30 * 60;
const DAY = 86400;
/* Requests a day, of the 1,000 a key has. The place shown first may use a few more. */
const LIMIT = 600;
const FIRST = 'ZWL006995';
const FIRST_EXTRA = 100;

header('Content-Type: application/json');
header('Cache-Control: no-store');
header('X-Content-Type-Options: nosniff');

function reply(array $answer): void
{
    exit(json_encode($answer));
}

/** Opens a small file for this visitor alone and reads what is in it. */
function open_file(string $name): array
{
    $handle = @fopen(DATA . "/$name.php", 'c+');
    if (!$handle || !flock($handle, LOCK_EX)) {
        reply(['problem' => 'unavailable']);
    }
    $saved = json_decode(substr((string) stream_get_contents($handle), strlen(GUARD)), true);
    return [$handle, is_array($saved) ? $saved : []];
}

function close_file($handle, array $data): void
{
    ftruncate($handle, 0);
    rewind($handle);
    fwrite($handle, GUARD . json_encode($data));
    fclose($handle);
}

/** Counts a request, unless today's share is used up or there is a pause. */
function allowed(string $id): bool
{
    [$handle, $day] = open_file('live-day');
    $today = gmdate('Y-m-d');
    $count = ($day['day'] ?? '') === $today ? (int) $day['count'] : 0;
    $pause = (int) ($day['pause'] ?? 0);
    $free = $count < LIMIT + ($id === FIRST ? FIRST_EXTRA : 0) && time() >= $pause;
    close_file($handle, ['day' => $today, 'count' => $count + ($free ? 1 : 0), 'pause' => $pause]);
    return $free;
}

function pause(): void
{
    [$handle, $day] = open_file('live-day');
    close_file($handle, ['pause' => time() + PAUSE] + $day);
}

/** Asks Weather Union: a reading, or the name of the problem. */
function ask(string $id, string $key)
{
    if (!function_exists('curl_init')) {
        return 'unavailable';
    }
    $curl = curl_init('https://www.weatherunion.com/gw/weather/external/v0/get_locality_weather_data?locality_id=' . $id);
    curl_setopt_array($curl, [
        CURLOPT_RETURNTRANSFER => true,
        CURLOPT_CONNECTTIMEOUT => 5,
        CURLOPT_TIMEOUT => 10,
        CURLOPT_HTTPHEADER => ['X-Zomato-Api-Key: ' . $key, 'Accept: application/json'],
    ]);
    $body = curl_exec($curl);
    $status = curl_getinfo($curl, CURLINFO_RESPONSE_CODE);
    if (!is_string($body) || !$status) {
        return 'offline';
    }
    if ($status === 403 && strpos(ltrim($body), '<') === 0) {
        return 'refused';
    }
    if ($status === 401 || $status === 403) {
        return 'invalid_key';
    }
    if ($status === 429) {
        return 'quota_exceeded';
    }
    $answer = json_decode($body, true);
    $data = is_array($answer) ? ($answer['locality_weather_data'] ?? null) : null;
    $message = is_array($answer) ? strtolower((string) ($answer['message'] ?? '')) : '';
    if ($status === 400 || $status === 404 || strpos($message, 'not supported') !== false) {
        return 'unsupported';
    }
    if ($status !== 200 || !is_array($data) || strpos($message, 'temporarily unavailable') !== false) {
        return 'unavailable';
    }
    $reading = [];
    foreach (['temperature', 'humidity', 'wind_speed', 'wind_direction', 'rain_intensity', 'rain_accumulation', 'aqi_pm_10', 'aqi_pm_2_point_5'] as $name) {
        $reading[$name] = is_numeric($data[$name] ?? null) ? (float) $data[$name] : null;
    }
    return array_filter($reading, 'is_float') ? $reading : 'unavailable';
}

$id = sent($_GET, 'id');
$list = (string) @file_get_contents(__DIR__ . '/assets/stations.js');
if (!preg_match('/^ZWL\d{6}$/D', $id) || !preg_match("/\\|$id\\|(-?[\d.]+)\\|(-?[\d.]+)\\|/", $list, $spot)) {
    http_response_code(404);
    reply(['problem' => 'unsupported']);
}
/* A key only for this page can stand in config.php as 'weather'. Otherwise the first one to give away is used. */
$key = trim((string) config('weather')) ?: (keys()[0] ?? '');
if ($key === '' || preg_match('/\s/', $key)) {
    reply(['problem' => 'no_key']);
}

[$handle, $saved] = open_file("live-$id");
$saved += ['tried' => 0, 'problem' => null, 'at' => 0, 'reading' => null, 'history' => []];
$now = time();
if ($now - $saved['tried'] >= ($saved['problem'] ? RETRY : (in_array($id, CITIES, true) ? CITIES_FRESH : FRESH))) {
    if (allowed($id)) {
        $result = ask($id, $key);
        $saved['tried'] = $now;
        $saved['problem'] = is_string($result) ? $result : null;
        if (is_array($result)) {
            $saved['at'] = $now;
            $saved['reading'] = $result;
            $saved['history'][] = [$now, $result['temperature'], $result['rain_intensity']];
        } elseif (in_array($result, ['refused', 'invalid_key', 'quota_exceeded'], true)) {
            pause();
        }
    } else {
        $saved['problem'] = $saved['problem'] ?: 'busy';
    }
}
$saved['history'] = array_values(array_filter($saved['history'], fn ($entry) => $entry[0] > $now - DAY));
/* Yesterday's weather isn't live any more. */
if ($saved['at'] < $now - 3 * 3600) {
    $saved['reading'] = null;
}
close_file($handle, $saved);
unset($saved['tried']);
reply($saved + ['now' => $now, 'spot' => [(float) $spot[1], (float) $spot[2]]]);
