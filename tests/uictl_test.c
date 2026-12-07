/* MSVC: /Isrc/app tests/uictl_test.c */
/*
 * The window's control list (src/app/uictl.h), checked without a window:
 *   - every id from ID_BACK to ID_CTL_END-1 and from ID_U3D_FIRST to
 *     ID_U3D_END-1 is in the list exactly once and the dispatcher's test
 *     (uictl_known) accepts it; nothing else passes;
 *   - every control lies inside the 400x520 page; on one page (the back
 *     button counts on every pushed page, never on home) no two controls
 *     overlap, at their nominal places;
 *   - the three switches are switches on the settings page; the Sitelerim
 *     trash buttons are icon buttons on Sitelerim, one per possible row; the back button
 *     is on every pushed page and not on home, the gear only on home.
 * Catches the "Otomatik güncelle" bug class: a control created and drawn
 * whose clicks the dispatcher never let through.
 */
#include <stdio.h>
#include "uictl.h"

typedef struct { int id, page, kind, x, y, w, h; const char *name; } desc_t;
#define DESC_(id, page, kind, x, y, w, h) { id, page, kind, x, y, w, h, #id },
static const desc_t D[] = { UICTL_LIST(DESC_) };
#define N ((int)(sizeof(D) / sizeof(D[0])))

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int overlap(const desc_t *a, const desc_t *b) {
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}

int main(void) {
    static const int toggles[] = { ID_T_START, ID_T_PAY, ID_T_UPD };
    CHECK(N == (ID_CTL_END - ID_BACK) - 4 + (ID_U3D_END - ID_U3D_FIRST), "list has %d controls, ids span %d", N,
          (ID_CTL_END - ID_BACK) - 4 + (ID_U3D_END - ID_U3D_FIRST));
    /* the retired numbers keep every later id where it was (U3c's smoke
     * cases click 223 = the first notice row action on Ayrıntılar) */
    CHECK(ID_RETIRED_211 == 211 && ID_RETIRED_215 == 215 && ID_RETIRED_216 == 216 && ID_RETIRED_218 == 218 &&
          ID_DN_ACT0 == 223 && ID_DN_ACT5 == 228 && ID_DT_LOG == 230, "ids moved");
    CHECK((int)ID_CTL_END <= (int)ID_U3D_FIRST && ID_U3D_END <= 450, "the U3d block is not 400..449 above the first");
    CHECK(ID_MS_DEL7 - ID_MS_DEL0 + 1 == UICTL_MS_ROWS, "one trash button per Sitelerim row");
    for (int id = ID_BACK - 50; id < ID_U3D_END + 50; id++) {
        int n = 0;
        for (int i = 0; i < N; i++) n += D[i].id == id;
        if (((id >= ID_BACK && id < ID_CTL_END) || (id >= ID_U3D_FIRST && id < ID_U3D_END)) && !uictl_retired(id)) {
            CHECK(n == 1, "id %d appears %d times", id, n);
            CHECK(uictl_known(id), "id %d not dispatched", id);
        } else {
            CHECK(n == 0 && !uictl_known(id), "id %d outside the range is dispatched", id);
        }
    }
    for (int i = 0; i < N; i++) {
        const desc_t *a = &D[i];
        CHECK(a->x >= 0 && a->y >= 0 && a->w > 0 && a->h >= 32 && a->x + a->w <= UICTL_BASE_W &&
              a->y + a->h <= UICTL_BASE_H, "%s outside the page or smaller than a 32 px hit area", a->name);
        for (int j = i + 1; j < N; j++) {
            const desc_t *b = &D[j];
            int shared = 0;
            for (int p = 0; p < PG_COUNT; p++) shared |= uictl_on_page(a->page, p) && uictl_on_page(b->page, p);
            if (!shared) continue;
            CHECK(!overlap(a, b), "%s overlaps %s", a->name, b->name);
        }
    }
    for (int k = 0; k < 3; k++) {
        int found = 0;
        for (int i = 0; i < N; i++)
            if (D[i].id == toggles[k]) {
                found = 1;
                CHECK(D[i].kind == K_TOGGLE && D[i].page == PG_SETTINGS, "%s is not a settings switch", D[i].name);
            }
        CHECK(found && uictl_known(toggles[k]), "switch %d missing", toggles[k]);
    }
    for (int i = 0; i < N; i++) {
        if (D[i].id == ID_BACK)
            CHECK(!uictl_on_page(D[i].page, PG_HOME) && uictl_on_page(D[i].page, PG_DETAILS) &&
                  uictl_on_page(D[i].page, PG_SETTINGS) && uictl_on_page(D[i].page, PG_SITE) &&
                  uictl_on_page(D[i].page, PG_MYSITES) && uictl_on_page(D[i].page, PG_UNINSTALL),
                  "the back button is not on exactly the pushed pages");
        if (D[i].id == ID_GEAR)
            CHECK(D[i].page == PG_HOME && D[i].kind == K_ICON, "the gear is not a home icon button");
        if (D[i].id >= ID_MS_DEL0 && D[i].id <= ID_MS_DEL7)
            CHECK(D[i].page == PG_MYSITES && D[i].kind == K_ICON && D[i].y == 112 + 41 * (D[i].id - ID_MS_DEL0),
                  "%s is not the trash button of Sitelerim row %d", D[i].name, D[i].id - ID_MS_DEL0);
        if (D[i].kind == K_ICON)
            CHECK(D[i].w == 40 && D[i].h == 40, "%s: icon buttons have a 40 px hit area", D[i].name);
    }
    /* B1: a page arrived at again never gets the focus back on a destructive
     * control; the uninstall confirmation always starts on "Vazgeç" (its
     * first control), whatever had the focus when it was left */
    for (int id = ID_BACK; id < ID_U3D_END; id++) {
        int destructive = id == ID_UN_OK || (id >= ID_MS_DEL0 && id <= ID_MS_DEL7);
        CHECK(!uictl_focus_returns(PG_UNINSTALL, id), "uninstall confirmation restores id %d", id);
        for (int p = 0; p < PG_COUNT; p++)
            if (p != PG_UNINSTALL)
                CHECK(uictl_focus_returns(p, id) == !destructive, "page %d, id %d: restore %d", p, id,
                      uictl_focus_returns(p, id));
    }
    /* B4: the second press of a double click whose first click changed the
     * page is ignored; without a page change, later, or elsewhere it counts.
     * Double-click time 500 ms, rectangle 4 x 4 px. */
    CHECK(!uictl_press_ignored(1000, 0, 0, 900, 500, 0, 0, 0, 4, 4), "first press ever");
    CHECK(!uictl_press_ignored(1200, 1000, 0, 900, 500, 1, 0, 0, 4, 4), "double click, no page change: a double click");
    CHECK(!uictl_press_ignored(1200, 1000, 0, 900, 500, 0, 0, 0, 4, 4), "no page change since the press");
    CHECK(uictl_press_ignored(1200, 1000, 0, 1080, 500, 1, 0, 0, 4, 4), "double click across a page change (same control)");
    CHECK(uictl_press_ignored(1200, 1000, 0, 1080, 500, 0, 2, -2, 4, 4), "plain press at the same spot after a page change");
    CHECK(uictl_press_ignored(1200, 1000, 0, 1000, 500, 0, 0, 0, 4, 4), "page changed in the press's own tick");
    CHECK(!uictl_press_ignored(1200, 1000, 0, 1080, 500, 0, 3, 0, 4, 4), "another spot (x)");
    CHECK(!uictl_press_ignored(1200, 1000, 0, 1080, 500, 0, 0, -3, 4, 4), "another spot (y)");
    CHECK(uictl_press_ignored(1500, 1000, 0, 1080, 500, 0, 0, 0, 4, 4), "just within the double-click time");
    CHECK(!uictl_press_ignored(1501, 1000, 0, 1080, 500, 0, 0, 0, 4, 4), "after the double-click time");
    CHECK(!uictl_press_ignored(1501, 1000, 0, 1080, 500, 1, 0, 0, 4, 4), "a double click message after the time");
    CHECK(!uictl_press_ignored(900, 1000, 0, 1080, 500, 0, 0, 0, 4, 4), "clock behind: counts (never stuck)");
    /* a triple click: press 3 follows the ignored press 2 (no page change
     * since press 2) and is ignored too; a press after an ignored one but
     * later or elsewhere counts */
    CHECK(uictl_press_ignored(1400, 1200, 1, 1080, 500, 1, 0, 0, 4, 4), "triple click: dblclk after an ignored press");
    CHECK(uictl_press_ignored(1400, 1200, 1, 1080, 500, 0, 1, 1, 4, 4), "triple click: press after an ignored press");
    CHECK(!uictl_press_ignored(1400, 1200, 0, 1080, 500, 1, 0, 0, 4, 4), "after a counted press: a double click");
    CHECK(!uictl_press_ignored(1800, 1200, 1, 1080, 500, 0, 0, 0, 4, 4), "after an ignored press, later: counts");
    CHECK(!uictl_press_ignored(1400, 1200, 1, 1080, 500, 0, 5, 0, 4, 4), "after an ignored press, elsewhere: counts");
    /* the window is at most UICTL_DBL_CAP_MS (500), whatever the system's
     * double-click time (up to 5 s) */
    CHECK(UICTL_DBL_CAP_MS == 500, "cap is 500 ms");
    CHECK(uictl_press_ignored(1500, 1000, 0, 1080, 5000, 0, 0, 0, 4, 4), "5 s setting: 500 ms still ignored");
    CHECK(!uictl_press_ignored(1501, 1000, 0, 1080, 5000, 0, 0, 0, 4, 4), "5 s setting: capped at 500 ms");
    CHECK(!uictl_press_ignored(3000, 1000, 0, 1080, 5000, 1, 0, 0, 4, 4), "5 s setting: a late dblclk counts");
    CHECK(!uictl_press_ignored(1300, 1000, 0, 1080, 200, 0, 0, 0, 4, 4), "a shorter setting is kept (200 ms)");
    printf("uictl_test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
