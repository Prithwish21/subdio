/* Makes the puzzles for the website: ten by ten, two stars in every row, column
   and area, no two stars touching, and exactly one solution.

     gcc -O2 skies.c -o skies
     skies <seed> <seconds>      prints "score steps areas" for every puzzle

   A puzzle starts from a random solution, so it always has one. Areas are then
   changed until no other solution is left, and changed further to make it harder.
   The score comes from solving it the way a person does: with the plain rules as
   far as they go, then by asking "if there were a star here, what would follow?".
   Puzzles that would need a guess inside a guess are thrown away. */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { N = 10, CELLS = N * N, STARS = 2, GROUPS = 3 * N };
enum { ENOUGH = 8 }; /* How often one has to ask "what if" before a puzzle is hard enough. */
typedef unsigned __int128 Set;
#define BIT(cell) ((Set)1 << (cell))

static Set touching[CELLS], lines[2 * N];
static struct { Set cells; int lines; } bands[1000]; /* Up to four rows, or up to four columns. */
static int band_count;
static uint64_t seed;

static unsigned roll(unsigned below) {
    seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
    return (unsigned)((seed >> 20) % below);
}

static int size_of(Set s) { return __builtin_popcountll((uint64_t)s) + __builtin_popcountll((uint64_t)(s >> 64)); }
static int first_of(Set s) { return (uint64_t)s ? __builtin_ctzll((uint64_t)s) : 64 + __builtin_ctzll((uint64_t)(s >> 64)); }

/* ---- Counting solutions, row by row ---- */

typedef struct {
    const unsigned char *area;
    int column_left[N], area_left[N], last_row[N], limit, count;
    Set stars, found[2];
} Search;

static void search(Search *s, int row, Set blocked) {
    if (row == N) {
        if (s->count < 2) s->found[s->count] = s->stars;
        s->count++;
        return;
    }
    for (int a = 0; a < N - 2; a++) {
        int first = row * N + a, area_a = s->area[first];
        if (blocked & BIT(first) || !s->column_left[a] || !s->area_left[area_a]) continue;
        s->column_left[a]--, s->area_left[area_a]--;
        for (int b = a + 2; b < N && s->count < s->limit; b++) {
            int second = row * N + b, area_b = s->area[second];
            if (blocked & BIT(second) || !s->column_left[b] || !s->area_left[area_b]) continue;
            s->column_left[b]--, s->area_left[area_b]--;
            bool possible = true;
            for (int i = 0; i < N && possible; i++) {
                possible = !(s->last_row[i] <= row && s->area_left[i]) && s->column_left[i] <= (N - row) / 2;
            }
            if (possible) {
                s->stars |= BIT(first) | BIT(second);
                search(s, row + 1, touching[first] | touching[second]);
                s->stars &= ~(BIT(first) | BIT(second));
            }
            s->column_left[b]++, s->area_left[area_b]++;
        }
        s->column_left[a]++, s->area_left[area_a]++;
    }
}

/* How many solutions there are, but no more than `limit`. */
static int solutions(const unsigned char area[CELLS], int limit, Set found[2]) {
    Search s = { .area = area, .limit = limit };
    for (int i = 0; i < N; i++) s.column_left[i] = s.area_left[i] = STARS;
    for (int c = 0; c < CELLS; c++) s.last_row[area[c]] = c / N;
    search(&s, 0, 0);
    if (found) found[0] = s.found[0], found[1] = s.found[1];
    return s.count;
}

/* ---- Solving like a person ---- */

typedef struct { Set stars, open; } Board;

/* The plain rules, over and over, counting the steps. False if something is impossible. */
static bool follow(Board *b, const Set groups[GROUPS], int *steps) {
    for (bool again = true; again;) {
        again = false;
        for (int g = 0; g < GROUPS; g++) {
            Set open = b->open & groups[g];
            int stars = size_of(b->stars & groups[g]), room = size_of(open);
            if (stars > STARS || stars + room < STARS) return false;
            if (!room || (stars < STARS && stars + room > STARS)) continue;
            if (stars == STARS) b->open &= ~open;
            else while (open) {
                int c = first_of(open);
                open &= ~BIT(c);
                if (!(b->open & BIT(c))) return false; /* The last star here touches it. */
                b->stars |= BIT(c), b->open &= ~(BIT(c) | touching[c]);
            }
            ++*steps, again = true;
        }
    }
    return true;
}

/* What can be seen by looking at one area, row or column, or a few of them together. */
static bool look(Board *b, const Set groups[GROUPS]) {
    Set before = b->open, cells[N];
    for (int g = 0; g < GROUPS; g++) {
        int missing = STARS - size_of(b->stars & groups[g]);
        Set open = b->open & groups[g], never = ~(Set)0;
        if (missing <= 0) continue;
        /* A cell that touches a star in every way to fill this group stays empty. */
        for (Set i = open; i && never; i &= i - 1) {
            int a = first_of(i);
            if (missing == 1) never &= touching[a];
            else for (Set j = i & (i - 1) & ~touching[a]; j && never; j &= j - 1) never &= touching[a] | touching[first_of(j)];
        }
        if (never != ~(Set)0) b->open &= ~never;
    }
    /* Some rows whose stars must all come from as many areas, and the other way round. */
    for (int a = 0; a < N; a++) cells[a] = (b->open | b->stars) & groups[2 * N + a];
    for (int i = 0; i < band_count; i++) {
        int inside = 0, meeting = 0;
        for (int a = 0; a < N; a++) inside += !(cells[a] & ~bands[i].cells), meeting += !!(cells[a] & bands[i].cells);
        if (inside != bands[i].lines && meeting != bands[i].lines) continue;
        for (int a = 0; a < N; a++) {
            if (inside == bands[i].lines && cells[a] & ~bands[i].cells) b->open &= ~(cells[a] & bands[i].cells);
            if (meeting == bands[i].lines && cells[a] & bands[i].cells) b->open &= ~(cells[a] & ~bands[i].cells);
        }
    }
    return b->open != before;
}

/* Difficulty, or -1 when plain reasoning is not enough. */
static int rate(const unsigned char area[CELLS], int *thoughts) {
    Set groups[GROUPS] = { 0 };
    memcpy(groups, lines, sizeof lines);
    for (int c = 0; c < CELLS; c++) groups[2 * N + area[c]] |= BIT(c);
    Board b = { 0, ((Set)1 << CELLS) - 1 };
    int score = 0, steps = 0;
    *thoughts = 0;
    for (;;) {
        if (!follow(&b, groups, &steps)) return -1;
        if (size_of(b.stars) == N * STARS) return score;
        if (look(&b, groups)) continue;
        /* Try a star in every open cell and take what is refuted in the fewest steps:
           by the plain rules if they can, otherwise with a closer look as well. */
        int best = 1000, cell = -1;
        for (int closer = 0; closer < 2 && cell < 0; closer++) {
            for (Set i = b.open; i; i &= i - 1) {
                int c = first_of(i), length = closer * 20;
                Board t = { b.stars | BIT(c), b.open & ~(BIT(c) | touching[c]) };
                bool possible = follow(&t, groups, &length);
                while (closer && possible && length < best && look(&t, groups)) possible = follow(&t, groups, &length);
                if (!possible && length < best) best = length, cell = c;
            }
        }
        if (cell < 0) return -1;
        b.open &= ~BIT(cell);
        score += 5 + best, ++*thoughts;
    }
}

/* ---- Making puzzles ---- */

static bool place_stars(int row, int left[N], int stars[N * STARS]) {
    if (row == N) return true;
    for (int tries = 0; tries < 12; tries++) {
        int a = (int)roll(N), b = (int)roll(N);
        if (b < a + 2 || !left[a] || !left[b]) continue;
        if (row) {
            Set above = BIT(stars[2 * row - 2]) | BIT(stars[2 * row - 1]);
            if (above & (touching[row * N + a] | touching[row * N + b])) continue;
        }
        left[a]--, left[b]--;
        stars[2 * row] = row * N + a, stars[2 * row + 1] = row * N + b;
        if (place_stars(row + 1, left, stars)) return true;
        left[a]++, left[b]++;
    }
    return false;
}

static int beside(int c, int side) {
    static const int dx[] = { 1, -1, 0, 0 }, dy[] = { 0, 0, 1, -1 };
    int x = c % N + dx[side], y = c / N + dy[side];
    return x < 0 || y < 0 || x >= N || y >= N ? -1 : y * N + x;
}

static bool pair_up(int paired[20], bool near[20][20], int next) {
    int i = 0;
    while (i < 20 && paired[i] >= 0) i++;
    if (i == 20) return true;
    int start = (int)roll(20);
    for (int k = 0; k < 20; k++) {
        int j = (start + k) % 20;
        if (j == i || paired[j] >= 0 || !near[i][j]) continue;
        paired[i] = paired[j] = next;
        if (pair_up(paired, near, next + 1)) return true;
        paired[i] = paired[j] = -1;
    }
    return false;
}

/* Lets a piece grow around every star, then joins the pieces in pairs. */
static bool make_areas(const int stars[20], unsigned char area[CELLS]) {
    int owner[CELLS], paired[20], left = CELLS - 20;
    bool near[20][20] = { 0 };
    memset(owner, -1, sizeof owner), memset(paired, -1, sizeof paired);
    for (int i = 0; i < 20; i++) owner[stars[i]] = i;
    while (left) {
        int c = (int)roll(CELLS), from = beside(c, (int)roll(4));
        if (owner[c] < 0 && from >= 0 && owner[from] >= 0) owner[c] = owner[from], left--;
    }
    for (int c = 0; c < CELLS; c++) for (int side = 0; side < 4; side++) {
        int d = beside(c, side);
        if (d >= 0 && owner[d] != owner[c]) near[owner[c]][owner[d]] = true;
    }
    if (!pair_up(paired, near, 0)) return false;
    for (int c = 0; c < CELLS; c++) area[c] = (unsigned char)paired[owner[c]];
    return true;
}

static bool in_one_piece(const unsigned char area[CELLS], int which) {
    Set all = 0, reached = 0, edge;
    for (int c = 0; c < CELLS; c++) if (area[c] == which) all |= BIT(c);
    if (!all) return false;
    for (edge = all & -all; edge;) {
        int c = first_of(edge);
        edge &= edge - 1, reached |= BIT(c);
        for (int side = 0; side < 4; side++) {
            int d = beside(c, side);
            if (d >= 0 && all & BIT(d) & ~reached) edge |= BIT(d);
        }
    }
    return reached == all;
}

/* Gives a cell to a neighbouring area, unless that would tear its own area apart. */
static bool hand_over(unsigned char area[CELLS], int c) {
    int d = beside(c, (int)roll(4)), old = area[c];
    if (d < 0 || area[d] == old) return false;
    area[c] = area[d];
    if (in_one_piece(area, old)) return true;
    area[c] = (unsigned char)old;
    return false;
}

/* Changes areas until the wanted solution is the only one. */
static bool make_unique(unsigned char area[CELLS], Set wanted) {
    for (int tries = 0; tries < 120; tries++) {
        Set found[2] = { 0, 0 };
        if (solutions(area, 2, found) < 2) return true;
        Set wrong = (found[0] == wanted ? found[1] : found[0]) & ~wanted;
        bool changed = false;
        for (int k = 0; k < 60 && !changed; k++) {
            int c = (int)roll(CELLS);
            if (wrong & BIT(c)) changed = hand_over(area, c);
        }
        if (!changed) return false;
    }
    return false;
}

int main(int count, char **words) {
    seed = 0x9e3779b97f4a7c15u * (uint64_t)(count > 1 ? atoi(words[1]) + 1 : 1);
    clock_t end = clock() + (count > 2 ? atoi(words[2]) : 10) * CLOCKS_PER_SEC;
    for (int c = 0; c < CELLS; c++) {
        lines[c / N] |= BIT(c), lines[N + c % N] |= BIT(c);
        for (int d = 0; d < CELLS; d++) if (d != c && abs(d / N - c / N) < 2 && abs(d % N - c % N) < 2) touching[c] |= BIT(d);
    }
    for (int way = 0; way < 2; way++) for (unsigned chosen = 1; chosen < 1u << N; chosen++) {
        if (__builtin_popcount(chosen) > 4) continue;
        for (int i = 0; i < N; i++) if (chosen >> i & 1) bands[band_count].cells |= lines[way * N + i];
        bands[band_count++].lines = __builtin_popcount(chosen);
    }
    while (clock() < end) {
        int left[N], stars[20], thoughts = 0;
        unsigned char area[CELLS], next[CELLS];
        for (int i = 0; i < N; i++) left[i] = STARS;
        if (!place_stars(0, left, stars) || !make_areas(stars, area)) continue;
        Set wanted = 0;
        for (int i = 0; i < 20; i++) wanted |= BIT(stars[i]);
        if (!make_unique(area, wanted)) continue;
        int score = rate(area, &thoughts);
        for (int tries = 0; tries < 400 && thoughts < ENOUGH && clock() < end; tries++) {
            memcpy(next, area, sizeof next);
            for (int moves = 1 + (int)roll(3); moves;) {
                int c = (int)roll(CELLS);
                if (!(wanted & BIT(c))) moves -= hand_over(next, c);
            }
            if (solutions(next, 2, NULL) != 1) continue;
            int new_thoughts, new_score = rate(next, &new_thoughts);
            if (new_score < score) continue;
            memcpy(area, next, sizeof area);
            score = new_score, thoughts = new_thoughts;
        }
        if (score < 0 || thoughts < ENOUGH) continue;
        /* Name the areas in the order they appear. */
        char name[N] = { 0 }, text[CELLS + 1] = { 0 }, letter = 'a';
        for (int c = 0; c < CELLS; c++) {
            if (!name[area[c]]) name[area[c]] = letter++;
            text[c] = name[area[c]];
        }
        printf("%d %d %s\n", score, thoughts, text);
        fflush(stdout);
    }
    return 0;
}
