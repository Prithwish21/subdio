<?php
/* What index.php and claim.php share: which puzzle a visitor has, whether a
   solution is right, and who has won a key. No database, only small files. */

declare(strict_types=1);

const SIZE = 10;
const STARS = 2;
const DATA = __DIR__ . '/data';
/* Files in data/ start with this, so that asking for one shows nothing. */
const GUARD = "<?php exit; ?>\n";

/* Some free hosts show warnings to visitors. */
if (function_exists('ini_set')) {
    ini_set('display_errors', '0');
}

/** A setting from config.php. "mistake" is the line where that file has a typing mistake. */
function config(string $name)
{
    static $config;
    if ($config === null) {
        /* Some editors put invisible characters in front, which mustn't reach the visitor. */
        ob_start();
        try {
            $config = is_file(__DIR__ . '/config.php') ? (array) require __DIR__ . '/config.php' : [];
        } catch (ParseError $error) {
            $config = ['mistake' => $error->getLine()];
        }
        ob_end_clean();
    }
    return $config[$name] ?? null;
}

/** The keys to give away. The sample line has spaces in it, so it doesn't count. */
function keys(): array
{
    $keys = array_map(fn ($key) => trim((string) $key), (array) config('keys'));
    return array_values(array_unique(array_filter($keys, fn ($key) => $key !== '' && !preg_match('/\s/', $key))));
}

/** A random text only this server knows, made on the first visit. */
function secret(): ?string
{
    $file = DATA . '/secret.php';
    /* Another first visitor may be writing it at this moment, so look more than once. */
    for ($try = 0; $try < 100; $try++) {
        $text = @file_get_contents($file);
        if ($text !== false && strlen($text) === strlen(GUARD) + 64) {
            return substr($text, strlen(GUARD));
        }
        /* "x" fails if the file is already there, so two first visitors can't both make one. */
        if ($handle = @fopen($file, 'x')) {
            fwrite($handle, GUARD . bin2hex(random_bytes(32)));
            fclose($handle);
        }
    }
    return null;
}

/** What a visitor sent, or nothing if it isn't plain text. */
function sent(array $from, string $name): string
{
    return is_string($from[$name] ?? null) ? $from[$name] : '';
}

function sign(string $text): string
{
    return substr(hash_hmac('sha256', $text, (string) secret()), 0, 32);
}

function remember(string $name, string $value): void
{
    setcookie($name, $value, [
        'expires' => time() + 365 * 86400,
        'path' => rtrim(str_replace('\\', '/', dirname($_SERVER['SCRIPT_NAME'])), '/') . '/',
        'secure' => !empty($_SERVER['HTTPS']) && $_SERVER['HTTPS'] !== 'off',
        'httponly' => true,
        'samesite' => 'Lax',
    ]);
}

/* ---- Puzzles ---- */

/** All puzzles, each as 100 letters: the area every cell belongs to. */
function skies(): array
{
    static $skies;
    return $skies ??= require __DIR__ . '/skies.php';
}

/** The visitor's puzzle from the signed cookie: [number, turn, time it began]. */
function my_sky(): ?array
{
    $parts = explode('.', sent($_COOKIE, 'sky'));
    if (count($parts) !== 4 || !hash_equals(sign("$parts[0].$parts[1].$parts[2]"), $parts[3])) {
        return null;
    }
    $sky = array_map('intval', array_slice($parts, 0, 3));
    return isset(skies()[$sky[0]]) ? $sky : null;
}

/** Hands out a random puzzle, turned or mirrored at random, but not the same one again. */
function new_sky(?array $old): array
{
    do {
        $number = random_int(0, count(skies()) - 1);
    } while ($old && $number === $old[0] && count(skies()) > 1);
    $sky = [$number, random_int(0, 7), time()];
    $text = implode('.', $sky);
    remember('sky', $text . '.' . sign($text));
    return $sky;
}

/** The areas the way this visitor sees them. */
function areas_of(array $sky): string
{
    [$number, $turn] = $sky;
    $areas = '';
    for ($y = 0; $y < SIZE; $y++) {
        for ($x = 0; $x < SIZE; $x++) {
            $a = $turn & 1 ? SIZE - 1 - $x : $x;
            $b = $turn & 2 ? SIZE - 1 - $y : $y;
            $areas .= skies()[$number][$turn & 4 ? $a * SIZE + $b : $b * SIZE + $a];
        }
    }
    return $areas;
}

/** Whether these cells follow the rules. That is all it takes: each puzzle has only one solution. */
function solves(string $areas, array $stars): bool
{
    $stars = array_values(array_unique($stars));
    if (count($stars) !== SIZE * STARS) {
        return false;
    }
    $count = [];
    foreach ($stars as $i => $cell) {
        if (!is_int($cell) || $cell < 0 || $cell >= SIZE * SIZE) {
            return false;
        }
        $x = $cell % SIZE;
        $y = intdiv($cell, SIZE);
        foreach (["row $y", "column $x", 'area ' . $areas[$cell]] as $group) {
            $count[$group] = ($count[$group] ?? 0) + 1;
            if ($count[$group] > STARS) {
                return false;
            }
        }
        foreach (array_slice($stars, 0, $i) as $other) {
            if (abs($other % SIZE - $x) < 2 && abs(intdiv($other, SIZE) - $y) < 2) {
                return false;
            }
        }
    }
    return true;
}

/* ---- Winners ---- */

/** Named after the key it is for, in a form that doesn't give the key away. */
function winner_file(string $key): string
{
    return DATA . '/won-' . substr(hash_hmac('sha256', $key, (string) secret()), 0, 16) . '.php';
}

/** What is known about the winner of a key, or null while it is still to be had. */
function winner(string $key): ?array
{
    $file = winner_file($key);
    if (!is_file($file)) {
        return null;
    }
    return (array) json_decode(substr((string) file_get_contents($file), strlen(GUARD)), true) + ['at' => 0, 'took' => 0, 'token' => ''];
}

/** The key this browser has won, or null. */
function my_key(): ?string
{
    $token = hash('sha256', sent($_COOKIE, 'won'));
    foreach (keys() as $key) {
        $winner = winner($key);
        if ($winner && hash_equals($winner['token'], $token)) {
            return $key;
        }
    }
    return null;
}

function keys_left(): int
{
    return count(array_filter(keys(), fn ($key) => !winner($key)));
}

/** When the last key went and how long its winner took, or null. */
function last_win(): ?array
{
    $wins = array_filter(array_map('winner', keys()));
    usort($wins, fn ($a, $b) => $b['at'] <=> $a['at']);
    return $wins[0] ?? null;
}

/** Gives the first free key to this visitor. Null if there is none. */
function win(int $took): ?string
{
    foreach (keys() as $key) {
        /* Only one visitor can create the file, even if two finish in the same moment. */
        $handle = @fopen(winner_file($key), 'x');
        if (!$handle) {
            continue;
        }
        $token = bin2hex(random_bytes(24));
        fwrite($handle, GUARD . json_encode(['at' => time(), 'took' => $took, 'token' => hash('sha256', $token)]));
        fclose($handle);
        remember('won', $token);
        return $key;
    }
    return null;
}

/* ---- Text ---- */

function text(string $text): string
{
    return htmlspecialchars($text, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
}

/** "1 h 12 min", "42 min" or "under a minute". */
function duration(int $seconds): string
{
    $minutes = intdiv($seconds, 60);
    if ($minutes < 1) {
        return 'under a minute';
    }
    return $minutes < 60 ? "$minutes min" : intdiv($minutes, 60) . ' h ' . $minutes % 60 . ' min';
}
