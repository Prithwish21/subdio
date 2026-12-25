# The puzzle website

A page that gives a weather key to the first person who solves a hard puzzle. It needs PHP 7.4 or
newer and nothing else: no database, no installing. The files together are about 45 kB, so free
hosting such as InfinityFree is enough.

## Put it online

1. Copy `config.example.php` to `config.php`, open it in Notepad and paste your key between the
   quotes, in place of `PASTE YOUR KEY HERE`.
2. Upload everything in this folder except `tools` and this file into the `htdocs` folder of your
   website, with the file manager or with FTP. Upload `config.php` only there. Never put it on
   GitHub or send it to anyone.
3. Open the website. It should say "Solve this sky and the key is yours". If something is missing,
   the page says what.

## Before you give a key away

- **Weather Union's [terms](https://www.weatherunion.com/tnc/) don't seem to allow it.** They ask you
  to keep your account details to yourself, forbid using somebody else's (both 2.iv), and don't let
  you pass on your rights to a third party (11.ii). Weather Union can close an account over this, and
  then your own app stops too. Ask them first, or give away something else: any text without spaces
  works in `config.php`, such as a link.
- Whoever has the key can use up its 1,000 requests a day. Don't give away the one your own app uses.
- A puzzle keeps people out who don't try. It doesn't keep out somebody with a program that solves
  puzzles like these.

## How it works

- Every visitor gets one of 60 puzzles, turned or mirrored in one of 8 ways. Each has exactly one
  solution, which isn't stored anywhere.
- The key never reaches the page before a right solution has reached the server. The server checks
  the solution itself.
- The first right solution gets the key, even if two arrive in the same moment. The winner's browser
  can come back and see it again.
- `data/` holds a random secret and one small file for each key that has been won: when, how long it
  took, and a mark that recognises the winner's browser. Nothing else about visitors is saved.

## Next round

Put another key into `config.php`; the page opens again by itself. You can also list several keys,
one line each. To give the same key again, delete the `won-….php` file in `data`.

## More puzzles

`tools/skies.c` makes them. `gcc -O2 tools/skies.c -o skies`, then `skies 1 60` looks for a minute and
prints one puzzle in each line: how hard it is, how many times you have to think ahead, and its
areas. The areas go into `skies.php`.
