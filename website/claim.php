<?php
/* Takes a finished puzzle and answers with the key, if there is still one. */

declare(strict_types=1);
require __DIR__ . '/lib.php';

header('Content-Type: application/json');
header('Cache-Control: no-store');
header('X-Content-Type-Options: nosniff');

function answer(string $result, array $more = []): void
{
    exit(json_encode(['result' => $result] + $more));
}

if ($_SERVER['REQUEST_METHOD'] !== 'POST') {
    http_response_code(405);
    answer('wrong');
}
$sky = secret() ? my_sky() : null;
if (!$sky) {
    answer('lost');
}
$stars = sent($_POST, 'stars');
$stars = preg_match('/^\d{1,2}(,\d{1,2}){19}$/D', $stars) ? array_map('intval', explode(',', $stars)) : [];
if (!solves(areas_of($sky), $stars)) {
    answer('wrong');
}
/* Whoever has won before gets the same key again, not another one. */
if ($key = my_key() ?? win(time() - $sky[2])) {
    answer('won', ['key' => $key]);
}
answer('gone');
