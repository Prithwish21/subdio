# The website of Subdio

Six pages about the app, four for when something goes wrong, and a puzzle whose first winner gets a
weather key. It uses the app's own sky, icons and place search, so it always looks like the app.

It is made for free hosting such as InfinityFree: plain files, and PHP 7.4 or newer for the puzzle
and the live weather. There is no database. The first page takes about 45 kB, and nothing is loaded from elsewhere.

## Build it

In the folder above this one:

```powershell
npm install
npm run website
```

This makes `website/htdocs`, which is exactly what goes online. You can also open its `index.html`
from the folder. Everything but the puzzle and the live weather works that way.

| File | Contents |
| --- | --- |
| `shell.html` | The frame of every page: head, menu and footer |
| `pages/` | The text of each page, and `error.html` for the four error pages |
| `assets/style.css` | The look, for all themes and sizes of screen |
| `assets/site.js` | The theme, on every page |
| `assets/home.ts` | The app's window on the first page, with live weather |
| `assets/finder.ts` | The search for places, used on two pages |
| `weather.php` | Asks for the live weather, so that the key stays on the server |
| `assets/features.ts` | The parts of the features page that can be tried out |
| `puzzle/` | The puzzle: its page, its rules, and who has won |
| `build.mjs` | Puts it all together. Texts can use names such as `{{places}}` from there. |

## Put it online

1. Open `htdocs/puzzle/config.php` in Notepad and paste the key you want to give away between the
   quotes, in place of `PASTE YOUR KEY HERE`. Without a key everything else works, and the puzzle
   page says that there is no key to win right now.
2. Empty the `htdocs` folder of your website and upload everything inside this one, `.htaccess` too.
3. Open your address, then the puzzle. It should say "Solve this sky and the key is yours". If
   something is missing, the page says what.

Put it at the top of an address, not in a folder below it. Otherwise the error pages aren't found.

To keep your key when you build again, save it as `website/puzzle/config.php` as well. Git ignores
that file. Never put a key on GitHub.

## The live weather

- `weather.php` uses the first key in `config.php`. To use another one, add `'weather' => 'YOUR KEY'`.
- It answers only for stations in the list, and asks for each at most once in 15 minutes, or 30 for the six cities further down the first page.
- It makes at most 500 requests a day: 400 for all places, 100 more for the one shown first. After
  a refusal it waits for half an hour.
- `puzzle/data/` keeps the readings of the last day for each station. Nothing about visitors is saved.
- Without a key or an answer the window shows the app's sample weather and says so.

## The puzzle

- Every visitor gets one of 60 puzzles, turned or mirrored in one of 8 ways. Each has exactly one
  solution, which isn't stored anywhere.
- The key never reaches the page before a right solution has reached the server. The server checks
  the solution itself.
- The first right solution gets the key, even if two arrive in the same moment. The winner's browser
  can come back and see it again.
- `puzzle/data/` holds a random secret and one small file for each key that has been won: when, how
  long it took, and a mark that recognises the winner's browser. Nothing else about visitors is saved.
- A puzzle keeps people out who don't try. It doesn't keep out somebody with a program that solves
  puzzles like these.

Before you give a key away, read the terms of the service it belongs to. Any text without spaces
works in place of a key, such as a link.

For another round, put another key into `config.php`; the page opens again by itself. You can also
list several keys, one line each. To give the same key again, delete its `won-….php` file in `data`.
