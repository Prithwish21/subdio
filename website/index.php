<?php
declare(strict_types=1);
require __DIR__ . '/lib.php';

header('Cache-Control: no-store');
header("Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; connect-src 'self'; form-action 'none'; base-uri 'none'; frame-ancestors 'none'");
header('Referrer-Policy: same-origin');
header('X-Content-Type-Options: nosniff');

$ready = secret() !== null;
$sky = $ready ? my_sky() : null;
if ($ready && (!$sky || isset($_GET['new']))) {
    $sky = new_sky($sky);
    if (isset($_GET['new'])) {
        header('Location: ./', true, 303);
        exit;
    }
}

$open = $ready && keys();
$mine = $open ? my_key() : null;
$left = $open ? keys_left() : 0;
$last = $open && !$left ? last_win() : null;
$app = (string) config('app');
$mistake = config('mistake');
$many = count(keys()) > 1;

$themes = ['black', 'white', 'monsoon', 'indigo', 'marigold', 'lotus'];
$theme = in_array(sent($_COOKIE, 'theme'), $themes, true) ? $_COOKIE['theme'] : '';

if ($mine !== null) {
    $title = 'The key is yours';
} elseif (!$ready) {
    $title = 'This server can\'t save files';
} elseif (!$open) {
    $title = $mistake ? 'There is a typing mistake in config.php' : 'The key isn\'t here yet';
} elseif ($left) {
    $title = $many ? 'Solve this sky and a key is yours' : 'Solve this sky and the key is yours';
} else {
    $title = $many ? 'The keys have found their owners' : 'The key has found its owner';
}

/** The address of a file that changes whenever the file does, so that browsers can keep it. */
function asset(string $name): string
{
    return "assets/$name?" . filemtime(__DIR__ . "/assets/$name");
}
?>
<!DOCTYPE html>
<html lang="en"<?= $theme ? " data-theme=\"$theme\"" : '' ?>>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
  <title>Solve the sky | Subdio</title>
  <meta name="description" content="Place twenty stars. The first person to solve a sky wins a free weather key for Subdio.">
  <link rel="icon" href="<?= asset('icon.svg') ?>" type="image/svg+xml">
  <link rel="stylesheet" href="<?= asset('style.css') ?>">
  <script src="<?= asset('app.js') ?>" defer></script>
</head>
<body>
  <header>
    <p class="brand"><i class="dot<?= $left ? ' live' : '' ?>"></i>Subdio</p>
    <button id="theme" class="icon-button" title="Light or dark" aria-label="Light or dark">
      <svg viewBox="0 0 24 24"><circle cx="12" cy="12" r="8" /><path d="M12 4a8 8 0 0 1 0 16z" class="solid" /></svg>
    </button>
  </header>

  <main>
    <section class="story">
      <p class="greeting"><?= $many ? count(keys()) . ' free weather keys, one for each person' : 'One free weather key, for one person' ?></p>
      <p class="reading"><span id="count">0</span><span class="unit">of 20 stars</span></p>
      <h1 id="title"><?= text($title) ?></h1>
      <div id="note" class="note"<?= $mine === null ? '' : ' hidden' ?>>
<?php if (!$ready): ?>
        <p>If this is your website: check that the folder <b>data</b> was uploaded too and that it is writable. Then load this page again.</p>
<?php elseif ($mistake): ?>
        <p>If this is your website: look at line <?= $mistake ?> of <b>config.php</b> and the one above it. Often a quote or a comma is missing.</p>
<?php elseif (!$open): ?>
        <p>If this is your website: open <b>config.php</b> and paste your key where it says so. The puzzle already works.</p>
<?php elseif ($last && $mine === null): ?>
        <p><?= $many ? 'The last one' : 'It' ?> went to somebody on <time datetime="<?= gmdate('c', $last['at']) ?>"><?= gmdate('j F Y', $last['at']) ?></time>, who needed <?= duration($last['took']) ?>. You can still solve this sky for fun.</p>
<?php endif ?>
        <p>Put two stars in every row, every column and every outlined area. Stars never touch, not even at a corner. There is only one way.</p>
      </div>

      <div id="prize" class="prize"<?= $mine === null ? ' hidden' : '' ?>>
        <p class="alert"><code id="key"><?= $mine === null ? '' : text($mine) ?></code><button id="copy">Copy</button></p>
        <p class="note">In Subdio, open Settings, then Weather key, and paste it. Keep it to yourself. This browser can come back here to see it again.</p>
      </div>

      <dl class="metrics">
        <div><dt>Time</dt><dd id="time">0:00</dd></div>
        <div><dt>Areas done</dt><dd><span id="done">0</span><small>of 10</small></dd></div>
        <div><dt>Keys left</dt><dd id="left"><?= $left ?></dd></div>
      </dl>
    </section>

    <section class="play" aria-label="Puzzle">
      <div id="board" role="grid" aria-label="Ten by ten cells" data-sky="<?= $sky ? "$sky[0].$sky[1].$sky[2]" : '' ?>" data-areas="<?= $sky ? areas_of($sky) : '' ?>" data-age="<?= $sky ? max(0, time() - $sky[2]) : 0 ?>" data-open="<?= $open ? 1 : 0 ?>">
        <noscript><p>The puzzle needs JavaScript.</p></noscript>
      </div>
      <div class="tools">
        <p id="alert" class="alert" role="status" hidden><b></b><span></span></p>
        <p class="hint">Press once to rule a cell out, twice for a star.<span class="mouse"> Drag to rule out several.</span></p>
        <button id="undo" disabled>Undo</button>
        <button id="clear" disabled>Clear</button>
        <a id="new" href="?new" rel="nofollow">New sky</a>
      </div>
    </section>
  </main>

  <footer>
    <p>The key is for Subdio, a small weather app. The first to solve a sky gets it, and everyone gets one of <?= count(skies()) * 8 ?> at random. You can also <a href="https://www.weatherunion.com/dashboard/" rel="noopener">sign up for a key</a> at Weather Union, for free.<?php if ($app !== ''): ?> <a href="<?= text($app) ?>" rel="noopener">Get the app</a><?php endif ?></p>
    <div id="themes" class="swatches" role="radiogroup" aria-label="Theme">
<?php foreach ($themes as $name): ?>
      <button class="swatch" role="radio" data-theme="<?= $name ?>" aria-checked="false" aria-label="<?= ucfirst($name) ?>" title="<?= ucfirst($name) ?>"></button>
<?php endforeach ?>
    </div>
  </footer>
</body>
</html>
