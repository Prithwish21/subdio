<?php
declare(strict_types=1);
require __DIR__ . '/lib.php';

header('Cache-Control: no-store');
header("Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; form-action 'none'; base-uri 'none'; frame-ancestors 'none'");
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
$mistake = config('mistake');
$many = count(keys()) > 1;

if ($mine !== null) {
    $title = 'The key is yours';
} elseif (!$ready) {
    $title = 'This server can\'t save files';
} elseif (!$open) {
    $title = $mistake ? 'There is a typing mistake in config.php' : 'Can you solve this sky?';
} elseif ($left) {
    $title = $many ? 'Solve this sky and a key is yours' : 'Solve this sky and the key is yours';
} else {
    $title = $many ? 'The keys have found their owners' : 'The key has found its owner';
}
?>
{{page}}
<section class="story">
  <p class="greeting"><?= $many ? count(keys()) . ' free weather keys, one for each person' : 'One free weather key, for one person' ?></p>
  <p class="reading"><span id="count" class="number">0</span><span class="unit">of 20 stars</span></p>
  <h1 id="title"><?= text($title) ?></h1>
  <div id="note" class="note"<?= $mine === null ? '' : ' hidden' ?>>
<?php if (!$ready): ?>
    <p>If this is your website: check that the folder <b>data</b> was uploaded too and that it is writable. Then load this page again.</p>
<?php elseif ($mistake): ?>
    <p>If this is your website: look at line <?= $mistake ?> of <b>config.php</b> and the one above it. Often a quote or a comma is missing.</p>
<?php elseif (!$open): ?>
    <p>There is no key to win right now, but you can play for fun. If this is your website, put your key into <b>config.php</b>.</p>
<?php elseif ($last && $mine === null): ?>
    <p><?= $many ? 'The last one' : 'It' ?> went to somebody on <time datetime="<?= gmdate('c', $last['at']) ?>"><?= gmdate('j F Y', $last['at']) ?></time>, who needed <?= duration($last['took']) ?>. You can still solve this sky for fun.</p>
<?php endif ?>
    <p>Put two stars in every row, every column and every outlined area. Stars never touch, not even at a corner. There is only one way.</p>
  </div>

  <div id="prize" class="prize"<?= $mine === null ? ' hidden' : '' ?>>
    <p class="alert"><code id="key"><?= $mine === null ? '' : text($mine) ?></code><button id="copy">Copy</button></p>
    <p>In Subdio, open Settings, then Weather key, and paste it. Keep it to yourself. This browser can come back here to see it again.</p>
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
    <p class="hint">Press once for a star, twice to rule a cell out.<span class="mouse"> Drag to rule out several.</span></p>
    <button id="undo" disabled>Undo</button>
    <button id="clear" disabled>Clear</button>
    <a id="new" href="?new" rel="nofollow">New sky</a>
  </div>
</section>

<p class="fine">The key works in Subdio and lets it ask Weather Union for the weather. Everyone gets one of <?= count(skies()) * 8 ?> skies at random, and the first person to solve one gets the key. <a href="{{dashboard}}">Signing up</a> for a key of your own is free, too.</p>
