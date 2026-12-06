/*
 * TurkishDPI - main window and tray icon.
 *
 * Hand-drawn dark UI: plain Win32 + GDI+ (flat API, anti-aliased shapes) and
 * GDI ClearType text. No framework, no web view: the window costs a few
 * hundred KB while open and nothing at all while hidden.
 *
 * Layout (docs/design/SCREENS.md, "Layout A"): one fixed 400x520 window with
 * three pages - Durum (status), Ayrıntılar (details), Ayarlar (settings).
 * Everything clickable is a native BUTTON with BS_OWNERDRAW, so Tab/Space/
 * Enter work through IsDialogMessageW and screen readers read the button
 * text. The parent only paints static content (texts, cards, lists).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <ole2.h>
#include <shellapi.h>
#include <commctrl.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "syslib.h"
#include "app.h"
#include "presets.h"
#include "uictl.h"
#include "traypolicy.h"
#include "version.h"
#include "report.h"
#include "netkind.h"
#include "diag.h"
#include "learn.h"
#include "motion.h"
#include "ui_tokens.h"

/* ---------- minimal GDI+ flat API ---------- */
typedef struct { UINT32 ver; void *cb; BOOL no_thread; BOOL no_codecs; } GpStartupInput;
typedef void GpGraphics, GpBrush, GpPen, GpPath;
typedef struct { float X, Y; } GpPointF;
#define GPAPI __stdcall
/*
 * Resolved at run time from System32 (gdiplus_load) instead of being a
 * static import: on Windows 7/8 gdiplus.dll is not a KnownDLL, so this
 * elevated exe would otherwise load a gdiplus.dll planted next to it.
 */
typedef int (GPAPI *GdiplusStartup_t)(ULONG_PTR *, const GpStartupInput *, void *);
static GdiplusStartup_t p_GdiplusStartup;
#define GdiplusStartup p_GdiplusStartup
typedef int (GPAPI *GdipCreateFromHDC_t)(HDC, GpGraphics **);
static GdipCreateFromHDC_t p_GdipCreateFromHDC;
#define GdipCreateFromHDC p_GdipCreateFromHDC
typedef int (GPAPI *GdipDeleteGraphics_t)(GpGraphics *);
static GdipDeleteGraphics_t p_GdipDeleteGraphics;
#define GdipDeleteGraphics p_GdipDeleteGraphics
typedef int (GPAPI *GdipSetSmoothingMode_t)(GpGraphics *, int);
static GdipSetSmoothingMode_t p_GdipSetSmoothingMode;
#define GdipSetSmoothingMode p_GdipSetSmoothingMode
typedef int (GPAPI *GdipCreateSolidFill_t)(DWORD, GpBrush **);
static GdipCreateSolidFill_t p_GdipCreateSolidFill;
#define GdipCreateSolidFill p_GdipCreateSolidFill
typedef int (GPAPI *GdipDeleteBrush_t)(GpBrush *);
static GdipDeleteBrush_t p_GdipDeleteBrush;
#define GdipDeleteBrush p_GdipDeleteBrush
typedef int (GPAPI *GdipCreatePen1_t)(DWORD, float, int, GpPen **);
static GdipCreatePen1_t p_GdipCreatePen1;
#define GdipCreatePen1 p_GdipCreatePen1
typedef int (GPAPI *GdipSetPenStartCap_t)(GpPen *, int);
static GdipSetPenStartCap_t p_GdipSetPenStartCap;
#define GdipSetPenStartCap p_GdipSetPenStartCap
typedef int (GPAPI *GdipSetPenEndCap_t)(GpPen *, int);
static GdipSetPenEndCap_t p_GdipSetPenEndCap;
#define GdipSetPenEndCap p_GdipSetPenEndCap
typedef int (GPAPI *GdipSetPenLineJoin_t)(GpPen *, int);
static GdipSetPenLineJoin_t p_GdipSetPenLineJoin;
#define GdipSetPenLineJoin p_GdipSetPenLineJoin
typedef int (GPAPI *GdipDeletePen_t)(GpPen *);
static GdipDeletePen_t p_GdipDeletePen;
#define GdipDeletePen p_GdipDeletePen
typedef int (GPAPI *GdipFillEllipse_t)(GpGraphics *, GpBrush *, float, float, float, float);
static GdipFillEllipse_t p_GdipFillEllipse;
#define GdipFillEllipse p_GdipFillEllipse
typedef int (GPAPI *GdipDrawEllipse_t)(GpGraphics *, GpPen *, float, float, float, float);
static GdipDrawEllipse_t p_GdipDrawEllipse;
#define GdipDrawEllipse p_GdipDrawEllipse
typedef int (GPAPI *GdipDrawArc_t)(GpGraphics *, GpPen *, float, float, float, float, float, float);
static GdipDrawArc_t p_GdipDrawArc;
#define GdipDrawArc p_GdipDrawArc
typedef int (GPAPI *GdipDrawLine_t)(GpGraphics *, GpPen *, float, float, float, float);
static GdipDrawLine_t p_GdipDrawLine;
#define GdipDrawLine p_GdipDrawLine
typedef int (GPAPI *GdipDrawLines_t)(GpGraphics *, GpPen *, const GpPointF *, int);
static GdipDrawLines_t p_GdipDrawLines;
#define GdipDrawLines p_GdipDrawLines
typedef int (GPAPI *GdipFillPolygon_t)(GpGraphics *, GpBrush *, const GpPointF *, int, int);
static GdipFillPolygon_t p_GdipFillPolygon;
#define GdipFillPolygon p_GdipFillPolygon
typedef int (GPAPI *GdipCreatePath_t)(int, GpPath **);
static GdipCreatePath_t p_GdipCreatePath;
#define GdipCreatePath p_GdipCreatePath
typedef int (GPAPI *GdipAddPathArc_t)(GpPath *, float, float, float, float, float, float);
static GdipAddPathArc_t p_GdipAddPathArc;
#define GdipAddPathArc p_GdipAddPathArc
typedef int (GPAPI *GdipClosePathFigure_t)(GpPath *);
static GdipClosePathFigure_t p_GdipClosePathFigure;
#define GdipClosePathFigure p_GdipClosePathFigure
typedef int (GPAPI *GdipFillPath_t)(GpGraphics *, GpBrush *, GpPath *);
static GdipFillPath_t p_GdipFillPath;
#define GdipFillPath p_GdipFillPath
typedef int (GPAPI *GdipDrawPath_t)(GpGraphics *, GpPen *, GpPath *);
static GdipDrawPath_t p_GdipDrawPath;
#define GdipDrawPath p_GdipDrawPath
typedef int (GPAPI *GdipDeletePath_t)(GpPath *);
static GdipDeletePath_t p_GdipDeletePath;
#define GdipDeletePath p_GdipDeletePath

static int gdiplus_load(void) {
    HMODULE h = load_system_dll(L"gdiplus.dll");
    if (!h) return 0;
    p_GdiplusStartup = (GdiplusStartup_t)(void *)GetProcAddress(h, "GdiplusStartup");
    p_GdipCreateFromHDC = (GdipCreateFromHDC_t)(void *)GetProcAddress(h, "GdipCreateFromHDC");
    p_GdipDeleteGraphics = (GdipDeleteGraphics_t)(void *)GetProcAddress(h, "GdipDeleteGraphics");
    p_GdipSetSmoothingMode = (GdipSetSmoothingMode_t)(void *)GetProcAddress(h, "GdipSetSmoothingMode");
    p_GdipCreateSolidFill = (GdipCreateSolidFill_t)(void *)GetProcAddress(h, "GdipCreateSolidFill");
    p_GdipDeleteBrush = (GdipDeleteBrush_t)(void *)GetProcAddress(h, "GdipDeleteBrush");
    p_GdipCreatePen1 = (GdipCreatePen1_t)(void *)GetProcAddress(h, "GdipCreatePen1");
    p_GdipSetPenStartCap = (GdipSetPenStartCap_t)(void *)GetProcAddress(h, "GdipSetPenStartCap");
    p_GdipSetPenEndCap = (GdipSetPenEndCap_t)(void *)GetProcAddress(h, "GdipSetPenEndCap");
    p_GdipSetPenLineJoin = (GdipSetPenLineJoin_t)(void *)GetProcAddress(h, "GdipSetPenLineJoin");
    p_GdipDeletePen = (GdipDeletePen_t)(void *)GetProcAddress(h, "GdipDeletePen");
    p_GdipFillEllipse = (GdipFillEllipse_t)(void *)GetProcAddress(h, "GdipFillEllipse");
    p_GdipDrawEllipse = (GdipDrawEllipse_t)(void *)GetProcAddress(h, "GdipDrawEllipse");
    p_GdipDrawArc = (GdipDrawArc_t)(void *)GetProcAddress(h, "GdipDrawArc");
    p_GdipDrawLine = (GdipDrawLine_t)(void *)GetProcAddress(h, "GdipDrawLine");
    p_GdipDrawLines = (GdipDrawLines_t)(void *)GetProcAddress(h, "GdipDrawLines");
    p_GdipFillPolygon = (GdipFillPolygon_t)(void *)GetProcAddress(h, "GdipFillPolygon");
    p_GdipCreatePath = (GdipCreatePath_t)(void *)GetProcAddress(h, "GdipCreatePath");
    p_GdipAddPathArc = (GdipAddPathArc_t)(void *)GetProcAddress(h, "GdipAddPathArc");
    p_GdipClosePathFigure = (GdipClosePathFigure_t)(void *)GetProcAddress(h, "GdipClosePathFigure");
    p_GdipFillPath = (GdipFillPath_t)(void *)GetProcAddress(h, "GdipFillPath");
    p_GdipDrawPath = (GdipDrawPath_t)(void *)GetProcAddress(h, "GdipDrawPath");
    p_GdipDeletePath = (GdipDeletePath_t)(void *)GetProcAddress(h, "GdipDeletePath");
    return p_GdiplusStartup && p_GdipCreateFromHDC && p_GdipDeleteGraphics && p_GdipSetSmoothingMode && p_GdipCreateSolidFill && p_GdipDeleteBrush && p_GdipCreatePen1 && p_GdipSetPenStartCap && p_GdipSetPenEndCap && p_GdipSetPenLineJoin && p_GdipDeletePen && p_GdipFillEllipse && p_GdipDrawEllipse && p_GdipDrawArc && p_GdipDrawLine && p_GdipDrawLines && p_GdipFillPolygon && p_GdipCreatePath && p_GdipAddPathArc && p_GdipClosePathFigure && p_GdipFillPath && p_GdipDrawPath && p_GdipDeletePath;
}


/* ---------- palette (docs/design/tokens.json via the generated ui_tokens.h) ---------- */
typedef struct {
    COLORREF bg, surface, hover, sunken, border, text, text2, text3, focus;
    COLORREF accent, accent_hover, on_accent, toggle_on;
    COLORREF ok, warn, busy, idle, error;
    COLORREF link;       /* link and banner-action text */
    COLORREF on_hover;   /* text and marks on a "hover" fill (high contrast: HighlightText) */
    COLORREF knob_on;    /* the knob of a switch that is on */
    COLORREF disabled;   /* text of a control that cannot be used now */
    COLORREF control;    /* border of a control: secondary button, site box, switch-off track, busy track */
    COLORREF knob_off;   /* the knob of a switch that is off */
    COLORREF tint_busy, tint_warn;   /* notice fills */
} palette_t;

/*
 * The two themes, both from the tokens (token pasting: a token missing in one
 * theme is a compile error). Roles (docs/design/V3-SPEC.md sections 1, 6):
 * the primary button is the neutral inverse button (button.primary.*, red is
 * for the brand mark and the tray only), the site box and the secondary
 * buttons are bg.raised with a border.control edge, the "sunken" site box is
 * bg.raised.
 */
#define TC(name) ((COLORREF)TOK_COLORREF(name))
#define PAL_FROM(T) {                                                                                         \
    .bg = TC(TOK_COLOR_##T##_BG_BASE), .surface = TC(TOK_COLOR_##T##_BG_RAISED),                              \
    .hover = TC(TOK_COLOR_##T##_BG_HOVER), .sunken = TC(TOK_COLOR_##T##_BG_RAISED),                           \
    .border = TC(TOK_COLOR_##T##_BORDER_SUBTLE), .text = TC(TOK_COLOR_##T##_TEXT_PRIMARY),                    \
    .text2 = TC(TOK_COLOR_##T##_TEXT_SECONDARY), .text3 = TC(TOK_COLOR_##T##_TEXT_TERTIARY),                  \
    .focus = TC(TOK_COLOR_##T##_FOCUS),                                                                       \
    .accent = TC(TOK_COLOR_##T##_BUTTON_PRIMARY_BG), .accent_hover = TC(TOK_COLOR_##T##_BUTTON_PRIMARY_HOVER), \
    .on_accent = TC(TOK_COLOR_##T##_BUTTON_PRIMARY_FG), .toggle_on = TC(TOK_COLOR_##T##_ACCENT),              \
    .ok = TC(TOK_COLOR_##T##_STATUS_OK), .warn = TC(TOK_COLOR_##T##_STATUS_WARN),                             \
    .busy = TC(TOK_COLOR_##T##_STATUS_BUSY), .idle = TC(TOK_COLOR_##T##_STATUS_IDLE),                         \
    .error = TC(TOK_COLOR_##T##_STATUS_ERROR),                                                                \
    .link = TC(TOK_COLOR_##T##_ACCENT), .on_hover = TC(TOK_COLOR_##T##_TEXT_PRIMARY),                         \
    .knob_on = TC(TOK_COLOR_##T##_SWITCH_KNOB), .disabled = TC(TOK_COLOR_##T##_TEXT_DISABLED),                \
    .control = TC(TOK_COLOR_##T##_BORDER_CONTROL), .knob_off = TC(TOK_COLOR_##T##_SWITCH_KNOB_OFF),           \
    .tint_busy = TC(TOK_COLOR_##T##_TINT_BUSY), .tint_warn = TC(TOK_COLOR_##T##_TINT_WARN),                   \
}
static const palette_t PAL_DARK = PAL_FROM(DARK);
static const palette_t PAL_LIGHT = PAL_FROM(LIGHT);
static palette_t g_pal;               /* the colours in use: a theme or built from system colours */
static const palette_t *P = &PAL_DARK;

/*
 * Theme: Windows' "app mode" (Settings > Personalization > Colours: light or
 * dark), HKCU AppsUseLightTheme. The process is elevated but runs as the same
 * user, so HKCU is that user's hive; the value only picks colours. Missing
 * value, an unreadable key or Windows before 10: dark. Re-read on
 * WM_SETTINGCHANGE "ImmersiveColorSet". High contrast wins over both themes.
 * --ui-preview --theme dark|light|system pins it (default dark: reproducible
 * shots).
 */
static int g_light;                   /* the light theme is in use (never in high contrast) */
static int g_force_theme;             /* 0 follow Windows, 1 dark, 2 light */

static int os_version(unsigned long *major, unsigned long *build) {
    typedef LONG (WINAPI *rtl_version_fn)(OSVERSIONINFOW *);
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    rtl_version_fn ver = nt ? (rtl_version_fn)(void *)GetProcAddress(nt, "RtlGetVersion") : NULL;
    OSVERSIONINFOW v;
    ZeroMemory(&v, sizeof(v));
    v.dwOSVersionInfoSize = sizeof(v);
    if (!ver || ver(&v) != 0) return 0;
    *major = v.dwMajorVersion;
    *build = v.dwBuildNumber;
    return 1;
}

static int system_light_theme(void) {
    HKEY k;
    DWORD v = 0, type = 0, n = sizeof(v);
    unsigned long major = 0, build = 0;
    LONG r;
    if (!os_version(&major, &build) || major < 10) return 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                      KEY_QUERY_VALUE, &k) != ERROR_SUCCESS)
        return 0;
    r = RegQueryValueExW(k, L"AppsUseLightTheme", NULL, &type, (BYTE *)&v, &n);
    RegCloseKey(k);
    return r == ERROR_SUCCESS && type == REG_DWORD && n == sizeof(v) && v != 0;
}

static int light_theme_on(void) {
    return g_force_theme ? g_force_theme == 2 : system_light_theme();
}

/*
 * High contrast (Windows "Contrast themes"): every painted colour comes from
 * the system colours, nothing is tinted or translucent, hover is the system
 * Highlight with HighlightText on it, focus is a 2 px ring in Highlight (in
 * HighlightText on a highlighted fill), links use HotLight. Switched live on
 * WM_SYSCOLORCHANGE / WM_THEMECHANGED / SPI_SETHIGHCONTRAST.
 * --ui-preview --hc black|white|system forces it for screenshots (black and
 * white are fixed tables of the Windows 11 "Night sky" / "Desert"-like
 * defaults, so shots are reproducible; system reads GetSysColor) without
 * touching the user's theme.
 */
static int g_hc;                      /* high contrast in use */
static int g_force_hc;                /* preview: 0 no, 1 black, 2 white, 3 system colours */

static COLORREF sys_color(int idx) {
    /*                    WINDOW    WINDOWTEXT HIGHLIGHT HIGHLIGHTTEXT BTNFACE  BTNTEXT  GRAYTEXT HOTLIGHT */
    static const COLORREF black[] = { RGB(0, 0, 0), RGB(255, 255, 255), RGB(0x1A, 0xEB, 0xFF), RGB(0, 0, 0),
                                      RGB(0, 0, 0), RGB(255, 255, 255), RGB(0x3F, 0xF2, 0x3F), RGB(255, 255, 0) };
    static const COLORREF white[] = { RGB(255, 255, 255), RGB(0, 0, 0), RGB(0x37, 0x00, 0x6E), RGB(255, 255, 255),
                                      RGB(255, 255, 255), RGB(0, 0, 0), RGB(0x60, 0x00, 0x00), RGB(0, 0, 0x9F) };
    int k;
    switch (idx) {
    case COLOR_WINDOW:        k = 0; break;
    case COLOR_WINDOWTEXT:    k = 1; break;
    case COLOR_HIGHLIGHT:     k = 2; break;
    case COLOR_HIGHLIGHTTEXT: k = 3; break;
    case COLOR_BTNFACE:       k = 4; break;
    case COLOR_BTNTEXT:       k = 5; break;
    case COLOR_GRAYTEXT:      k = 6; break;
    default:                  k = 7; break;   /* COLOR_HOTLIGHT */
    }
    if (g_force_hc == 1) return black[k];
    if (g_force_hc == 2) return white[k];
    return GetSysColor(idx);
}

static int high_contrast_on(void) {
    HIGHCONTRASTW hc;
    if (g_force_hc) return 1;
    ZeroMemory(&hc, sizeof(hc));
    hc.cbSize = sizeof(hc);
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
}

/* Picks the palette; returns 1 if anything changed. */
static int palette_refresh(void) {
    palette_t n;
    int hc = high_contrast_on(), light = !hc && light_theme_on();
    memset(&n, 0, sizeof(n));         /* compared with memcmp below */
    if (!hc) {
        n = light ? PAL_LIGHT : PAL_DARK;
    } else {
        COLORREF win = sys_color(COLOR_WINDOW), txt = sys_color(COLOR_WINDOWTEXT);
        COLORREF hi = sys_color(COLOR_HIGHLIGHT), hitxt = sys_color(COLOR_HIGHLIGHTTEXT);
        n.bg = n.surface = n.sunken = win;
        n.tint_busy = n.tint_warn = win;   /* no tints */
        n.control = txt;
        n.knob_off = txt;
        n.hover = hi;
        n.border = txt;
        n.text = n.text2 = n.text3 = txt;
        n.focus = hi;
        n.accent = sys_color(COLOR_BTNFACE);
        n.accent_hover = hi;
        n.on_accent = sys_color(COLOR_BTNTEXT);
        n.toggle_on = hi;
        n.ok = n.warn = n.busy = n.idle = n.error = txt;   /* no colour meaning: the glyphs carry it */
        n.link = sys_color(COLOR_HOTLIGHT);
        n.on_hover = hitxt;
        n.knob_on = hitxt;
        n.disabled = sys_color(COLOR_GRAYTEXT);
    }
    if (hc == g_hc && light == g_light && !memcmp(&n, &g_pal, sizeof(n)) && P == &g_pal) return 0;
    g_hc = hc;
    g_light = light;
    g_pal = n;
    P = &g_pal;
    return 1;
}

static DWORD AR(COLORREF c, int a) {
    return ((DWORD)a << 24) | ((DWORD)GetRValue(c) << 16) | ((DWORD)GetGValue(c) << 8) | GetBValue(c);
}

static COLORREF mix(COLORREF a, COLORREF b, int pct) {   /* pct of b over a */
    return RGB((GetRValue(a) * (100 - pct) + GetRValue(b) * pct) / 100,
               (GetGValue(a) * (100 - pct) + GetGValue(b) * pct) / 100,
               (GetBValue(a) * (100 - pct) + GetBValue(b) * pct) / 100);
}

/* ---------- window state ---------- */
static HWND g_wnd, g_edit;
static HINSTANCE g_inst;
static UINT g_taskbar_created;
static UINT g_show_msg;              /* TURKISHDPI_SHOW_MSG: a second start */
static ULONG_PTR g_gdip;
static float g_scale = 1.0f;
static HFONT f_display, f_title, f_body, f_caption, f_label, f_button;
static HBRUSH g_sunken_brush;
static HICON g_logo, g_tray_icons[6];
static int g_hot = 0, g_layout_n = -1;
static NOTIFYICONDATAW g_nid;
static WNDPROC g_edit_proc, g_btn_proc;
int g_payment_domains = 100;
/* developer counters, counted and read only by --ui-preview --churn */
static unsigned long g_cnt_status, g_cnt_ctl, g_cnt_paint, g_cnt_item, g_cnt_a11y, g_cnt_tray;

/* --ui-preview: UI only, mock state, no privileged or persistent action */
int g_ui_preview = 0;
#define CNT(c) do { if (g_ui_preview) (c)++; } while (0)
static float g_force_scale = 0.0f;   /* preview --scale; 0 = window DPI */
static int g_preview_shot = 0;       /* render off-screen, capture, exit */
static int g_preview_focus = 0;      /* --focus: draw this control as focused */
static int g_preview_press = 0;      /* --press: draw this control as pressed */
static int g_force_wa_w, g_force_wa_h;   /* --workarea WxH: pretend this is the work area */
static UINT g_sim_dpi;               /* --sim-dpi-move: the DPI the "monitor" has */
static int g_unattended;             /* no message box when the window cannot be created */
static int g_moving;                 /* between WM_ENTERSIZEMOVE and WM_EXITSIZEMOVE */
static int g_was_min;                /* the last WM_SIZE was a minimize */
static HWND g_last_focus;            /* control that had the focus when the window went inactive */
static int g_no_cache;               /* --no-cache: paint the page directly (compare with the cache) */
static int g_force_reduced;          /* 0 system; --reduced-motion 1: as if animations were off; --full-motion 2: on */
static void preview_action(const wchar_t *what);
static void cache_drop(void);
static void page_invalidate(const RECT *r);

static int g_page = PG_STATUS;

enum { IDM_AUTO = 1000, IDM_AUTOSTART, IDM_PAYMENT, IDM_LOG, IDM_INI, IDM_GITHUB,
       IDM_EXIT, IDM_SHOW, IDM_PAUSE, IDM_RESCAN, IDM_UNINSTALL, IDM_AVHELP, IDM_PROXY,
       IDM_DOWNLOAD_PAGE /* wrong WinDivert files (driver error 193/1006): the download page */,
       IDM_CHECK_UPDATE /* "Güncellemeleri denetle": ask GitHub now (no browser) */,
       IDM_PRESET = 1100 };

#define BASE_W UICTL_BASE_W
#define BASE_H UICTL_BASE_H

static int S(int v) { return (int)(v * g_scale + 0.5f); }
static float SF(float v) { return v * g_scale; }

/* ---------- controls ---------- */
/* the ids, kinds, pages and positions: uictl.h (one list, unit tested) */
typedef struct {
    int id, page, kind;
    int x, y, w, h;          /* logical px; site-test row is moved by layout() */
    HWND hwnd;
} ctl_t;

#define UICTL_CTL_(id, page, kind, x, y, w, h) { id, page, kind, x, y, w, h, NULL },
static ctl_t g_ctl[] = { UICTL_LIST(UICTL_CTL_) };
#define NCTL ((int)(sizeof(g_ctl) / sizeof(g_ctl[0])))
static int g_quiet[NCTL];             /* btn_proc: nesting depth of a quiet call per control */
static int g_quiet_on[NCTL];          /* btn_proc: redraw was switched off by the outermost call */

static const wchar_t *toggle_title(int id);
static void update_line(const ui_state_t *st, wchar_t *out, int n);

static ctl_t *ctl(int id) {
    for (int i = 0; i < NCTL; i++)
        if (g_ctl[i].id == id) return &g_ctl[i];
    return NULL;
}

/* switches and tabs: real check box / radio button, custom-drawn (ctl_style) */
static int ctl_custom(const ctl_t *c) {
    return c->kind == K_TOGGLE || c->kind == K_TAB;
}

static RECT ctl_rect(const ctl_t *c) {
    RECT r = { S(c->x), S(c->y), S(c->x + c->w), S(c->y + c->h) };
    return r;
}

/*
 * Screen-reader text. The pages are painted with GDI, so the status, the
 * details rows and the site-check result would be invisible to Narrator/NVDA.
 * Each block gets a STATIC child with the same text, placed over the painted
 * area and in reading order. Its window region is empty: it paints nothing
 * and takes no clicks (WS_CLIPCHILDREN keeps the parent's drawing), but its
 * bounds are on screen, so screen readers read it in place.
 */
/* A_BANNER: the notices no enabled banner button carries (an inert notice,
 * the "+N" others), placed over the banner, right after its button. */
enum { A_STATUS, A_DETAILS, A_TARGETS, A_SITE_LABEL, A_SITE_RESULT, A_SETTINGS, A_BANNER, A_COUNT };
static HWND g_a11y[A_COUNT];
static WNDPROC g_static_proc;

/* Never draws (also not into PrintWindow), never takes the mouse. */
static LRESULT CALLBACK a11y_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PRINT: case WM_PRINTCLIENT: return 0;
    case WM_NCHITTEST: return HTTRANSPARENT;
    }
    return CallWindowProcW(g_static_proc, h, msg, wp, lp);
}

/* ---------- clicks whose result arrives later ----------
 * A click on "Güncelle", "Windows açılışında başlat" or "Otomatik yöntem
 * seçimi" only posts a command: the controller runs it (a download, schtasks,
 * a scan that gives way) and the shown state changes seconds later, or never
 * (the command fails or is ignored). Until the controller has answered, the
 * view shows the expected result at once and ignores further clicks on that
 * control. UI thread only.
 *
 * "Answered": tickets. post_cmd() (and post_site_test()) return the ticket of
 * the queue entry that will carry out the request: 0 when the request was
 * dropped (queue full), otherwise a number that grows by one per queued entry
 * and may wrap; a request merged into an entry that is still queued (a second
 * "Yeniden tara") gets that entry's ticket. When the controller has finished
 * the entry with ticket t - its effects already written to g_ui - it sets
 * g_ui.cmd_done = t under g_lock and refreshes the window. Entries are
 * finished in queue order, so a pending item with ticket t is answered as
 * soon as (int)(cmd_done - t) >= 0; an earlier entry finishing never ends a
 * later item, and two quick clicks on different toggles are answered one
 * after the other. The UI numbers nothing itself and guesses no merges. A
 * post that returned 0 creates no pending item: the click shows no result,
 * because nothing will happen.
 *
 * While cmd_done has never changed since the window was created (a
 * controller that does not report) the answer cannot be known: the pending
 * display ends after PEND_MS. Once it has changed, a command may legitimately
 * take minutes (update download), so only a dead controller is caught, after
 * PEND_MAX_MS.
 */
#define WM_UI_CLICK (WM_APP + 40)   /* a switch / tab click, run after its own message (wndproc) */
#define PEND_MS 10000
#define PEND_MAX_MS 300000
#define TIMER_PEND 3
#define TIMER_PV 4        /* --ui-preview mock controller */
typedef struct { int on, want; DWORD since; unsigned ticket; } pend_t;
static pend_t g_pend_update, g_pend_start, g_pend_auto, g_pend_upd;
static unsigned g_done0;           /* cmd_done when the window was created */
static int g_done0_set, g_cmd_moved;

static unsigned cmd_done_now(void) {
    unsigned d;
    EnterCriticalSection(&g_lock);
    d = g_ui.cmd_done;
    LeaveCriticalSection(&g_lock);
    if (!g_done0_set) { g_done0 = d; g_done0_set = 1; }
    else if (d != g_done0) g_cmd_moved = 1;
    return d;
}

/* ticket: what the post of this item's command returned (never 0) */
static void pend_start(pend_t *p, int want, unsigned ticket) {
    cmd_done_now();
    p->on = 1;
    p->want = want;
    p->since = GetTickCount();
    p->ticket = ticket;
    if (g_wnd) SetTimer(g_wnd, TIMER_PEND, 500, NULL);   /* ends it even if no status arrives */
}

static unsigned pv_post(LONG cmd, LONG arg);   /* --ui-preview: mock controller, below */
static void pv_tick(void);

/* Every command the UI queues goes through here: the real queue (or the
 * preview's mock controller). Returns the ticket, 0 = dropped. post_cmd
 * returns 1/0 until the controller's ticket change is merged; then the cast
 * is a no-op and the value is the real ticket. */
static unsigned ui_post(LONG cmd, LONG arg) {
    return g_ui_preview ? pv_post(cmd, arg) : (unsigned)post_cmd(cmd, arg);
}

/* the controller has answered this item's command, or has gone silent */
static int pend_over(const pend_t *p) {
    unsigned d = cmd_done_now();
    if (g_cmd_moved && (int)(d - p->ticket) >= 0) return 1;
    return (DWORD)(GetTickCount() - p->since) > (DWORD)(g_cmd_moved ? PEND_MAX_MS : PEND_MS);
}

/* ---------- state helpers ---------- */
static void snapshot(ui_state_t *st) {
    EnterCriticalSection(&g_lock);
    *st = g_ui;
    LeaveCriticalSection(&g_lock);
    if (g_pend_update.on) {   /* a click on the update banner: "Güncelleniyor" until it is answered */
        if (st->update_state != g_pend_update.want || !st->update_tag[0] || pend_over(&g_pend_update))
            g_pend_update.on = 0;
        else
            st->update_state = UPD_UI_BUSY;
    }
}

static COLORREF state_color(state_kind_t k) {
    switch (k) {
    case ST_ACTIVE:   return P->ok;
    case ST_PARTIAL:  return P->warn;
    case ST_SCANNING:
    case ST_STARTING: return P->busy;
    case ST_STANDBY:
    case ST_PAUSED:
    case ST_OFFLINE:
    case ST_MANAGED:  return P->idle;   /* a decision, not an error */
    default:          return P->error;
    }
}

/* tray icons: 1 ok, 2 busy, 3 idle, 4 error, 5 warn (0 = app icon) */
static int tray_icon_index(state_kind_t k) {
    switch (k) {
    case ST_ACTIVE:   return 1;
    case ST_SCANNING:
    case ST_STARTING: return 2;
    case ST_STANDBY:
    case ST_PAUSED:
    case ST_OFFLINE:
    case ST_MANAGED:  return 3;   /* idle, never the error icon */
    case ST_PARTIAL:  return 5;
    default:          return 4;
    }
}

static int driver_problem(const ui_state_t *st) {
    return st->kind == ST_ERROR && st->driver_err != 0;
}

/* Short, non-technical headline; the controller's own text stays in
 * Ayrıntılar and the tray tooltip. */
static const wchar_t *kind_headline(const ui_state_t *st) {
    switch (st->kind) {
    case ST_ACTIVE:   return L"Koruma açık";
    case ST_PARTIAL:  return L"Kısmen çalışıyor";
    case ST_STARTING:
    case ST_SCANNING: return L"Hazırlanıyor…";
    case ST_STANDBY:  return L"Engel yok";
    case ST_PAUSED:   return L"Duraklatıldı";
    case ST_OFFLINE:
        if (st->net_note == NOTE_CAPTIVE) return L"Ağa giriş gerekiyor";
        if (st->net_note == NOTE_CLOCK) return L"Saat yanlış olabilir";
        return L"İnternet yok";
    case ST_MANAGED:  return L"Bu ağda kapalı";
    default:
        if (st->driver_err == 193 || st->driver_err == 1006) return L"Dosyalar uygun değil";
        if (st->app_err) return L"Motor başlatılamadı";
        return driver_problem(st) ? L"Sürücü başlatılamadı" : L"Çalışamıyor";
    }
}

static const wchar_t *kind_sub(const ui_state_t *st) {
    switch (st->kind) {
    case ST_ACTIVE:   return L"Engelli siteler açılıyor.";
    case ST_PARTIAL:  return L"Bazı siteler açılmıyor olabilir.";
    case ST_STARTING:
        /* the only start that carries a detail is the quiet start held by a
         * conflicting service: tell the user what it waits for */
        if (st->detail[0]) return st->detail;
        /* fall through */
    case ST_SCANNING: return st->learned == 0
                             ? L"Bu ağda ilk kez en iyi yöntem aranıyor. Bu bir dakika sürebilir."
                             : L"En uygun yöntem aranıyor.";
    case ST_STANDBY:  return L"Gerekirse kendiliğinden devreye girer.";
    case ST_PAUSED:   return L"Koruma kapalı.";
    case ST_OFFLINE:
        if (st->net_note == NOTE_CAPTIVE)
            return L"Ağın giriş sayfasını tarayıcıda açın. Ardından kendiliğinden başlar.";
        if (st->net_note == NOTE_CLOCK)
            return L"Bilgisayarın saatini ve tarihini düzeltin. Ardından kendiliğinden başlar.";
        return L"Bağlantı gelince kendiliğinden başlar.";
    case ST_MANAGED:
        return L"Okul ya da kurum ağı bağlantıları denetliyor olabilir. TurkishDPI bu ağda kapalı kalır.";
    default: {        /* errors: the controller's actionable text */
        static wchar_t msg[300];   /* UI thread only */
        /* the headline names it; the detail explains it (never twice) */
        if (driver_problem(st) || (st->app_err && st->detail[0])) return st->detail;
        if (st->detail[0] && wcscmp(st->detail, st->status) != 0) {
            _snwprintf(msg, 299, L"%ls. %ls", st->status, st->detail);
            msg[299] = 0;
            return msg;
        }
        return st->status;
    }
    }
}

static const wchar_t *speed_word(int ms) {
    return ms < 250 ? L"iyi" : ms < 600 ? L"orta" : L"yavaş";
}

enum { A_NONE, A_SITE, A_RETRY, A_FIX, A_RESUME, A_DOWNLOAD, A_NETGATE };

static int action_for(const ui_state_t *st) {
    switch (st->kind) {
    case ST_ACTIVE:
    case ST_STANDBY: return A_SITE;
    case ST_PARTIAL: return A_RETRY;
    case ST_PAUSED:  return A_RESUME;
    case ST_MANAGED: return A_NETGATE;
    case ST_ERROR:
        /* missing / blocked files: antivirus help; wrong or altered files:
         * the download page; another WinDivert loaded: needs a reboot, a
         * retry cannot help */
        if (st->driver_err == 2 || st->driver_err == 126 || st->driver_err == 1275 ||
            st->driver_err == 1920) return A_FIX;
        if (st->driver_err == 193 || st->driver_err == 1006) return A_DOWNLOAD;
        if (st->driver_err == 654 || st->driver_err == 50) return A_NONE;
        /* no job object / a failed image check: TurkishDPI (or Windows) has
         * to be restarted, a retry here cannot help */
        if (st->app_err == 2) return A_NONE;
        return A_RETRY;
    default:         return A_NONE;
    }
}

static const wchar_t *action_label(int a) {
    switch (a) {
    case A_SITE:   return L"Bir site açılmıyor mu?";
    case A_RETRY:  return L"Yeniden dene";
    case A_FIX:    return L"Nasıl düzeltilir?";
    case A_RESUME: return L"Korumayı aç";
    case A_DOWNLOAD: return L"İndirme sayfası";
    case A_NETGATE: return L"Yine de çalıştır";
    default:       return L"";
    }
}

/*
 * Notice banner: one line at a time, the other notices are counted as "+N".
 * Kind: 0 none, 1 update (any step), 2 proxy, 3 rival tool.
 *
 *   rank  notice                        text                              click
 *   1     update working                Güncelleniyor: <sürüm>…           none (control disabled)
 *         (UPD_UI_BUSY: a download after  (Güncellemeler denetleniyor…
 *         a click, a check asked for,      while only checking)
 *         the install; or a click the
 *         controller has not answered)
 *   2     system proxy broken           Bozuk bir proxy ayarı bulundu     "Onar →": asks, then repairs
 *   3     rival bypass tool running     <araç> çalışıyor; …               none (nothing to press here;
 *                                                                          control disabled)
 *   4     update failed (UPD_UI_FAILED: <the reason, one short line>     "Yeniden dene →": checks and
 *         at once after a click, after                                    downloads again (no browser)
 *         3 failures in a row when
 *         automatic, or a rollback)
 *   5     update staged (UPD_UI_STAGED, <sürüm> hazır: uygun anda        "Şimdi kur →": installs and
 *         automatic mode)               kurulacak                         restarts now
 *   6     update offered (UPD_UI_OFFER, Yeni sürüm hazır: <sürüm>         "Güncelle →": downloads,
 *         one-click mode)                                                 installs, restarts
 *
 * Why: a running operation always stays visible, so the click that started it
 * is answered and nothing else takes its place mid-way; then what breaks the
 * connection (proxy, rival) before what is merely available (update). A
 * banner that has nothing to press is disabled, so it is not clickable by
 * mouse, Tab, Enter/Space or a screen reader's default action.
 */
static int banner_kind(const ui_state_t *st, int *others) {
    int upd = st->update_tag[0] != 0;
    int n = (st->proxy_broken ? 1 : 0) + (st->rival[0] ? 1 : 0) + (upd ? 1 : 0);
    *others = n > 0 ? n - 1 : 0;
    if (upd && st->update_state == UPD_UI_BUSY) return 1;
    return st->proxy_broken ? 2 : st->rival[0] ? 3 : upd ? 1 : 0;
}

/* Does the banner of this kind have an action right now? */
static int banner_enabled(const ui_state_t *st, int bk) {
    /* the proxy repair is not offered on a managed network (its proxy is the
     * network's, netkind_allowed): the banner only says so */
    return (bk == 2 && st->kind != ST_MANAGED) || (bk == 1 && st->update_state != UPD_UI_BUSY);
}

/* the tag shown; "-" is the placeholder of a check without a known tag */
static const wchar_t *shown_tag(const ui_state_t *st) {
    return wcscmp(st->update_tag, L"-") ? st->update_tag : L"";
}

static void banner_text(const ui_state_t *st, int kind, wchar_t *buf, int n) {
    if (kind == 1 && st->update_state == UPD_UI_BUSY && !shown_tag(st)[0])
        _snwprintf(buf, n - 1, L"%ls", L"Güncellemeler denetleniyor…");
    else if (kind == 1 && st->update_state == UPD_UI_BUSY)
        _snwprintf(buf, n - 1, L"Güncelleniyor: %ls…", st->update_tag);
    else if (kind == 1 && st->update_state == UPD_UI_FAILED)
        _snwprintf(buf, n - 1, L"%ls", st->update_why[0] ? st->update_why : L"Güncelleme yapılamadı");
    else if (kind == 1 && st->update_state == UPD_UI_STAGED)
        _snwprintf(buf, n - 1, L"%ls hazır: uygun anda kurulacak", st->update_tag);
    else if (kind == 1)
        _snwprintf(buf, n - 1, L"Yeni sürüm hazır: %ls", st->update_tag);
    else if (kind == 2 && st->kind == ST_MANAGED)
        _snwprintf(buf, n - 1, L"%ls", L"Bu ağda proxy ayarına dokunulmuyor");
    else if (kind == 2)
        _snwprintf(buf, n - 1, L"%ls", L"Bozuk bir proxy ayarı bulundu");
    else if (kind == 3)
        _snwprintf(buf, n - 1, L"%ls çalışıyor; çakışmayı önlemek için kapatın", st->rival);
    else
        buf[0] = 0;
    buf[n - 1] = 0;
}

/* what the update banner's button does in each step */
static const wchar_t *update_action(const ui_state_t *st) {
    switch (st->update_state) {
    case UPD_UI_BUSY:   return L"";
    case UPD_UI_FAILED: return L"Yeniden dene →";
    case UPD_UI_STAGED: return L"Şimdi kur →";
    default:            return L"Güncelle →";
    }
}

/* "." unless the text already ends a sentence ("…", ".", "!", "?") */
static const wchar_t *stop(const wchar_t *s) {
    size_t n = wcslen(s);
    wchar_t c = n ? s[n - 1] : 0;
    return !n || c == L'.' || c == L'…' || c == L'!' || c == L'?' ? L"" : L".";
}

/* Accessible name of the banner button (only shown while it has an action):
 * the notice and, in words, what pressing it does - the arrow label alone
 * ("Güncelle →") does not say it. */
static void banner_name(const ui_state_t *st, int kind, wchar_t *buf, int n) {
    wchar_t t[200];
    const wchar_t *what = kind == 2 && banner_enabled(st, 2) ? L"Onar: proxy ayarını kapatmayı sorar"
                        : kind == 1 && st->update_state == UPD_UI_FAILED
                              ? L"Yeniden dene: güncellemeyi yeniden denetler ve indirir"
                        : kind == 1 && st->update_state == UPD_UI_STAGED
                              ? L"Şimdi kur: güncellemeyi şimdi kurar, TurkishDPI birkaç saniyede yeniden başlar; "
                                L"basılmazsa bilgisayar kilitliyken ya da sonraki açılışta kurulur"
                        : kind == 1 && st->update_state == UPD_UI_OFFER
                              ? L"Güncelle: yeni sürümü indirip kurar, sonra yeniden başlar"
                        : L"";
    banner_text(st, kind, t, 200);
    if (what[0]) _snwprintf(buf, n - 1, L"%ls. %ls", t, what);
    else _snwprintf(buf, n - 1, L"%ls", t);
    buf[n - 1] = 0;
}

/* The notices no enabled banner button carries, in the banner's rank order:
 * an inert notice (installing, rival tool) and the ones behind "+N". */
static void banner_rest(const ui_state_t *st, wchar_t *buf, int n) {
    int others, bk = banner_kind(st, &others), cnt = 0, len;
    int kinds[4], nk = 0;
    wchar_t t[200], list[560];
    list[0] = 0;
    if (st->update_tag[0] && st->update_state == UPD_UI_BUSY) kinds[nk++] = 1;
    if (st->proxy_broken) kinds[nk++] = 2;
    if (st->rival[0]) kinds[nk++] = 3;
    if (st->update_tag[0] && st->update_state != UPD_UI_BUSY) kinds[nk++] = 1;
    for (int i = 0; i < nk; i++) {
        if (kinds[i] == bk && banner_enabled(st, bk)) continue;   /* the button says it */
        banner_text(st, kinds[i], t, 200);
        len = (int)wcslen(list);
        _snwprintf(list + len, 559 - len, L"%ls%ls%ls", cnt ? L" " : L"", t, stop(t));
        list[559] = 0;
        cnt++;
    }
    if (!cnt) buf[0] = 0;
    else _snwprintf(buf, n - 1, L"%ls %ls", cnt > 1 ? L"Uyarılar:" : L"Uyarı:", list);
    buf[n - 1] = 0;
}

/* "Açılan siteler x / n" counts the built-in targets only (the first nreq
 * rows; they decide - the user's sites below them are shown, not counted). */
static int req_count(const ui_state_t *st) {
    int n = st->nreq > 0 && st->nreq < st->ntargets ? st->nreq : st->ntargets;
    return n < PROBE_MAX_HOSTS ? n : PROBE_MAX_HOSTS;
}

/* The site check's hint while it has no result yet. */
static const wchar_t *site_hint(const ui_state_t *st) {
    return st->kind == ST_MANAGED ? L"Açılmayan bir siteyi yazın; TurkishDPI bu ağda kapalıyken yalnızca denetler."
                                  : L"Açılmayan bir siteyi yazın; TurkishDPI uygun yöntemi arar.";
}

static int ok_count(const ui_state_t *st) {
    int c = 0;
    for (int i = 0; i < req_count(st); i++)
        if (st->target_ok[i] == 1) c++;
    return c;
}

/* what the two toggles show: the pending result of a click, else the real value */
/* 1 on, 0 off, -1 not known yet (the controller has not asked Task Scheduler) */
static int autostart_real(void) {
    int v = g_ui_preview ? g_ui.autostart : autostart_enabled();
    return v < 0 ? -1 : v != 0;
}

static int ui_autostart(void) {
    int real = autostart_real();
    if (g_pend_start.on && (real == g_pend_start.want || pend_over(&g_pend_start)))
        g_pend_start.on = 0;
    return g_pend_start.on ? g_pend_start.want : real;
}

/* "Otomatik güncelle": the pending result of a click, else the setting */
static int ui_autoupd(void) {
    int real = g_auto_update != 0;
    if (g_pend_upd.on && (real == g_pend_upd.want || pend_over(&g_pend_upd)))
        g_pend_upd.on = 0;
    return g_pend_upd.on ? g_pend_upd.want : real;
}

static int ui_auto(void) {
    int real = g_auto != 0;
    if (g_pend_auto.on && (real == g_pend_auto.want || pend_over(&g_pend_auto)))
        g_pend_auto.on = 0;
    return g_pend_auto.on ? g_pend_auto.want : real;
}

/* Details page: y of the "Site kontrolü" section, below the target rows. */
static int details_site_y(int ntargets) {
    int n = ntargets < 1 ? 1 : ntargets > PROBE_MAX_HOSTS ? PROBE_MAX_HOSTS : ntargets;
    return 220 + n * 20 + 12;
}

/* ---------- drawing primitives ---------- */
static GpGraphics *gp(HDC dc) {
    GpGraphics *g = NULL;
    GdipCreateFromHDC(dc, &g);
    GdipSetSmoothingMode(g, 4);
    return g;
}

static void round_rect_path(GpPath *p, float x, float y, float w, float h, float r) {
    float d = r * 2;
    if (d > h) d = h;
    if (d > w) d = w;
    GdipAddPathArc(p, x, y, d, d, 180, 90);
    GdipAddPathArc(p, x + w - d, y, d, d, 270, 90);
    GdipAddPathArc(p, x + w - d, y + h - d, d, d, 0, 90);
    GdipAddPathArc(p, x, y + h - d, d, d, 90, 90);
    GdipClosePathFigure(p);
}

/* border < 0: none */
static void fill_round(HDC dc, RECT r, float rad, COLORREF fill, long border, float bw) {
    GpGraphics *g = gp(dc);
    GpPath *p;
    GpBrush *b;
    float inset = border >= 0 ? bw / 2 : 0;
    GdipCreatePath(0, &p);
    round_rect_path(p, r.left + inset, r.top + inset, (r.right - r.left) - 2 * inset - 1,
                    (r.bottom - r.top) - 2 * inset - 1, SF(rad));
    GdipCreateSolidFill(AR(fill, 255), &b);
    GdipFillPath(g, b, p);
    GdipDeleteBrush(b);
    if (border >= 0) {
        GpPen *pen;
        GdipCreatePen1(AR((COLORREF)border, 255), bw, 2, &pen);
        GdipDrawPath(g, pen, p);
        GdipDeletePen(pen);
    }
    GdipDeletePath(p);
    GdipDeleteGraphics(g);
}

/* Text / marks on a fill: in high contrast a hovered or selected fill is the
 * system Highlight, so what is on it must be HighlightText. */
static COLORREF on_fill(int filled, COLORREF normal) {
    return g_hc && filled ? P->on_hover : normal;
}

/* filled: the shape under the ring is a high-contrast Highlight fill */
static void focus_ring_on(HDC dc, RECT r, float rad, int filled) {
    GpGraphics *g = gp(dc);
    GpPath *p;
    GpPen *pen;
    float w = SF(2);
    GdipCreatePath(0, &p);
    round_rect_path(p, r.left + w / 2, r.top + w / 2, (r.right - r.left) - w - 1,
                    (r.bottom - r.top) - w - 1, SF(rad));
    GdipCreatePen1(AR(on_fill(filled, P->focus), 255), w, 2, &pen);
    GdipDrawPath(g, pen, p);
    GdipDeletePen(pen);
    GdipDeletePath(p);
    GdipDeleteGraphics(g);
}

static void focus_ring(HDC dc, RECT r, float rad) {
    focus_ring_on(dc, r, rad, 0);
}

enum { GL_CHECK, GL_BANG, GL_PAUSE, GL_PLAY, GL_CROSS, GL_DASH, GL_SHIELD, GL_NOWIFI, GL_UP };

/* Line glyph centred on (cx, cy); s = glyph size, t = stroke width. */
static void glyph(HDC dc, int kind, float cx, float cy, float s, float t, COLORREF col) {
    GpGraphics *g = gp(dc);
    GpPen *pen;
    GpBrush *b;
    GdipCreatePen1(AR(col, 255), t, 2, &pen);
    GdipSetPenStartCap(pen, 2);
    GdipSetPenEndCap(pen, 2);
    GdipSetPenLineJoin(pen, 2);
    switch (kind) {
    case GL_CHECK: {
        GpPointF pts[3] = { { cx - s * 0.45f, cy + s * 0.02f }, { cx - s * 0.12f, cy + s * 0.33f },
                            { cx + s * 0.45f, cy - s * 0.32f } };
        GdipDrawLines(g, pen, pts, 3);
        break;
    }
    case GL_BANG:
        GdipDrawLine(g, pen, cx, cy - s * 0.45f, cx, cy + s * 0.12f);
        GdipCreateSolidFill(AR(col, 255), &b);
        GdipFillEllipse(g, b, cx - t * 0.7f, cy + s * 0.42f - t * 0.7f, t * 1.4f, t * 1.4f);
        GdipDeleteBrush(b);
        break;
    case GL_PAUSE:
        GdipDrawLine(g, pen, cx - s * 0.2f, cy - s * 0.4f, cx - s * 0.2f, cy + s * 0.4f);
        GdipDrawLine(g, pen, cx + s * 0.2f, cy - s * 0.4f, cx + s * 0.2f, cy + s * 0.4f);
        break;
    case GL_PLAY: {
        GpPointF pts[3] = { { cx - s * 0.3f, cy - s * 0.42f }, { cx + s * 0.42f, cy },
                            { cx - s * 0.3f, cy + s * 0.42f } };
        GdipCreateSolidFill(AR(col, 255), &b);
        GdipFillPolygon(g, b, pts, 3, 0);
        GdipDeleteBrush(b);
        break;
    }
    case GL_CROSS:
        GdipDrawLine(g, pen, cx - s * 0.36f, cy - s * 0.36f, cx + s * 0.36f, cy + s * 0.36f);
        GdipDrawLine(g, pen, cx + s * 0.36f, cy - s * 0.36f, cx - s * 0.36f, cy + s * 0.36f);
        break;
    case GL_DASH:
        GdipDrawLine(g, pen, cx - s * 0.3f, cy, cx + s * 0.3f, cy);
        break;
    case GL_SHIELD: {
        GpPointF pts[6] = { { cx, cy - s * 0.5f }, { cx + s * 0.42f, cy - s * 0.32f },
                            { cx + s * 0.36f, cy + s * 0.12f }, { cx, cy + s * 0.5f },
                            { cx - s * 0.36f, cy + s * 0.12f }, { cx - s * 0.42f, cy - s * 0.32f } };
        GpPointF closed[7];
        memcpy(closed, pts, sizeof(pts));
        closed[6] = pts[0];
        GdipDrawLines(g, pen, closed, 7);
        break;
    }
    case GL_NOWIFI:
        GdipDrawArc(g, pen, cx - s * 0.5f, cy - s * 0.3f, s, s, 225, 90);
        GdipDrawArc(g, pen, cx - s * 0.28f, cy - s * 0.04f, s * 0.56f, s * 0.56f, 225, 90);
        GdipCreateSolidFill(AR(col, 255), &b);
        GdipFillEllipse(g, b, cx - t * 0.7f, cy + s * 0.36f - t * 0.7f, t * 1.4f, t * 1.4f);
        GdipDeleteBrush(b);
        GdipDrawLine(g, pen, cx - s * 0.45f, cy - s * 0.45f, cx + s * 0.45f, cy + s * 0.45f);
        break;
    case GL_UP:
        GdipDrawLine(g, pen, cx, cy + s * 0.4f, cx, cy - s * 0.4f);
        GdipDrawLine(g, pen, cx - s * 0.32f, cy - s * 0.08f, cx, cy - s * 0.4f);
        GdipDrawLine(g, pen, cx + s * 0.32f, cy - s * 0.08f, cx, cy - s * 0.4f);
        break;
    }
    GdipDeletePen(pen);
    GdipDeleteGraphics(g);
}

static int state_glyph(state_kind_t k) {
    switch (k) {
    case ST_ACTIVE:  return GL_CHECK;
    case ST_PARTIAL: return GL_BANG;
    case ST_STANDBY: return GL_SHIELD;
    case ST_PAUSED:  return GL_PAUSE;
    case ST_OFFLINE: return GL_NOWIFI;
    case ST_ERROR:   return GL_CROSS;
    case ST_MANAGED: return GL_DASH;    /* off on purpose: neutral */
    default:         return -1;   /* scanning: spinner only */
    }
}

/*
 * --ui-preview --layout-report: every text drawn is measured against the
 * rectangle it is drawn in; one that does not fit (clipped or ellipsised) is
 * recorded with the control it belongs to (0 = the page itself) and its
 * position in the window. Developer tool only: costs nothing when off.
 */
typedef struct { int ctl; RECT r; int need_w, need_h; wchar_t s[120]; } lr_item_t;
static int g_lr_on;                   /* recording */
static int g_lr_ctl;                  /* the control being drawn (0: the page) */
static POINT g_lr_org;                /* its origin in the window's client area */
static lr_item_t g_lr[96];
static int g_lr_n;

static void lr_note(HDC dc, RECT r, const wchar_t *s, UINT flags) {
    RECT m = { 0, 0, 0, 0 };
    int w = r.right - r.left, h = r.bottom - r.top, bad;
    if (!s[0]) return;
    if (flags & DT_SINGLELINE) {
        DrawTextW(dc, s, -1, &m, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    } else {
        m.right = w;
        DrawTextW(dc, s, -1, &m, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
    }
    bad = m.right - m.left > w || m.bottom - m.top > h;
    if (!bad) return;
    for (int i = 0; i < g_lr_n; i++)   /* a control is drawn more than once */
        if (g_lr[i].ctl == g_lr_ctl && !wcsncmp(g_lr[i].s, s, 119)) return;
    if (g_lr_n >= (int)(sizeof(g_lr) / sizeof(g_lr[0]))) return;
    g_lr[g_lr_n].ctl = g_lr_ctl;
    g_lr[g_lr_n].r = r;
    OffsetRect(&g_lr[g_lr_n].r, g_lr_org.x, g_lr_org.y);
    g_lr[g_lr_n].need_w = m.right - m.left;
    g_lr[g_lr_n].need_h = m.bottom - m.top;
    _snwprintf(g_lr[g_lr_n].s, 119, L"%ls", s);
    g_lr[g_lr_n].s[119] = 0;
    g_lr_n++;
}

static void text(HDC dc, HFONT f, COLORREF c, RECT r, const wchar_t *s, UINT flags) {
    SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    if (g_lr_on) lr_note(dc, r, s, flags);
    DrawTextW(dc, s, -1, &r, flags | DT_NOPREFIX);
}

/* Centered, wrapped text with balanced lines (like CSS text-wrap: balance):
 * the narrowest width that keeps the same line count, so a short last
 * word is never left alone on its own line. */
static void text_balanced(HDC dc, HFONT f, COLORREF c, RECT r, const wchar_t *s) {
    const UINT fl = DT_CENTER | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX;
    int full = r.right - r.left, lo, hi, h0;
    RECT m = { 0, 0, full, 0 };
    SelectObject(dc, f);
    DrawTextW(dc, s, -1, &m, fl | DT_CALCRECT);
    h0 = m.bottom;
    lo = full / 2;
    hi = full;
    if (h0 > 0) {
        TEXTMETRICW tm;
        GetTextMetricsW(dc, &tm);
        if (h0 > tm.tmHeight) {               /* wraps: search the narrowest width */
            while (hi - lo > 2) {
                int mid = (lo + hi) / 2;
                RECT t = { 0, 0, mid, 0 };
                DrawTextW(dc, s, -1, &t, fl | DT_CALCRECT);
                if (t.bottom > h0) lo = mid; else hi = mid;
            }
            r.left += (full - hi) / 2;
            r.right = r.left + hi;
        }
    }
    text(dc, f, c, r, s, fl | DT_END_ELLIPSIS);
}

static RECT rc(int x, int y, int w, int h) {
    RECT r = { S(x), S(y), S(x + w), S(y + h) };
    return r;
}

static void hline(HDC dc, int x, int y, int w) {
    RECT r = { S(x), S(y), S(x + w), S(y) + (S(1) > 0 ? S(1) : 1) };
    HBRUSH b = CreateSolidBrush(P->border);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

/* ---------- fonts ---------- */
static int CALLBACK font_exists_cb(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp) {
    (void)lf; (void)tm; (void)type;
    *(int *)lp = 1;
    return 0;
}

static const wchar_t *font_face(void) {
    static int checked = 0, variable = 0;
    if (!checked) {
        LOGFONTW lf;
        HDC dc = GetDC(NULL);
        ZeroMemory(&lf, sizeof(lf));
        lf.lfCharSet = DEFAULT_CHARSET;
        wcscpy(lf.lfFaceName, L"Segoe UI Variable Text");
        EnumFontFamiliesExW(dc, &lf, font_exists_cb, (LPARAM)&variable, 0);
        ReleaseDC(NULL, dc);
        checked = 1;
    }
    return variable ? L"Segoe UI Variable Text" : L"Segoe UI";
}

static HFONT mkfont(int px, int weight) {
    return CreateFontW(-S(px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, font_face());
}

static void fonts_create(void) {
    HFONT *all[] = { &f_display, &f_title, &f_body, &f_caption, &f_label, &f_button };
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
        if (*all[i]) DeleteObject(*all[i]);
    f_display = mkfont(24, FW_SEMIBOLD);
    f_title   = mkfont(16, FW_SEMIBOLD);
    f_body    = mkfont(14, FW_NORMAL);
    f_caption = mkfont(12, FW_NORMAL);
    f_label   = mkfont(12, FW_SEMIBOLD);
    f_button  = mkfont(14, FW_SEMIBOLD);   /* primary button: body size, semibold */
    if (g_edit) SendMessageW(g_edit, WM_SETFONT, (WPARAM)f_body, TRUE);
}

/* ---------- layout ---------- */
static RECT a11y_rect(int i, int sy) {
    switch (i) {
    case A_STATUS:      return rc(24, 258, 352, 166);
    case A_DETAILS:     return rc(24, 62, 256, 120);
    case A_TARGETS:     return rc(24, 192, 224, sy - 6 - 192 > 20 ? sy - 6 - 192 : 20);
    case A_SITE_LABEL:  return rc(24, sy, 256, 20);
    case A_SITE_RESULT: return rc(24, sy + 62, 352, 52);
    case A_BANNER:      return rc(24, 60, 352, 36);
    default:            return rc(24, 366, 352, 104);
    }
}

static int a11y_page(int i) {
    return i == A_STATUS || i == A_BANNER ? PG_STATUS : i == A_SETTINGS ? PG_SETTINGS : PG_DETAILS;
}

/* an empty text hides the element (nothing to read) */
static void a11y_set(int i, const wchar_t *text) {
    wchar_t cur[600];
    if (!g_a11y[i]) return;
    GetWindowTextW(g_a11y[i], cur, 600);
    if (wcscmp(cur, text)) SetWindowTextW(g_a11y[i], text);   /* raises a name-change event */
    ShowWindow(g_a11y[i], a11y_page(i) == g_page && text[0] ? SW_SHOWNA : SW_HIDE);
}

/*
 * One-time announcements ("live region" behaviour) for text that changes
 * while the window is open and the focus is elsewhere: a notice banner that
 * appears or changes, the site-check result. Raised as a UI Automation
 * notification event (UiaRaiseNotificationEvent, Windows 10 1709 and later;
 * Narrator, NVDA and JAWS speak it) through a minimal provider whose element
 * is our window. Earlier Windows versions have no such event: there the text
 * is only in the screen-reader mirror (g_a11y), read when the user moves to
 * it. UI thread only.
 *
 * Nothing is loaded for users without assistive technology: the functions
 * are taken from uiautomationcore.dll / oleaut32.dll only when they are
 * already in our process (a UI Automation client has talked to our window),
 * or - when a screen reader has announced itself (SPI_GETSCREENREADER) -
 * loaded from System32 (load_system_dll; never a static import). And nothing
 * is raised when no client listens.
 *
 * No UI Automation header is used (older MinGW headers lack the notification
 * types): the provider interface is declared here with plain ints, the ABI of
 * the enums it replaces.
 */
typedef struct a11y_prov a11y_prov;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(a11y_prov *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(a11y_prov *);
    ULONG (STDMETHODCALLTYPE *Release)(a11y_prov *);
    HRESULT (STDMETHODCALLTYPE *get_ProviderOptions)(a11y_prov *, int *);
    HRESULT (STDMETHODCALLTYPE *GetPatternProvider)(a11y_prov *, int, IUnknown **);
    HRESULT (STDMETHODCALLTYPE *GetPropertyValue)(a11y_prov *, int, VARIANT *);
    HRESULT (STDMETHODCALLTYPE *get_HostRawElementProvider)(a11y_prov *, a11y_prov **);
} a11y_prov_vtbl;               /* IRawElementProviderSimple */
struct a11y_prov { const a11y_prov_vtbl *lpVtbl; };

#define A11Y_SERVER_SIDE_PROVIDER 2   /* ProviderOptions_ServerSideProvider */
#define A11Y_KIND_OTHER 4             /* NotificationKind_Other */
#define A11Y_IMPORTANT_MOST_RECENT 1  /* NotificationProcessing_ImportantMostRecent */

typedef HRESULT (WINAPI *uia_host_fn)(HWND, a11y_prov **);
typedef HRESULT (WINAPI *uia_note_fn)(a11y_prov *, int, int, BSTR, BSTR);
typedef BOOL (WINAPI *uia_listening_fn)(void);
typedef BSTR (WINAPI *sys_alloc_fn)(const OLECHAR *);
typedef void (WINAPI *sys_free_fn)(BSTR);
static uia_host_fn p_uia_host;
static uia_note_fn p_uia_note;
static uia_listening_fn p_uia_listening;
static sys_alloc_fn p_sys_alloc;
static sys_free_fn p_sys_free;
static int g_uia_state;               /* 0 not resolved yet, 1 usable, -1 no notification event here */
static unsigned long g_cnt_say;       /* --ui-preview: announcements asked for */
static unsigned long g_cnt_raised;    /* --ui-preview: ... raised to a listening client */
static wchar_t g_last_said[200];      /* --ui-preview: the last one */

static const GUID g_iid_unknown = { 0x00000000, 0x0000, 0x0000, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID g_iid_raw_simple = { 0xd6dd68d1, 0x86fd, 0x4332, { 0x86, 0x66, 0x9a, 0xbe, 0xde, 0xa2, 0xd2, 0x4c } };

static HRESULT STDMETHODCALLTYPE ap_query(a11y_prov *This, REFIID riid, void **ppv) {
    if (!memcmp(riid, &g_iid_unknown, sizeof(GUID)) || !memcmp(riid, &g_iid_raw_simple, sizeof(GUID))) {
        *ppv = This;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE ap_addref(a11y_prov *This) { (void)This; return 2; }   /* static object */
static ULONG STDMETHODCALLTYPE ap_release(a11y_prov *This) { (void)This; return 1; }
static HRESULT STDMETHODCALLTYPE ap_options(a11y_prov *This, int *ret) {
    (void)This;
    *ret = A11Y_SERVER_SIDE_PROVIDER;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE ap_pattern(a11y_prov *This, int id, IUnknown **ret) {
    (void)This; (void)id;
    *ret = NULL;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE ap_property(a11y_prov *This, int id, VARIANT *ret) {
    (void)This; (void)id;
    ret->vt = VT_EMPTY;   /* everything comes from the window's own (host) provider */
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE ap_host(a11y_prov *This, a11y_prov **ret) {
    (void)This;
    *ret = NULL;
    return p_uia_host && g_wnd ? p_uia_host(g_wnd, ret) : E_FAIL;
}
static const a11y_prov_vtbl g_ap_vtbl = {
    ap_query, ap_addref, ap_release, ap_options, ap_pattern, ap_property, ap_host
};
static a11y_prov g_ap = { &g_ap_vtbl };

/* 1 when an announcement can be raised now (see above); loads nothing unless
 * a client is already in our process or a screen reader runs */
static int uia_ready(void) {
    HMODULE u, o;
    BOOL reader = FALSE;
    if (g_uia_state) return g_uia_state > 0;
    u = GetModuleHandleW(L"uiautomationcore.dll");
    o = GetModuleHandleW(L"oleaut32.dll");
    if (!u || !o) {
        if (!SystemParametersInfoW(SPI_GETSCREENREADER, 0, &reader, 0) || !reader) return 0;   /* ask again next time */
        if (!u) u = load_system_dll(L"uiautomationcore.dll");
        if (!o) o = load_system_dll(L"oleaut32.dll");
        if (!u || !o) { g_uia_state = -1; return 0; }
    }
    p_uia_host = (uia_host_fn)(void *)GetProcAddress(u, "UiaHostProviderFromHwnd");
    p_uia_note = (uia_note_fn)(void *)GetProcAddress(u, "UiaRaiseNotificationEvent");
    p_uia_listening = (uia_listening_fn)(void *)GetProcAddress(u, "UiaClientsAreListening");
    p_sys_alloc = (sys_alloc_fn)(void *)GetProcAddress(o, "SysAllocString");
    p_sys_free = (sys_free_fn)(void *)GetProcAddress(o, "SysFreeString");
    g_uia_state = p_uia_host && p_uia_note && p_uia_listening && p_sys_alloc && p_sys_free ? 1 : -1;
    return g_uia_state > 0;
}

static void announce(const wchar_t *text) {
    BSTR s, act;
    if (!text[0] || !g_wnd) return;
    if (g_ui_preview) {
        g_cnt_say++;
        _snwprintf(g_last_said, 199, L"%ls", text);
        g_last_said[199] = 0;
    }
    if (!uia_ready() || !p_uia_listening()) return;
    s = p_sys_alloc(text);
    act = p_sys_alloc(L"TurkishDPI.Notice");
    if (s && act && SUCCEEDED(p_uia_note(&g_ap, A11Y_KIND_OTHER, A11Y_IMPORTANT_MOST_RECENT, s, act)) && g_ui_preview)
        g_cnt_raised++;
    if (s) p_sys_free(s);
    if (act) p_sys_free(act);
}

/* Announces a text when it differs from the one remembered at the last full
 * view update and the window is visible now. The first update and the one
 * ui_show() makes just before the window appears only remember: opening the
 * window is not news (the screen reader reads the window then), and a change
 * while it was hidden is part of what it shows when opened. */
static void announce_change(wchar_t *last, int n, int *known, const wchar_t *now, int visible) {
    if (*known && visible && wcscmp(last, now) && now[0]) announce(now);
    _snwprintf(last, n - 1, L"%ls", now);
    last[n - 1] = 0;
    *known = 1;
}

/* The same words the paint_* functions draw, as sentences. */
static void a11y_update(const ui_state_t *st) {
    wchar_t b[600], line[200];
    size_t n;
    const wchar_t *sub = kind_sub(st), *head = kind_headline(st);

    CNT(g_cnt_a11y);
    /* status page */
    _snwprintf(b, 599, L"Durum: %ls%ls%ls%ls%ls", head, stop(head), sub[0] ? L" " : L"", sub, stop(sub));
    b[599] = 0;
    if (st->kind == ST_ACTIVE || st->kind == ST_STANDBY || st->kind == ST_PARTIAL ||
        st->kind == ST_SCANNING || st->kind == ST_STARTING) {
        n = wcslen(b);
        _snwprintf(b + n, 599 - n, L" Ağ: %ls.", st->network[0] ? st->network : L"bilinmiyor");
        b[599] = 0;
        n = wcslen(b);
        if (st->kind == ST_SCANNING || st->kind == ST_STARTING) {
            if (st->scan_total > 0 && st->scan_pos > 0)
                _snwprintf(b + n, 599 - n, L" İlerleme: %d / %d.",
                           st->scan_pos > st->scan_total ? st->scan_total : st->scan_pos, st->scan_total);
            else
                _snwprintf(b + n, 599 - n, L" İlerleme: hazırlanıyor.");
        } else if (st->kind == ST_PARTIAL) {
            _snwprintf(b + n, 599 - n, L" Açılan siteler: %d / %d.", ok_count(st), req_count(st));
        } else if (st->avg_ms > 0) {
            _snwprintf(b + n, 599 - n, L" Hız: %d ms, %ls.", st->avg_ms, speed_word(st->avg_ms));
        }
        b[599] = 0;
    }
    a11y_set(A_STATUS, b);

    /* details: rows */
    if (st->preset >= 0 && st->preset < PRESET_COUNT)
        _snwprintf(b, 599, L"Yöntem: %ls.", PRESETS[st->preset].name);
    else
        wcscpy(b, L"Yöntem: yok.");
    b[599] = 0;
    n = wcslen(b);
    if (st->preset >= 0 && st->reason[0])
        _snwprintf(b + n, 599 - n, L" Mod: %ls, %ls.", g_auto ? L"otomatik" : L"elle", st->reason);
    else
        _snwprintf(b + n, 599 - n, L" Mod: %ls.", g_auto ? L"otomatik" : L"elle seçildi");
    b[599] = 0;
    n = wcslen(b);
    if (st->preset >= 0 && st->dns >= 0 && st->dns < DNS_SERVER_COUNT) {
        wchar_t ip[32];
        MultiByteToWideChar(CP_ACP, 0, DNS_SERVERS[st->dns].v4, -1, ip, 32);
        ip[31] = 0;
        if (st->dns_ms > 0)
            _snwprintf(b + n, 599 - n, L" DNS: %ls%ls, %d ms.", st->hybrid ? L"hibrit, " : L"", ip, st->dns_ms);
        else
            _snwprintf(b + n, 599 - n, L" DNS: %ls%ls.", st->hybrid ? L"hibrit, " : L"", ip);
    } else {
        _snwprintf(b + n, 599 - n, L" DNS: yok.");
    }
    b[599] = 0;
    n = wcslen(b);
    if (st->avg_ms > 0)
        _snwprintf(b + n, 599 - n, L" Bağlantı: %d ms, TCP ve TLS ortalaması.", st->avg_ms);
    b[599] = 0;
    n = wcslen(b);
    _snwprintf(b + n, 599 - n, L" Öğrenilen: %d / %d yöntem bu ağda denendi.", st->learned, PRESET_COUNT);
    b[599] = 0;
    a11y_set(A_DETAILS, b);

    /* details: test sites */
    wcscpy(b, L"Test siteleri:");
    for (int i = 0; i < st->ntargets && i < PROBE_MAX_HOSTS; i++) {
        int ok = st->target_ok[i];
        if (ok < 0) _snwprintf(line, 199, L" %ls, denenmedi;", st->target[i]);
        else if (ok) _snwprintf(line, 199, L" %ls, açık, %d ms;", st->target[i], st->target_ms[i]);
        else _snwprintf(line, 199, L" %ls, engelli;", st->target[i]);
        line[199] = 0;
        if (wcslen(b) + wcslen(line) < 599) wcscat(b, line);
    }
    if (!st->ntargets) wcscat(b, L" yok.");
    a11y_set(A_TARGETS, b);

    a11y_set(A_SITE_LABEL, L"Site kontrolü, site adresi");
    _snwprintf(b, 599, L"%ls", st->site_result[0] ? st->site_result : site_hint(st));
    b[599] = 0;
    if (st->st_packets) {
        n = wcslen(b);
        _snwprintf(b + n, 599 - n, L" İstatistik: %lu paket, %lu HTTPS, %lu HTTP, %lu DNS, %lu ödeme atlandı.",
                   st->st_packets, st->st_https, st->st_http, st->st_dns, st->st_excluded);
        b[599] = 0;
    }
    a11y_set(A_SITE_RESULT, b);

    {
        wchar_t upd[160];
        update_line(st, upd, 160);
        _snwprintf(b, 599, L"TurkishDPI " TURKISHDPI_VERSION_W L", Apache-2.0, kendi motoru, Shroudly çekirdeğinden. "
                   L"%ls. Kaldırma: TurkishDPI durdurulur; başlangıç görevi, ayarlar, öğrenilen bilgiler, günlük ve "
                   L"sürücü bu bilgisayardan silinir.", upd);
        b[599] = 0;
        a11y_set(A_SETTINGS, b);
    }

    banner_rest(st, b, 600);
    a11y_set(A_BANNER, b);
}

/* Settings page, under the version: when GitHub was last asked and, after an
 * update, which version this one replaced. */
static void update_line(const ui_state_t *st, wchar_t *out, int n) {
    wchar_t when[48];
    if (st->update_checked > 0) {
        ULARGE_INTEGER u;
        FILETIME ft, lft;
        SYSTEMTIME t;
        u.QuadPart = ((unsigned long long)st->update_checked + 11644473600ull) * 10000000ull;
        ft.dwLowDateTime = u.LowPart;
        ft.dwHighDateTime = u.HighPart;
        if (FileTimeToLocalFileTime(&ft, &lft) && FileTimeToSystemTime(&lft, &t))
            _snwprintf(when, 47, L"Son denetim: %02u.%02u.%04u %02u:%02u", t.wDay, t.wMonth, t.wYear, t.wHour, t.wMinute);
        else
            wcscpy(when, L"Son denetim: bilinmiyor");
    } else {
        wcscpy(when, L"Güncellemeler henüz denetlenmedi");
    }
    when[47] = 0;
    if (st->updated_from[0])
        _snwprintf(out, n - 1, L"%ls · %ls sürümünden güncellendi", when, st->updated_from);
    else
        _snwprintf(out, n - 1, L"%ls", when);
    out[n - 1] = 0;
}

static void layout(void) {
    int sy = details_site_y(g_layout_n);
    ctl(ID_TEST)->y = sy + 24;
    for (int i = 0; i < NCTL; i++) {
        RECT r = ctl_rect(&g_ctl[i]);
        if (g_ctl[i].hwnd)
            MoveWindow(g_ctl[i].hwnd, r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE);
    }
    for (int i = 0; i < A_COUNT; i++) {
        RECT r = a11y_rect(i, sy);
        if (g_a11y[i]) MoveWindow(g_a11y[i], r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE);
    }
    if (g_edit) {
        RECT r = rc(36, sy + 24, 236, 32);
        int fh = S(20);
        MoveWindow(g_edit, r.left, r.top + (r.bottom - r.top - fh) / 2, r.right - r.left, fh, FALSE);
        /* margins from the font, now that the box has its size: an edit
         * shrinks font margins that do not fit, and it was 10x10 px when the
         * font was set (and keeps the old scale's margins after a DPI change) */
        SendMessageW(g_edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(EC_USEFONTINFO, EC_USEFONTINFO));
    }
    cache_drop();
    RedrawWindow(g_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

/*
 * What the controls were last set to. The controller reports far more often
 * than anything visible changes (the engine counters every 2 s, re-checks
 * that end where they began), so a refresh first compares the view it would
 * show with this one and does nothing when they are the same. Anything a
 * refresh reads that can change what is shown belongs in view_t; a new
 * ui_state_t field is covered automatically (the whole struct is compared).
 */
typedef struct {
    ui_state_t st;                 /* started_tick and the engine counters zeroed */
    int page, mode_auto, auto_shown, autostart_shown, pay_shown, upd_shown;
    unsigned long cnt[5];          /* engine counters, compared apart (last member) */
} view_t;
#define VIEW_CORE ((int)offsetof(view_t, cnt))
static view_t g_shown;
static int g_shown_valid;

static void view_make(view_t *v) {
    memset(v, 0, sizeof(*v));
    snapshot(&v->st);
    v->cnt[0] = v->st.st_packets; v->cnt[1] = v->st.st_https; v->cnt[2] = v->st.st_http;
    v->cnt[3] = v->st.st_excluded; v->cnt[4] = v->st.st_dns;
    v->st.st_packets = v->st.st_https = v->st.st_http = v->st.st_excluded = v->st.st_dns = 0;
    v->st.started_tick = 0;        /* shown nowhere */
    v->st.cmd_done = 0;
    v->page = g_page;
    v->mode_auto = g_auto != 0;
    v->auto_shown = ui_auto();
    v->autostart_shown = ui_autostart();
    v->pay_shown = g_payment_shown != 0;
    v->upd_shown = ui_autoupd();
}

/* A window nobody can see (tray only, minimized) is not painted or updated;
 * ui_show() brings it up to date before it appears. */
static int view_visible(void) {
    return g_wnd && IsWindowVisible(g_wnd) && !IsIconic(g_wnd);
}

/* ---------- motion (docs/design/V3-SPEC.md section 8; src/app/motion.c) ----------
 * One clock: TIMER_MOTION ticks every TOK_MOTION_DURATION_TICK ms, and only
 * while something moves; progress comes from QueryPerformanceCounter, never
 * from counting ticks. The window hidden or minimised: every animation jumps
 * to its end state and the timer is killed; nothing starts while hidden, in
 * --ui-preview --shot (reproducible pictures) or with reduced motion
 * (SPI_GETCLIENTAREAANIMATION FALSE, re-read on WM_SETTINGCHANGE). Each
 * animation invalidates only its own rectangle.
 *
 * Wired so far (U3a): the switch knob (switch 150 ms, out) and the busy
 * ring's indeterminate spinner (spin-turn 1200 ms per turn, linear, at most
 * fps.spin-cap frames a second; after spin-max, or with reduced motion, a
 * still 3/4 arc). UI thread only. */
#define TIMER_MOTION 5
static int g_motion_timer;            /* TIMER_MOTION is set */
static int g_reduced;                 /* reduced motion */
static int g_spin_on;                 /* the busy ring is shown */
static motion_ms_t g_spin_start;      /* ... since */
static long long g_spin_frame = -1;   /* the last frame number painted (fps cap) */
static int g_spin_still;              /* the still arc after spin-max is drawn */
#define NKNOB 4                       /* ID_T_AUTO .. ID_T_UPD */
static motion_t g_knob[NKNOB];        /* knob position: 0 off, 1 on, 0.5 not known */
static int g_knob_known[NKNOB];

static motion_ms_t now_ms(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart && !QueryPerformanceFrequency(&f)) f.QuadPart = 1000;
    if (!QueryPerformanceCounter(&c)) return (motion_ms_t)GetTickCount64();
    return (motion_ms_t)(c.QuadPart / f.QuadPart) * 1000 + (motion_ms_t)((c.QuadPart % f.QuadPart) * 1000 / f.QuadPart);
}

/* may anything move now? */
static int motion_allowed(void) {
    return view_visible() && !g_reduced && !g_preview_shot;
}

static int knob_index(int id) {
    return id >= ID_T_AUTO && id <= ID_T_UPD ? id - ID_T_AUTO : -1;
}

/* the switch track (and its knob) inside the switch control's own rectangle;
 * draw_item draws it there, the motion clock invalidates it (+4) */
static RECT knob_track(RECT r) {
    RECT t = { r.right - S(48), (r.bottom - S(24)) / 2, r.right - S(4), (r.bottom - S(24)) / 2 + S(24) };
    return t;
}

/* the busy ring's circle inside the K_RING control (draw_ring) */
static RECT spin_rect(void) {
    ctl_t *c = ctl(ID_POWER);
    int half = c->w / 2;
    RECT r = { S(half - 64), S(c->h / 2 - 64), S(half + 64), S(c->h / 2 + 64) };
    return r;
}

static int spin_moving(motion_ms_t now) {
    return g_spin_on && !g_reduced && now - g_spin_start < TOK_MOTION_DURATION_SPIN_MAX;
}

static void motion_kick(void) {
    int need = g_spin_on && spin_moving(now_ms());
    for (int i = 0; i < NKNOB; i++) need = need || g_knob[i].running;
    if (need && !g_motion_timer && motion_allowed() && SetTimer(g_wnd, TIMER_MOTION, TOK_MOTION_DURATION_TICK, NULL))
        g_motion_timer = 1;
}

/* hidden, minimised or reduced motion: everything at its end, no timer, the
 * spinner off */
static void motion_stop_all(void) {
    for (int i = 0; i < NKNOB; i++) {
        if (g_knob[i].running) {
            ctl_t *c = ctl(ID_T_AUTO + i);
            motion_finish(&g_knob[i]);
            if (c->hwnd) InvalidateRect(c->hwnd, NULL, FALSE);
        }
    }
    if (g_motion_timer) KillTimer(g_wnd, TIMER_MOTION);
    g_motion_timer = 0;
    g_spin_on = 0;   /* still arc; spinner_update (ui_show, restore, status, page) starts it again */
}

static void motion_tick(void) {
    motion_ms_t now = now_ms();
    int any = 0;
    if (!motion_allowed()) {
        motion_stop_all();
        return;
    }
    for (int i = 0; i < NKNOB; i++) {
        ctl_t *c = ctl(ID_T_AUTO + i);
        RECT cr, t;
        if (!g_knob[i].running) continue;
        GetClientRect(c->hwnd, &cr);
        t = knob_track(cr);
        InflateRect(&t, S(4), S(4));
        InvalidateRect(c->hwnd, &t, FALSE);    /* the last frame too: it snaps to the end */
        if (motion_settle(&g_knob[i], now)) any = 1;
    }
    if (g_spin_on) {
        HWND ring = ctl(ID_POWER)->hwnd;
        RECT sr = spin_rect();
        if (spin_moving(now)) {
            long long fr = motion_frame(g_spin_start, now, TOK_MOTION_FPS_SPIN_CAP);
            if (fr != g_spin_frame) {
                g_spin_frame = fr;
                InvalidateRect(ring, &sr, FALSE);
            }
            any = 1;
        } else if (!g_spin_still) {
            g_spin_still = 1;                  /* spin-max reached: the still arc, once */
            InvalidateRect(ring, &sr, FALSE);
        }
    }
    if (!any) {
        KillTimer(g_wnd, TIMER_MOTION);
        g_motion_timer = 0;
    }
}

static void spinner_update(void);

/* SPI_GETCLIENTAREAANIMATION (Windows: "Show animations in Windows"); in
 * --ui-preview --shot only --reduced-motion counts (default: motion on, the
 * spinner at a fixed angle) */
static void reduced_refresh(void) {
    BOOL anim = TRUE;
    int was = g_reduced;
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0)) anim = TRUE;
    if (g_preview_shot) anim = TRUE;   /* a shot depends only on the preview flags, never on the host */
    g_reduced = g_force_reduced == 1 || (g_force_reduced != 2 && !anim);
    if (g_reduced && !was && g_wnd) {
        int spun = g_spin_on;
        motion_stop_all();
        if (spun) InvalidateRect(ctl(ID_POWER)->hwnd, NULL, FALSE);   /* the still arc */
    } else if (!g_reduced && was) {
        spinner_update();              /* the ring may be up: it turns again */
        motion_kick();
    }
}

/* The switch's shown state (1 on, 0 off, -1 not known): its knob slides there
 * when the switch is on screen and motion is allowed, otherwise it is there
 * at once. */
static void knob_set(int id, int state, int shown) {
    int i = knob_index(id);
    double to = state < 0 ? 0.5 : state ? 1.0 : 0.0;
    motion_ms_t now = now_ms();
    if (i < 0) return;
    if (!g_knob_known[i]) {
        motion_set(&g_knob[i], to);
        g_knob_known[i] = 1;
        return;
    }
    if (g_knob[i].to == to) return;    /* there, or on its way */
    motion_start(&g_knob[i], now, TOK_MOTION_DURATION_SWITCH, MOTION_OUT, motion_value(&g_knob[i], now), to,
                 !shown || !motion_allowed());
    if (g_knob[i].running) motion_kick();
}

/* ---------- the page's static layer ----------
 * The page (everything the parent window paints: texts, cards, rows) is
 * painted once into g_cache and blitted from there; the controls are child
 * windows (WS_CLIPCHILDREN) and an animation frame repaints only its own
 * rectangle of its own control, so the page is not painted again for it. The
 * cache is dropped on anything that changes the page: a view change
 * (apply_view), the counters line, the page, the layout (scale, DPI, target
 * rows), the theme, the size, the site box's focus border. --no-cache paints
 * directly every time (to compare). */
static HBITMAP g_cache;
static int g_cache_w, g_cache_h, g_cache_ok;
/* the state the layer was painted from: paint() reads the live g_ui, which
 * the controller may change between two WM_STATUS; a layer painted from
 * another state than the current one is painted again (page_blit) */
static ui_state_t g_cache_st;
static int g_cache_page;

static void cache_state(ui_state_t *st) {
    memset(st, 0, sizeof(*st));
    snapshot(st);
    st->started_tick = 0;              /* shown nowhere */
    st->cmd_done = 0;
    if (g_page != PG_DETAILS)          /* the counters line is on Ayrıntılar only */
        st->st_packets = st->st_https = st->st_http = st->st_excluded = st->st_dns = 0;
}

static void cache_drop(void) {
    g_cache_ok = 0;
}

/* the page changed in r (NULL: everywhere) */
static void page_invalidate(const RECT *r) {
    cache_drop();
    if (g_wnd) InvalidateRect(g_wnd, r, FALSE);
}

static void cache_free(void) {
    if (g_cache) DeleteObject(g_cache);
    g_cache = NULL;
    g_cache_ok = 0;
}

/* Texts, visibility and positions that depend on the state. Does nothing
 * while the window is not visible (unless hidden_ok) or when the view is the
 * same as the last one applied. */
static void apply_view(int hidden_ok) {
    view_t cur;
    ui_state_t st;
    wchar_t buf[200], cur_txt[200];
    int others, bk, act, vis;
    HWND focus;

    if (!g_wnd || (!hidden_ok && !view_visible())) return;
    vis = view_visible();
    view_make(&cur);
    if (g_shown_valid && !memcmp(&cur, &g_shown, VIEW_CORE)) {
        if (!memcmp(cur.cnt, g_shown.cnt, sizeof(cur.cnt))) return;   /* nothing new */
        memcpy(g_shown.cnt, cur.cnt, sizeof(cur.cnt));
        if (g_page == PG_DETAILS) {   /* only the counters line (and its screen-reader text) */
            RECT sr = rc(24, 496, 352, 18);
            snapshot(&st);
            a11y_update(&st);
            page_invalidate(&sr);
        }
        return;
    }
    CNT(g_cnt_ctl);
    g_shown = cur;
    g_shown_valid = 1;
    focus = GetFocus();
    snapshot(&st);
    if (st.ntargets != g_layout_n) { g_layout_n = st.ntargets; layout(); }
    bk = banner_kind(&st, &others);
    act = action_for(&st);

    for (int i = 0; i < NCTL; i++) {
        ctl_t *c = &g_ctl[i];
        int show = c->page == PG_ALL || c->page == g_page, enable = 1;
        WPARAM check = BST_UNCHECKED;   /* switches and tabs: their check state */
        buf[0] = 0;
        switch (c->id) {
        case ID_TAB0: case ID_TAB1: case ID_TAB2: {
            /* the selection is the radio button's check state, not a word in the name */
            static const wchar_t *names[] = { L"Durum", L"Ayrıntılar", L"Ayarlar" };
            int p = c->id - ID_TAB0;
            wcscpy(buf, names[p]);
            check = p == g_page ? BST_CHECKED : BST_UNCHECKED;
            break;
        }
        case ID_POWER:
            wcscpy(buf, st.kind == ST_PAUSED ? L"Devam et" : L"Duraklat");
            break;
        case ID_ACTION:
            wcscpy(buf, action_label(act));
            c->kind = act == A_RESUME ? K_PRIMARY : K_SECONDARY;
            show = show && act != A_NONE;
            break;
        case ID_BANNER:
            /* with an action: a button whose name says what it does; without
             * one: hidden, painted by the parent, read from g_a11y[A_BANNER] */
            enable = banner_enabled(&st, bk);
            show = show && bk != 0 && enable;
            banner_name(&st, bk, buf, 200);
            break;
        case ID_PAYLINE:
            if (g_payment_shown)
                _snwprintf(buf, 199, L"Ödeme koruması açık · %d+ banka ve ödeme sitesi hariç",
                           g_payment_domains);
            else
                wcscpy(buf, L"Ödeme koruması kapalı");
            break;
        /* names without the glyphs the buttons show (paint_label) */
        case ID_CHANGE:    wcscpy(buf, L"Yöntemi değiştir"); break;
        case ID_RESCAN:    wcscpy(buf, L"Yeniden tara"); break;
        case ID_TEST:      wcscpy(buf, L"Kontrol et"); break;
        /* switches: the name is the setting, on/off is the check state */
        case ID_T_AUTO:
            wcscpy(buf, toggle_title(c->id));
            check = cur.auto_shown ? BST_CHECKED : BST_UNCHECKED;
            knob_set(c->id, cur.auto_shown, show && vis);
            break;
        case ID_T_START:
            if (cur.autostart_shown < 0) {          /* not known yet: indeterminate, no click */
                wcscpy(buf, L"Windows açılışında başlat: denetleniyor…");
                check = BST_INDETERMINATE;
                enable = 0;
            } else {
                wcscpy(buf, toggle_title(c->id));
                check = cur.autostart_shown ? BST_CHECKED : BST_UNCHECKED;
            }
            knob_set(c->id, cur.autostart_shown, show && vis);
            break;
        case ID_T_PAY:
            wcscpy(buf, toggle_title(c->id));
            check = g_payment_shown ? BST_CHECKED : BST_UNCHECKED;
            knob_set(c->id, cur.pay_shown, show && vis);
            break;
        case ID_T_UPD:
            wcscpy(buf, toggle_title(c->id));
            check = cur.upd_shown ? BST_CHECKED : BST_UNCHECKED;
            knob_set(c->id, cur.upd_shown, show && vis);
            break;
        case ID_L_LOG:     wcscpy(buf, L"Günlüğü aç"); break;
        case ID_L_INI:     wcscpy(buf, L"Gelişmiş ayarlar"); break;
        case ID_L_AV:      wcscpy(buf, L"Antivirüs yardımı"); break;
        case ID_L_GH:      wcscpy(buf, L"GitHub sayfası"); break;
        case ID_REPORT:    wcscpy(buf, L"Tanı raporu: göster"); break;   /* drawn as "Göster" (paint_label) */
        case ID_UNINSTALL: wcscpy(buf, L"Kaldır ve temizle…"); break;
        case ID_EXIT:      wcscpy(buf, L"Çıkış"); break;
        }
        buf[199] = 0;
        GetWindowTextW(c->hwnd, cur_txt, 200);
        if (wcscmp(cur_txt, buf)) SetWindowTextW(c->hwnd, buf);   /* also tells screen readers */
        if (ctl_custom(c)) {
            /* the control raises the state-change event itself (EVENT_OBJECT_
             * STATECHANGE -> UIA ToggleState / IsSelected); a radio button also
             * takes WS_TABSTOP when checked and drops it when not */
            if ((WPARAM)SendMessageW(c->hwnd, BM_GETCHECK, 0, 0) != check)
                SendMessageW(c->hwnd, BM_SETCHECK, check, 0);
            if (c->kind == K_TAB) {
                LONG_PTR s = GetWindowLongPtrW(c->hwnd, GWL_STYLE);
                LONG_PTR want = check == BST_CHECKED ? (s | WS_TABSTOP) : (s & ~(LONG_PTR)WS_TABSTOP);
                if (want != s) SetWindowLongPtrW(c->hwnd, GWL_STYLE, want);
            }
        }
        if (!show && g_hot == c->id) g_hot = 0;
        if (!show && focus == c->hwnd) focus = NULL;
        if ((IsWindowEnabled(c->hwnd) != 0) != (enable != 0)) {
            /* a control that cannot do anything now is disabled: no click, no
             * Tab stop, no default action for a screen reader */
            if (!enable && focus == c->hwnd) focus = NULL;
            if (!enable && g_hot == c->id) g_hot = 0;
            EnableWindow(c->hwnd, enable);
        }
        ShowWindow(c->hwnd, show ? SW_SHOWNA : SW_HIDE);
    }
    ShowWindow(g_edit, g_page == PG_DETAILS ? SW_SHOWNA : SW_HIDE);
    a11y_update(&st);
    {
        /* said once when it appears or changes while the window is open */
        static wchar_t said_banner[200], said_site[160];
        static int known_banner, known_site;
        banner_text(&st, bk, buf, 200);
        announce_change(said_banner, 200, &known_banner, buf, vis);
        announce_change(said_site, 160, &known_site, st.site_result, vis && g_page == PG_DETAILS);
    }
    if (!focus && GetForegroundWindow() == g_wnd) SetFocus(ctl(ID_TAB0 + g_page)->hwnd);
    cache_drop();
    RedrawWindow(g_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

static void update_controls(void) {
    apply_view(0);
}

/* The busy ring is on screen (status page, window visible, a busy state):
 * its spinner runs from when it appeared - after spin-max it stands still as
 * a 3/4 arc; it starts again only when the ring disappears and comes back
 * (another state, page, hidden). Reduced motion: still at once (draw_ring). */
static void spinner_update(void) {
    ui_state_t st;
    int want;
    want = view_visible() && !g_preview_shot && g_page == PG_STATUS;
    if (want) {
        snapshot(&st);
        want = st.kind == ST_SCANNING || st.kind == ST_STARTING;
    }
    if (want && !g_spin_on) {
        g_spin_on = 1;
        g_spin_start = now_ms();
        g_spin_frame = -1;
        g_spin_still = 0;
        motion_kick();
    }
    if (!want) g_spin_on = 0;   /* the timer stops itself when nothing else moves */
}

static void show_page(int p) {
    g_page = p;
    update_controls();
    spinner_update();
}

/* ---------- painting: parent (static content) ---------- */
static void paint_header(HDC dc) {
    DrawIconEx(dc, S(24), S(16), g_logo, S(24), S(24), 0, NULL, DI_NORMAL);
    text(dc, f_title, P->text, rc(56, 14, 90, 28), L"TurkishDPI", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    fill_round(dc, rc(148, 12, 228, 32), 8, P->surface, -1, 0);
}

static void info_row(HDC dc, int y, const wchar_t *label, const wchar_t *value, COLORREF vcol, int vw) {
    text(dc, f_label, P->text3, rc(24, y, 92, 24), label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    text(dc, f_body, vcol, rc(116, y, vw, 24), value, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

static void draw_banner(HDC mem, RECT r, const ui_state_t *st, int hot);

static void paint_status(HDC dc, const ui_state_t *st) {
    const wchar_t *sub = kind_sub(st);
    int err = st->kind == ST_ERROR, others, bk = banner_kind(st, &others);
    wchar_t buf[160];

    if (bk && !banner_enabled(st, bk)) {
        /* A notice without an action is information, not a control: its
         * button is hidden (no Tab stop, no "button" for a screen reader, which
         * reads the text from g_a11y[A_BANNER]) and the same picture is drawn
         * here, through a bitmap of the button's size like draw_item does. */
        RECT br = ctl_rect(ctl(ID_BANNER)), lr = { 0, 0, br.right - br.left, br.bottom - br.top };
        HDC m = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, lr.right, lr.bottom);
        HBITMAP old = (HBITMAP)SelectObject(m, bmp);
        HBRUSH b = CreateSolidBrush(P->bg);
        FillRect(m, &lr, b);
        DeleteObject(b);
        SetBkMode(m, TRANSPARENT);
        draw_banner(m, lr, st, 0);
        BitBlt(dc, br.left, br.top, lr.right, lr.bottom, m, 0, 0, SRCCOPY);
        SelectObject(m, old);
        DeleteObject(bmp);
        DeleteDC(m);
    }

    text(dc, f_display, P->text, rc(24, 258, 352, 34), kind_headline(st),
         DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    /* errors carry an instruction: allow three lines and drop the card */
    text_balanced(dc, f_body, P->text2, rc(40, 294, 320, err ? 84 : 40), sub);

    if (st->kind == ST_ACTIVE || st->kind == ST_STANDBY || st->kind == ST_PARTIAL ||
        st->kind == ST_SCANNING || st->kind == ST_STARTING) {
        RECT card = rc(24, 344, 352, 80);
        fill_round(dc, card, 12, P->surface, (long)P->border, SF(1));
        text(dc, f_label, P->text3, rc(40, 360, 110, 24), L"Ağ", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        text(dc, f_body, P->text, rc(150, 360, 210, 24), st->network[0] ? st->network : L"—",
             DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (st->kind == ST_SCANNING || st->kind == ST_STARTING) {
            text(dc, f_label, P->text3, rc(40, 384, 110, 24), L"İlerleme",
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            if (st->scan_total > 0 && st->scan_pos > 0) {
                RECT track = rc(150, 393, 150, 6), fillr = track;
                int pos = st->scan_pos > st->scan_total ? st->scan_total : st->scan_pos;
                /* high contrast: an outlined track with a Highlight fill */
                if (g_hc) fill_round(dc, track, 3, P->bg, (long)P->border, SF(1));
                else fill_round(dc, track, 3, P->border, -1, 0);
                fillr.right = fillr.left + (track.right - track.left) * pos / st->scan_total;
                if (fillr.right - fillr.left >= S(6)) fill_round(dc, fillr, 3, g_hc ? P->toggle_on : P->busy, -1, 0);
                _snwprintf(buf, 31, L"%d / %d", pos, st->scan_total);
                buf[31] = 0;
                text(dc, f_body, P->text, rc(304, 384, 56, 24), buf, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            } else {
                text(dc, f_body, P->text2, rc(150, 384, 210, 24), L"Hazırlanıyor",
                     DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            }
        } else if (st->kind == ST_PARTIAL) {
            text(dc, f_label, P->text3, rc(40, 384, 110, 24), L"Açılan siteler",
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            _snwprintf(buf, 31, L"%d / %d", ok_count(st), req_count(st));
            buf[31] = 0;
            text(dc, f_body, P->text, rc(150, 384, 210, 24), buf, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        } else {
            text(dc, f_label, P->text3, rc(40, 384, 110, 24), L"Hız", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            if (st->avg_ms > 0) {
                _snwprintf(buf, 63, L"%d ms · %ls", st->avg_ms, speed_word(st->avg_ms));
                buf[63] = 0;
            } else {
                wcscpy(buf, L"—");
            }
            text(dc, f_body, P->text, rc(150, 384, 210, 24), buf, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
    }
}

static void paint_details(HDC dc, const ui_state_t *st) {
    wchar_t buf[200];
    int sy = details_site_y(st->ntargets);

    if (st->preset >= 0 && st->preset < PRESET_COUNT)
        info_row(dc, 62, L"Yöntem", PRESETS[st->preset].name, P->text, 164);
    else
        info_row(dc, 62, L"Yöntem", L"—", P->text2, 164);
    if (st->preset >= 0 && st->reason[0]) {
        _snwprintf(buf, 199, L"%ls · %ls", g_auto ? L"Otomatik" : L"Elle", st->reason);
        buf[199] = 0;
        info_row(dc, 86, L"Mod", buf, P->text, 260);
    } else {
        info_row(dc, 86, L"Mod", g_auto ? L"Otomatik" : L"Elle seçildi", P->text, 260);
    }
    if (st->preset >= 0 && st->dns >= 0 && st->dns < DNS_SERVER_COUNT) {
        wchar_t ip[32];
        MultiByteToWideChar(CP_ACP, 0, DNS_SERVERS[st->dns].v4, -1, ip, 32);
        ip[31] = 0;
        if (st->dns_ms > 0)
            _snwprintf(buf, 199, L"%ls%ls · %d ms", st->hybrid ? L"Hibrit · " : L"", ip, st->dns_ms);
        else
            _snwprintf(buf, 199, L"%ls%ls", st->hybrid ? L"Hibrit · " : L"", ip);
        buf[199] = 0;
        info_row(dc, 110, L"DNS", buf, P->text, 260);
    } else {
        info_row(dc, 110, L"DNS", L"—", P->text2, 260);
    }
    if (st->avg_ms > 0) {
        _snwprintf(buf, 199, L"%d ms (TCP+TLS ortalaması)", st->avg_ms);
        buf[199] = 0;
        info_row(dc, 134, L"Bağlantı", buf, P->text, 260);
    } else {
        info_row(dc, 134, L"Bağlantı", L"—", P->text2, 260);
    }
    _snwprintf(buf, 199, L"%d / %d yöntem bu ağda denendi", st->learned, PRESET_COUNT);
    buf[199] = 0;
    info_row(dc, 158, L"Öğrenilen", buf, P->text, 260);

    hline(dc, 24, 186, 352);
    text(dc, f_label, P->text3, rc(24, 192, 200, 24), L"Test siteleri", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    for (int i = 0; i < st->ntargets && i < PROBE_MAX_HOSTS; i++) {
        int y = 220 + i * 20;
        int ok = st->target_ok[i];
        COLORREF gc = ok < 0 ? P->text3 : ok ? P->ok : P->error;
        glyph(dc, ok < 0 ? GL_DASH : ok ? GL_CHECK : GL_CROSS, SF(31), SF(y + 10.0f), SF(10), SF(1.5f), gc);
        text(dc, f_body, P->text, rc(44, y, 240, 20), st->target[i],
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (ok < 0) wcscpy(buf, L"—");
        else if (ok) { _snwprintf(buf, 31, L"%d ms", st->target_ms[i]); buf[31] = 0; }
        else wcscpy(buf, L"engelli");
        text(dc, f_body, ok == 0 ? P->error : P->text2, rc(288, y, 88, 20), buf,
             DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    if (!st->ntargets)
        text(dc, f_body, P->text2, rc(24, 220, 352, 20), L"Test sitesi yok", DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    hline(dc, 24, sy - 6, 352);
    text(dc, f_label, P->text3, rc(24, sy, 352, 20), L"Site kontrolü", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    fill_round(dc, rc(24, sy + 24, 256, 32), 8, P->sunken,
               (long)(GetFocus() == g_edit ? P->focus : P->control), SF(1));
    text(dc, f_caption, P->text2, rc(24, sy + 62, 352, 34),
         st->site_result[0] ? st->site_result : site_hint(st),
         DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_EDITCONTROL);
    if (st->st_packets) {
        _snwprintf(buf, 199, L"%lu paket · %lu HTTPS · %lu HTTP · %lu DNS · %lu ödeme atlandı",
                   st->st_packets, st->st_https, st->st_http, st->st_dns, st->st_excluded);
        buf[199] = 0;
        text(dc, f_caption, P->text3, rc(24, 496, 352, 18), buf, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
}

static void paint_settings(HDC dc, const ui_state_t *st) {
    wchar_t upd[160];
    update_line(st, upd, 160);
    hline(dc, 24, 290, 352);
    hline(dc, 24, 360, 352);
    /* the diagnostic report row: its button (ID_REPORT) is on the right */
    text(dc, f_label, P->text, rc(24, 362, 256, 32), L"Tanı raporu", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    hline(dc, 24, 397, 352);
    text(dc, f_caption, P->text3, rc(24, 399, 352, 18),
         L"TurkishDPI " TURKISHDPI_VERSION_W L" · Apache-2.0 · Shroudly çekirdeğinden",
         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    text(dc, f_caption, P->text3, rc(24, 417, 352, 18), upd, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    hline(dc, 24, 436, 352);
    text(dc, f_caption, P->text2, rc(24, 438, 352, 32),
         L"Kaldırma: TurkishDPI durdurulur; başlangıç görevi, ayarlar, öğrenilen bilgiler, günlük ve "
         L"sürücü bu bilgisayardan silinir.", DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS);
}

static void paint(HDC dc, RECT client) {
    ui_state_t st;
    HBRUSH bg = CreateSolidBrush(P->bg);
    snapshot(&st);
    FillRect(dc, &client, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);
    paint_header(dc);
    if (g_page == PG_STATUS) paint_status(dc, &st);
    else if (g_page == PG_DETAILS) paint_details(dc, &st);
    else paint_settings(dc, &st);
}

/* Puts the page's area r on dc: from the static layer (painted first if it
 * was dropped or the size changed), or painted directly with --no-cache. */
static void page_blit(HDC dc, const RECT *r) {
    RECT cr;
    HDC mem;
    HBITMAP old;
    GetClientRect(g_wnd, &cr);
    if (cr.right <= 0 || cr.bottom <= 0) return;
    mem = CreateCompatibleDC(dc);
    if (!mem) return;
    if (g_no_cache) {
        HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        if (bmp) {
            old = (HBITMAP)SelectObject(mem, bmp);
            paint(mem, cr);
            BitBlt(dc, r->left, r->top, r->right - r->left, r->bottom - r->top, mem, r->left, r->top, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
        }
        DeleteDC(mem);
        return;
    }
    if (g_cache && (g_cache_w != cr.right || g_cache_h != cr.bottom)) cache_free();
    if (!g_cache) {
        g_cache = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        g_cache_w = cr.right;
        g_cache_h = cr.bottom;
        g_cache_ok = 0;
    }
    if (!g_cache) {                    /* out of GDI memory: paint without the layer */
        DeleteDC(mem);
        paint(dc, cr);
        return;
    }
    old = (HBITMAP)SelectObject(mem, g_cache);
    {
        ui_state_t st;
        cache_state(&st);
        if (g_cache_ok && (g_cache_page != g_page || memcmp(&st, &g_cache_st, sizeof(st)))) {
            g_cache_ok = 0;            /* painted from another state */
            if (r->left > 0 || r->top > 0 || r->right < cr.right || r->bottom < cr.bottom)
                InvalidateRect(g_wnd, NULL, FALSE);   /* the rest of the window shows that state too */
        }
        if (!g_cache_ok) {
            g_cache_st = st;           /* recorded first: a change during paint() only paints again */
            g_cache_page = g_page;
            paint(mem, cr);
            g_cache_ok = 1;
        }
    }
    BitBlt(dc, r->left, r->top, r->right - r->left, r->bottom - r->top, mem, r->left, r->top, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
}

/* ---------- painting: owner-drawn buttons ---------- */
static const wchar_t *toggle_title(int id) {
    return id == ID_T_AUTO ? L"Otomatik yöntem seçimi"
         : id == ID_T_START ? L"Windows açılışında başlat"
         : id == ID_T_UPD ? L"Otomatik güncelle" : L"Ödeme koruması";
}

static const wchar_t *toggle_desc(int id) {
    return id == ID_T_AUTO ? L"En iyi yöntemi kendisi bulur (önerilen)."
         : id == ID_T_START ? L"Oturum açınca tepside sessizce başlar."
         : id == ID_T_UPD ? L"Yeni sürümü kendisi indirir, uygun anda kurar."
         : L"Banka ve ödeme sitelerinin trafiğine hiç dokunulmaz.";
}

/* 1 on, 0 off, -1 not known yet (only "Windows açılışında başlat" right after start) */
static int toggle_state(int id) {
    return id == ID_T_AUTO ? ui_auto() : id == ID_T_START ? ui_autostart()
         : id == ID_T_UPD ? ui_autoupd() : g_payment_shown != 0;
}

/* The notice banner, drawn into r (local coordinates of a bitmap of the
 * banner's size): by the banner button when it has an action, by the parent
 * when it has none (see apply_view), so both look the same. */
static void draw_banner(HDC mem, RECT r, const ui_state_t *st, int hot) {
    int others, bk = banner_kind(st, &others);
    wchar_t label[200];
    RECT tr = r;
    COLORREF col = bk == 1 ? P->busy : P->warn, tint = bk == 1 ? P->tint_busy : P->tint_warn;
    banner_text(st, bk, label, 200);
    if (g_hc) fill_round(mem, r, 8, hot ? P->hover : P->bg, (long)P->border, SF(1));
    else fill_round(mem, r, 8, hot ? mix(tint, col, 8) : tint, (long)mix(P->bg, col, 40), SF(1));
    glyph(mem, bk == 1 ? GL_UP : GL_BANG, SF(20), r.bottom / 2.0f, SF(14), SF(1.5f), on_fill(hot, col));
    tr.left = S(36);
    int noact = bk != 1 && !banner_enabled(st, bk);   /* rival, or a proxy notice without repair */
    tr.right -= S(noact ? (others ? 40 : 12) : (others ? 96 : 64));
    text(mem, f_caption, on_fill(hot, P->text), tr, label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (!noact || others) {
        wchar_t act[24];
        RECT ar = r;
        ar.right -= S(12);
        if (noact) _snwprintf(act, 23, L"+%d", others);
        else if (others) _snwprintf(act, 23, L"+%d  %ls", others, bk == 1 ? update_action(st) : L"Onar →");
        else _snwprintf(act, 23, L"%ls", bk == 1 ? update_action(st) : L"Onar →");
        act[23] = 0;
        text(mem, f_label, on_fill(hot, noact ? P->text2 : P->link), ar, act, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
}

/* What a button shows when that differs from its accessible name (the
 * window text): glyphs a screen reader would read out literally. */
static void paint_label(int id, wchar_t *label, int n) {
    if (id == ID_CHANGE) _snwprintf(label, n - 1, L"%ls", L"Değiştir ▾");
    else if (id == ID_REPORT) _snwprintf(label, n - 1, L"%ls", L"Göster");
    else if (id == ID_RESCAN) _snwprintf(label, n - 1, L"%ls", L"⟳  Yeniden tara");
    else return;
    label[n - 1] = 0;
}

static void draw_ring(HDC dc, RECT r, const ui_state_t *st, int hot, int focus, int pressed) {
    COLORREF col = state_color(st->kind);
    float cx = (r.left + r.right) / 2.0f, cy = (r.top + r.bottom) / 2.0f;
    float k = pressed ? 0.96f : 1.0f;              /* press feedback */
    float rad = SF(60) * k, halo = SF(72) * k;
    GpGraphics *g = gp(dc);
    GpBrush *b;
    GpPen *pen;
    int spin = st->kind == ST_SCANNING || st->kind == ST_STARTING;
    int gl;

    if (!g_hc) {                                   /* no translucent tint in high contrast */
        GdipCreateSolidFill(AR(col, 26), &b);
        GdipFillEllipse(g, b, cx - halo, cy - halo, halo * 2, halo * 2);
        GdipDeleteBrush(b);
    }
    GdipCreateSolidFill(AR(hot ? P->hover : P->surface, 255), &b);
    GdipFillEllipse(g, b, cx - rad, cy - rad, rad * 2, rad * 2);
    GdipDeleteBrush(b);
    GdipCreatePen1(AR(on_fill(hot, col), 255), SF(4), 2, &pen);
    GdipSetPenStartCap(pen, 2);
    GdipSetPenEndCap(pen, 2);
    if (spin) {
        /* indeterminate: two arcs turning once per spin-turn on a track in
         * border.control (decision 16.8; none in high contrast, where it would
         * have the arcs' colour); still as one 3/4 arc after spin-max or with
         * reduced motion. --shot: a fixed angle (reproducible pictures). */
        float d = (rad - SF(2)) * 2, ang;
        int moving;
        if (g_preview_shot) {
            moving = !g_reduced;
            ang = 40.0f;
        } else {
            motion_ms_t now = now_ms();
            moving = spin_moving(now);
            ang = (float)(360.0 * motion_cycle(g_spin_start, now, TOK_MOTION_DURATION_SPIN_TURN));
        }
        if (!g_hc) {
            GpPen *track;
            GdipCreatePen1(AR(P->control, 255), SF(4), 2, &track);
            GdipDrawEllipse(g, track, cx - rad + SF(2), cy - rad + SF(2), d, d);
            GdipDeletePen(track);
        }
        if (moving) {
            GdipDrawArc(g, pen, cx - rad + SF(2), cy - rad + SF(2), d, d, ang, 100);
            GdipDrawArc(g, pen, cx - rad + SF(2), cy - rad + SF(2), d, d, ang + 180, 100);
        } else {
            GdipDrawArc(g, pen, cx - rad + SF(2), cy - rad + SF(2), d, d, 315, 270);   /* the gap at the top */
        }
    } else {
        GdipDrawEllipse(g, pen, cx - rad + SF(2), cy - rad + SF(2), (rad - SF(2)) * 2, (rad - SF(2)) * 2);
    }
    GdipDeletePen(pen);
    if (focus) {
        GdipCreatePen1(AR(P->focus, 255), SF(2), 2, &pen);
        GdipDrawEllipse(g, pen, cx - rad - SF(6), cy - rad - SF(6), (rad + SF(6)) * 2, (rad + SF(6)) * 2);
        GdipDeletePen(pen);
    }
    GdipDeleteGraphics(g);

    /* hover shows what a click does; otherwise the state glyph */
    gl = hot ? (st->kind == ST_PAUSED ? GL_PLAY : GL_PAUSE) : state_glyph(st->kind);
    if (gl >= 0) {
        /* 5 px on this 120 px ring with its 4 px stroke (2.1); size.glyph.icon-stroke
         * (4) belongs to the new 96 px glyph with a 3 px ring (U3b, decision 16.8) */
        glyph(dc, gl, cx, cy, SF(40) * k, SF(5), hot ? on_fill(1, P->text) : col);
    } else if (st->scan_total > 0 && st->scan_pos > 0) {
        wchar_t buf[16];
        RECT tr = { (LONG)(cx - SF(50)), (LONG)(cy - SF(14)), (LONG)(cx + SF(50)), (LONG)(cy + SF(14)) };
        _snwprintf(buf, 15, L"%d/%d", st->scan_pos, st->scan_total);
        buf[15] = 0;
        text(dc, f_title, P->text, tr, buf, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}

static void draw_item(const DRAWITEMSTRUCT *d) {
    ctl_t *c = ctl((int)d->CtlID);
    RECT r = { 0, 0, d->rcItem.right - d->rcItem.left, d->rcItem.bottom - d->rcItem.top }, v;
    HDC mem;
    HBITMAP bmp, old;
    HBRUSH under;
    wchar_t label[200];
    int hot, pressed, focus;
    COLORREF under_col;

    if (!c) return;
    CNT(g_cnt_item);
    if (g_lr_on) {
        g_lr_ctl = c->id;
        g_lr_org.x = g_lr_org.y = 0;
        MapWindowPoints(d->hwndItem, g_wnd, &g_lr_org, 1);
    }
    hot = g_hot == c->id && IsWindowEnabled(d->hwndItem);
    pressed = (d->itemState & ODS_SELECTED) != 0 || c->id == g_preview_press;
    focus = ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) ||
            c->id == g_preview_focus;
    GetWindowTextW(d->hwndItem, label, 200);
    paint_label(c->id, label, 200);

    mem = CreateCompatibleDC(d->hDC);
    bmp = CreateCompatibleBitmap(d->hDC, r.right, r.bottom);
    old = SelectObject(mem, bmp);
    under_col = c->kind == K_TAB ? P->surface : P->bg;
    under = CreateSolidBrush(under_col);
    FillRect(mem, &r, under);
    DeleteObject(under);
    SetBkMode(mem, TRANSPARENT);

    /* v = visible shape. Tabs and small buttons get a taller hit area than
     * they look (control rect >= 32 px); pressed buttons shrink to 96 %. */
    v = r;
    if (c->kind == K_TAB) InflateRect(&v, 0, -S(2));
    if (c->kind == K_SMALL) InflateRect(&v, 0, -S(4));
    if (pressed && c->kind != K_TOGGLE && c->kind != K_LINK && c->kind != K_PAYLINE &&
        c->kind != K_BANNER && c->kind != K_RING)
        InflateRect(&v, -(int)((v.right - v.left) * 0.02f + 0.5f), -(int)((v.bottom - v.top) * 0.02f + 0.5f));

    switch (c->kind) {
    case K_TAB: {
        static const wchar_t *names[] = { L"Durum", L"Ayrıntılar", L"Ayarlar" };
        int sel = c->id - ID_TAB0 == g_page;
        if (g_hc) {
            /* selected: Highlight fill; hovered: Highlight outline */
            if (sel) fill_round(mem, v, 6, P->hover, -1, 0);
            else if (hot) fill_round(mem, v, 6, P->bg, (long)P->hover, SF(1));
        } else if (sel || hot) {
            fill_round(mem, v, 6, sel ? P->hover : mix(P->surface, P->hover, 50), -1, 0);
        }
        text(mem, sel ? f_label : f_body, sel ? on_fill(1, P->text) : P->text2, v, names[c->id - ID_TAB0],
             DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (focus) focus_ring_on(mem, v, 6, sel);
        break;
    }
    case K_RING: {
        ui_state_t st;
        snapshot(&st);
        draw_ring(mem, r, &st, hot, focus, pressed);
        break;
    }
    case K_PRIMARY:
        /* high contrast: a ButtonFace button with a ButtonText border */
        fill_round(mem, v, 8, hot ? P->accent_hover : P->accent, g_hc ? (long)P->on_accent : -1, g_hc ? SF(1) : 0);
        text(mem, f_button, on_fill(hot, P->on_accent), v, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (focus) focus_ring_on(mem, v, 8, hot);
        break;
    case K_SECONDARY:
    case K_SMALL:
    case K_DANGER:
        fill_round(mem, v, c->kind == K_SMALL ? 6.0f : 8.0f, hot ? P->hover : P->surface, (long)P->control, SF(1));
        text(mem, c->kind == K_SMALL ? f_caption : f_body, on_fill(hot, c->kind == K_DANGER ? P->error : P->text),
             v, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (focus) focus_ring_on(mem, v, c->kind == K_SMALL ? 6.0f : 8.0f, hot);
        break;
    case K_LINK: {
        RECT tr = r;
        SIZE sz;
        tr.left += S(4);
        text(mem, f_body, P->link, tr, label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(mem, f_body);
        GetTextExtentPoint32W(mem, label, (int)wcslen(label), &sz);
        if (hot) {
            RECT ul = { tr.left, (r.bottom + sz.cy) / 2, tr.left + sz.cx, (r.bottom + sz.cy) / 2 + S(1) };
            HBRUSH b = CreateSolidBrush(P->link);
            FillRect(mem, &ul, b);
            DeleteObject(b);
        }
        if (focus) focus_ring(mem, r, 6);
        break;
    }
    case K_TOGGLE: {
        int state = toggle_state(c->id);   /* 1 on, 0 off, -1 not known yet */
        int ki = knob_index(c->id);
        /* the knob's position 0 (off) .. 1 (on): the motion slot (knob_set,
         * set by apply_view) - the colours follow it, so a sliding knob takes
         * the track's colour along (a fade: lerp, no alpha) */
        double kp = ki >= 0 && g_knob_known[ki] ? motion_value(&g_knob[ki], now_ms()) : state < 0 ? 0.5 : state;
        RECT tr = { S(0), S(8), r.right - S(56), S(30) };
        RECT dr = { S(0), S(30), r.right - S(56), r.bottom - S(4) };
        RECT track = knob_track(r);
        float kx, ky = (track.top + track.bottom) / 2.0f, kr = SF(8);
        COLORREF kc;
        GpGraphics *g;
        GpBrush *b;
        if (hot) fill_round(mem, r, 8, P->hover, -1, 0);
        tr.left = dr.left = S(8);
        text(mem, f_body, on_fill(hot, P->text), tr, toggle_title(c->id), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        text(mem, f_caption, on_fill(hot, P->text2), dr, state < 0 ? L"Durumu denetleniyor…" : toggle_desc(c->id),
             DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);
        if (kp < 0) kp = 0;
        if (kp > 1) kp = 1;
        if (state < 0) {        /* unknown: an empty track, the knob in the middle, both dimmed */
            fill_round(mem, track, 12, P->bg, (long)P->disabled, SF(1.5f));
            kc = P->disabled;
        } else if (kp >= 1.0) {
            fill_round(mem, track, 12, P->toggle_on, g_hc && hot ? (long)P->on_hover : -1, g_hc && hot ? SF(1.5f) : 0);
            kc = P->knob_on;
        } else if (kp <= 0.0) {
            fill_round(mem, track, 12, P->bg, (long)P->control, SF(1.5f));
            kc = P->knob_off;
        } else {                /* moving */
            fill_round(mem, track, 12, (COLORREF)motion_lerp_rgb(P->bg, P->toggle_on, kp),
                       (long)motion_lerp_rgb(P->control, P->toggle_on, kp), SF(1.5f));
            kc = (COLORREF)motion_lerp_rgb(P->knob_off, P->knob_on, kp);
        }
        kx = track.left + SF(12) + (float)kp * ((track.right - track.left) - SF(24));
        g = gp(mem);
        GdipCreateSolidFill(AR(kc, 255), &b);
        GdipFillEllipse(g, b, kx - kr, ky - kr, kr * 2, kr * 2);
        GdipDeleteBrush(b);
        GdipDeleteGraphics(g);
        if (focus) focus_ring_on(mem, r, 8, hot);
        break;
    }
    case K_BANNER: {
        ui_state_t st;
        snapshot(&st);
        draw_banner(mem, r, &st, hot);
        if (focus) focus_ring_on(mem, r, 8, hot);
        break;
    }
    case K_PAYLINE: {
        RECT tr = r;
        COLORREF col = g_payment_shown ? P->ok : P->warn;
        glyph(mem, g_payment_shown ? GL_CHECK : GL_BANG, SF(8), r.bottom / 2.0f, SF(10), SF(1.5f), col);
        tr.left = S(20);
        text(mem, f_caption, g_payment_shown ? (hot ? P->text : P->text2) : P->warn, tr, label,
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (focus) focus_ring(mem, r, 6);
        break;
    }
    }

    BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, r.right, r.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    g_lr_ctl = 0;
    g_lr_org.x = g_lr_org.y = 0;
}

/* ---------- tray ---------- */
/* What the shell shows now (icon and tooltip of our last successful NIM_ADD /
 * NIM_MODIFY); tray_update() sends nothing when it would be the same. */
static int g_tray_known;
static HICON g_tray_sent_icon;
static wchar_t g_tray_sent_tip[128];

static void tray_update(void) {
    ui_state_t st;
    HICON icon;
    wchar_t tip[128];
    snapshot(&st);
    icon = g_tray_icons[tray_icon_index(st.kind)];
    if (st.network[0] && st.kind != ST_OFFLINE)
        _snwprintf(tip, 127, L"TurkishDPI · %ls · %ls", kind_headline(&st), st.network);
    else
        _snwprintf(tip, 127, L"TurkishDPI · %ls", kind_headline(&st));
    tip[127] = 0;
    if (g_tray_known && icon == g_tray_sent_icon && !wcscmp(tip, g_tray_sent_tip)) return;
    g_nid.uFlags = NIF_TIP | NIF_ICON | NIF_MESSAGE | NIF_SHOWTIP;   /* version 4 hides the tip without NIF_SHOWTIP */
    g_nid.hIcon = icon;
    wcscpy(g_nid.szTip, tip);
    CNT(g_cnt_tray);
    if (!g_ui_preview && !Shell_NotifyIconW(NIM_MODIFY, &g_nid)) {
        g_tray_known = 0;   /* the shell may not have the icon: try again next time */
        return;
    }
    g_tray_known = 1;
    g_tray_sent_icon = icon;
    wcscpy(g_tray_sent_tip, tip);
}

/* The facts tray_decide() (traypolicy.h) needs about a WM_TRAY callback. */
static int g_tray_menu_open;          /* our tray menu is showing */
static DWORD g_tray_key_menu_at;      /* when the last keyboard menu opened ... */
static int g_tray_key_menu_valid;     /* ... if any */

/* Is the keyboard in the shell's notification area? The foreground window
 * must belong to the shell's own process (the process of the shell window
 * and of the taskbar) and have a taskbar / overflow class. */
static int shell_has_keyboard(void) {
    HWND fg = GetForegroundWindow(), shell = GetShellWindow(), bar = FindWindowW(L"Shell_TrayWnd", NULL);
    DWORD pf = 0, ps = 0, pb = 0;
    wchar_t cls[64];
    if (!fg || !shell || !bar) return 0;
    GetWindowThreadProcessId(fg, &pf);
    GetWindowThreadProcessId(shell, &ps);
    GetWindowThreadProcessId(bar, &pb);
    if (!pf || pf != ps || pf != pb) return 0;
    if (!GetClassNameW(fg, cls, 64)) return 0;
    return tray_shell_class(cls);
}

static int g_tray_v4;                 /* the shell took NIM_SETVERSION 4 for our icon */

/* Fills in the facts; returns 0 (and gathers nothing costly) for an event
 * that cannot lead to an action. */
static int tray_facts(WPARAM wp, LPARAM lp, tray_input_t *in) {
    typedef HRESULT (WINAPI *rect_fn)(const NOTIFYICONIDENTIFIER *, RECT *);
    rect_fn f;
    NOTIFYICONIDENTIFIER id;
    RECT r;
    POINT pt;
    ZeroMemory(in, sizeof(*in));
    tray_decode(g_tray_v4, (unsigned long long)wp, (unsigned long long)lp, in);
    if (!tray_event_relevant(in->event) || in->icon_id != 1u) return 0;
    f = (rect_fn)(void *)GetProcAddress(GetModuleHandleW(L"shell32.dll"), "Shell_NotifyIconGetRect");
    ZeroMemory(&id, sizeof(id));
    id.cbSize = sizeof(id);
    id.hWnd = g_wnd;
    id.uID = 1;
    if (f && SUCCEEDED(f(&id, &r))) {
        in->have_rect = 1;
        in->rl = r.left; in->rt = r.top; in->rr = r.right; in->rb = r.bottom;
    }
    if (GetCursorPos(&pt)) { in->have_cursor = 1; in->cx = pt.x; in->cy = pt.y; }
    /* only the keyboard events need the foreground's class and process */
    if (in->event == TRAY_EV_KEYSELECT || in->event == TRAY_EV_CONTEXTMENU)
        in->shell_has_keyboard = shell_has_keyboard();
    in->menu_open = g_tray_menu_open;
    in->now_ms = GetTickCount();
    in->last_key_ms = g_tray_key_menu_at;
    in->last_key_valid = g_tray_key_menu_valid;
    return 1;
}

/* NIM_ADD fails while Explorer is still starting (logon task) or busy; the
 * TaskbarCreated broadcast may already be over by then, so retry on a timer
 * (TIMER_TRAY, every 2 s for up to 2 minutes) instead of staying iconless. */
#define TIMER_TRAY 2
static int g_tray_tries;

static void tray_add(void) {
    g_tray_known = 0;
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_wnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = g_tray_icons[2];
    wcscpy(g_nid.szTip, L"TurkishDPI");
    if (!Shell_NotifyIconW(NIM_ADD, &g_nid)) {
        /* already there (e.g. a second TaskbarCreated): update it instead */
        if (!Shell_NotifyIconW(NIM_MODIFY, &g_nid)) {
            if (g_tray_tries++ < 60) SetTimer(g_wnd, TIMER_TRAY, 2000, NULL);
            else KillTimer(g_wnd, TIMER_TRAY);
            return;
        }
    }
    KillTimer(g_wnd, TIMER_TRAY);
    g_tray_tries = 0;
    /* version 4 (Vista and later): the event in LOWORD(lParam), the icon id in
     * HIWORD, the anchor point in wParam - so keyboard activation
     * (NIN_KEYSELECT, Shift+F10 / Menu key as WM_CONTEXTMENU) can be told
     * from the mouse and checked against our icon (tray_decide) */
    /* If the shell refuses it (every shell since Vista knows version 4; only
     * a replacement shell or a broken Explorer could), the callbacks keep the
     * version-3 layout and tray_decode() reads them that way: mouse clicks and
     * the menu work as before, keyboard activation has no anchor and is not
     * taken. Asked again whenever the icon is added (TaskbarCreated). */
    g_nid.uVersion = NOTIFYICON_VERSION_4;
    g_tray_v4 = Shell_NotifyIconW(NIM_SETVERSION, &g_nid) != FALSE;
}

/* ---------- menus ---------- */
/* --- begin pure helper (tests extract this block) --- */
/* uxtheme ordinal 135 is SetPreferredAppMode(enum) from Windows 10 1903
 * (build 18362) on. In 1809 the same ordinal is AllowDarkModeForApp(BOOL) and
 * on Windows 7/8/8.1 and earlier Windows 10 builds it is something else or
 * missing: never call it there. */
static int dark_menu_supported(unsigned long major, unsigned long build) {
    return major > 10 || (major == 10 && build >= 18362);
}
/* --- end pure helper --- */

/* The menus (tray, "Değiştir ▾") in the window's theme: dark menus in the
 * dark theme, the standard light ones in the light theme and in high
 * contrast. Undocumented but stable since Win10 1903: uxtheme #135
 * SetPreferredAppMode (2 ForceDark, 3 ForceLight), #136 FlushMenuThemes makes
 * a change apply to menus opened afterwards. Anywhere else the menus stay
 * the standard (light) ones. Called at start and on every theme change. */
static void menu_theme(void) {
    typedef int (WINAPI *set_mode_fn)(int);
    typedef void (WINAPI *flush_fn)(void);
    static int applied = -1;           /* the mode last set */
    unsigned long major = 0, build = 0;
    int mode = !g_hc && !g_light ? 2 : 3;
    HMODULE ux;
    if (mode == applied || !os_version(&major, &build) || !dark_menu_supported(major, build)) return;
    ux = load_system_dll(L"uxtheme.dll");
    if (ux) {
        set_mode_fn f = (set_mode_fn)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(135));
        flush_fn fl = (flush_fn)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(136));
        if (f) {
            f(mode);
            if (fl && applied >= 0) fl();
            applied = mode;
        }
    }
}

static void popup(HMENU m, int x, int y) {
    SetForegroundWindow(g_wnd);
    TrackPopupMenu(m, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON, x, y, 0, g_wnd, NULL);
    PostMessageW(g_wnd, WM_NULL, 0, 0);
    DestroyMenu(m);
}

static void profile_menu(void) {
    HMENU m = CreatePopupMenu();
    RECT r = ctl_rect(ctl(ID_CHANGE));
    POINT p = { r.left, r.bottom + S(4) };
    AppendMenuW(m, MF_STRING | (g_auto ? MF_CHECKED : 0), IDM_AUTO, L"Otomatik (önerilen)");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    for (int i = 0; i < PRESET_COUNT; i++)
        AppendMenuW(m, MF_STRING | ((!g_auto && g_preset == i) ? MF_CHECKED : 0),
                    IDM_PRESET + i, PRESETS[i].name);
    ClientToScreen(g_wnd, &p);
    popup(m, p.x, p.y);
}

/* Pause and resume are explicit commands chosen from what the user sees
 * (the state snapshot), never a toggle resolved later by the controller. */
static int g_menu_resume;   /* tray menu showed "Devam et" */

static void post_pause_or_resume(int resume) {
    ui_post(resume ? CMD_RESUME : CMD_PAUSE, 0);
}

/* Letter keys are inert in the tray menu. In a popup menu without mnemonics
 * a typed letter selects AND runs the first item starting with it ("ç" =
 * Çıkış, "d" = Duraklat), so a menu that a forged WM_TRAY put in front of
 * the user would turn typing meant for another program into a command. This
 * thread-local message filter (WH_MSGFILTER, only while TrackPopupMenu runs)
 * drops WM_CHAR / WM_SYSCHAR inside the menu loop; arrows, Enter, Esc and
 * the mouse work as usual. No item is selected when the menu opens, so a
 * stray Enter selects nothing. */
static HHOOK g_menu_hook;
static int g_pv_menu_nofilter;        /* --sim-menu: the control run without the filter (preview only) */
static int g_pv_menu_record, g_pv_menu_cmd;   /* --sim-menu: record the command instead of running it */
static LRESULT CALLBACK menu_letter_filter(int code, WPARAM wp, LPARAM lp) {
    if (code == MSGF_MENU && lp) {
        const MSG *m = (const MSG *)lp;
        if (m->message == WM_CHAR || m->message == WM_SYSCHAR) return 1;   /* handled: the menu never sees it */
    }
    return CallNextHookEx(g_menu_hook, code, wp, lp);
}

/* The tray menu at (x, y): the pointer, or for the keyboard the anchor on our
 * icon. g_tray_menu_open keeps a WM_TRAY that arrives meanwhile (the shell's
 * own second message, or a forged one) from opening another. */
static void tray_menu_at(long x, long y) {
    HMENU m = CreatePopupMenu();
    ui_state_t st;
    snapshot(&st);
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, kind_headline(&st));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | MF_DEFAULT, IDM_SHOW, L"TurkishDPI'ı aç");
    /* the item does what its label says (IDM_PAUSE in command()) */
    g_menu_resume = st.kind == ST_PAUSED;
    AppendMenuW(m, MF_STRING, IDM_PAUSE, g_menu_resume ? L"Devam et" : L"Duraklat");
    AppendMenuW(m, MF_STRING, IDM_RESCAN, L"Yeniden tara");
    AppendMenuW(m, MF_STRING, IDM_CHECK_UPDATE, L"Güncellemeleri denetle");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, IDM_EXIT, L"Çıkış");
    g_tray_menu_open = 1;
    g_menu_hook = SetWindowsHookExW(WH_MSGFILTER, menu_letter_filter, NULL, GetCurrentThreadId());
    if (g_ui_preview && g_pv_menu_nofilter && g_menu_hook) {   /* --sim-menu control run only */
        UnhookWindowsHookEx(g_menu_hook);
        g_menu_hook = (HHOOK)(INT_PTR)1;
    }
    if (g_menu_hook) {   /* without the filter the menu is not shown at all */
        SetForegroundWindow(g_wnd);
        TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, (int)x, (int)y, 0, g_wnd, NULL);
        PostMessageW(g_wnd, WM_NULL, 0, 0);
        if (g_menu_hook != (HHOOK)(INT_PTR)1) UnhookWindowsHookEx(g_menu_hook);
        g_menu_hook = NULL;
    }
    g_tray_menu_open = 0;
    DestroyMenu(m);
}

void ui_tray_menu(HWND owner) {
    POINT p;
    (void)owner;
    if (g_tray_menu_open || !GetCursorPos(&p)) return;
    tray_menu_at(p.x, p.y);
}

/* ---------- input ---------- */
static void do_site_test(void) {
    wchar_t buf[256];
    GetWindowTextW(g_edit, buf, 256);
    if (!buf[0]) return;
    if (g_ui_preview) { preview_action(L"Site testi"); return; }
    /* the site test has no pending item: its result line answers it, so the
     * ticket post_site_test returns is not needed */
    (void)post_site_test(buf);
}

static LRESULT CALLBACK edit_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_GETDLGCODE && lp) {
        /* an auto-repeated Enter comes here (and is dropped) instead of
         * becoming the dialog manager's IDOK */
        const MSG *m = (const MSG *)lp;
        if (m->message == WM_KEYDOWN && m->wParam == VK_RETURN && (m->lParam & 0x40000000))
            return CallWindowProcW(g_edit_proc, h, msg, wp, lp) | DLGC_WANTMESSAGE;
    }
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        if (!(lp & 0x40000000)) do_site_test();   /* not on auto-repeat */
        return 0;
    }
    if (msg == WM_CHAR && (wp == L'\r' || wp == L'\n')) return 0;
    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) page_invalidate(NULL);  /* focus border */
    return CallWindowProcW(g_edit_proc, h, msg, wp, lp);
}

/*
 * Switches and tabs paint themselves through draw_item, in every theme state.
 * comctl32 v6 sends NM_CUSTOMDRAW for check boxes / radio buttons only while
 * visual styles are on; without them (Windows 7 Classic and Windows 7 High
 * Contrast, or --sim-unthemed) the button would draw the system look. So for
 * these controls btn_proc answers WM_PAINT / WM_PRINTCLIENT itself, and every
 * message on which the classic button draws directly through GetDC (state,
 * focus, mouse, keyboard, text, enable, UI state, theme) runs with an empty
 * window region: anything drawn then is clipped away, nothing of the system
 * look reaches the screen. The control stays visible and keeps its size, so
 * its behaviour (check state, BN_CLICKED, focus) and the events it raises for
 * screen readers (state change -> UIA ToggleState / IsSelected, name, focus)
 * are the button's own and unchanged. (WM_SETREDRAW FALSE would also hide the
 * drawing, but it clears WS_VISIBLE and the button then raises no state-change
 * event: the switch's new state would not be announced.) Afterwards the
 * region is removed and the control invalidated if what it shows may have
 * changed.
 */
static void paint_custom(HWND h, HDC dc) {
    DRAWITEMSTRUCT d;
    LRESULT st = SendMessageW(h, BM_GETSTATE, 0, 0);
    ZeroMemory(&d, sizeof(d));
    d.CtlType = ODT_BUTTON;
    d.CtlID = (UINT)GetDlgCtrlID(h);
    d.itemAction = ODA_DRAWENTIRE;
    if (st & BST_PUSHED) d.itemState |= ODS_SELECTED;
    if (st & BST_FOCUS) d.itemState |= ODS_FOCUS;
    if (SendMessageW(h, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) d.itemState |= ODS_NOFOCUSRECT;
    if (!IsWindowEnabled(h)) d.itemState |= ODS_DISABLED;
    d.hwndItem = h;
    d.hDC = dc;
    GetClientRect(h, &d.rcItem);
    draw_item(&d);
}

/* messages on which a classic button may draw directly */
static int draws_directly(UINT msg) {
    switch (msg) {
    case BM_SETCHECK: case BM_SETSTATE: case BM_SETSTYLE: case BM_CLICK:
    case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: case WM_SETTEXT: case WM_SETFONT:
    case WM_UPDATEUISTATE: case WM_CHANGEUISTATE: case WM_THEMECHANGED: case WM_SYSCOLORCHANGE:
    case WM_STYLECHANGED: case WM_TIMER:
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: case WM_MOUSEMOVE:
    case WM_MOUSELEAVE: case WM_CAPTURECHANGED:
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: case WM_CHAR:
        return 1;
    }
    return 0;
}

static LRESULT btn_proc_inner(HWND h, UINT msg, WPARAM wp, LPARAM lp);

static LRESULT CALLBACK btn_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    ctl_t *c = ctl(GetDlgCtrlID(h));
    int i;
    LRESULT r, before, after;
    if (!c || !ctl_custom(c) || c->hwnd != h) return btn_proc_inner(h, msg, wp, lp);
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paint_custom(h, dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_PRINTCLIENT:
        paint_custom(h, (HDC)wp);
        return 0;
    }
    /* a mouse move draws only while the button holds the capture (pressed and
     * dragged in / out); the other moves stay cheap (no region change) */
    if (!draws_directly(msg) || (msg == WM_MOUSEMOVE && GetCapture() != h)) return btn_proc_inner(h, msg, wp, lp);
    i = (int)(c - g_ctl);
    if (g_quiet[i]++ == 0) {
        HRGN none = CreateRectRgn(0, 0, 0, 0);
        g_quiet_on[i] = none && SetWindowRgn(h, none, FALSE);   /* the system owns the region now */
        if (none && !g_quiet_on[i]) DeleteObject(none);
    }
    before = SendMessageW(h, BM_GETSTATE, 0, 0) | (IsWindowEnabled(h) ? 0x10000 : 0);
    r = btn_proc_inner(h, msg, wp, lp);
    after = SendMessageW(h, BM_GETSTATE, 0, 0) | (IsWindowEnabled(h) ? 0x10000 : 0);
    if (--g_quiet[i] == 0 && g_quiet_on[i]) {
        g_quiet_on[i] = 0;
        SetWindowRgn(h, NULL, FALSE);
        /* a click (mouse up, Space up, BM_CLICK) always repaints: its effect
         * on what the switch shows comes later (WM_UI_CLICK), and the press
         * state the user saw must not stay behind */
        if (before != after || msg == WM_SETTEXT || msg == WM_UPDATEUISTATE || msg == WM_CHANGEUISTATE ||
            msg == WM_THEMECHANGED || msg == WM_SYSCOLORCHANGE || msg == WM_SETFONT ||
            msg == WM_LBUTTONUP || msg == WM_KEYUP || msg == BM_CLICK)
            InvalidateRect(h, NULL, FALSE);
    }
    return r;
}

/* hover tracking and hand cursor for the buttons, keys */
static LRESULT btn_proc_inner(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    int id = GetDlgCtrlID(h);
    switch (msg) {
    case WM_MOUSEMOVE:
        if (g_hot != id) {
            TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, h, 0 };
            HWND prev = g_hot ? ctl(g_hot)->hwnd : NULL;
            g_hot = id;
            TrackMouseEvent(&t);
            if (prev) InvalidateRect(prev, NULL, FALSE);
            InvalidateRect(h, NULL, FALSE);
        }
        break;
    case WM_MOUSELEAVE:
        if (g_hot == id) { g_hot = 0; InvalidateRect(h, NULL, FALSE); }
        break;
    case WM_SETCURSOR:
        if (!IsWindowEnabled(h)) break;   /* nothing to press: plain arrow */
        SetCursor(LoadCursor(NULL, IDC_HAND));
        return TRUE;
    case WM_ERASEBKGND:
        return 1;
    case WM_GETDLGCODE:
        /* The arrow keys come here instead of the dialog manager, which
         * would move the focus to the next window in the group - also onto
         * the invisible screen-reader texts, where the focus disappears. On
         * the tabs they switch the page (below); elsewhere they do nothing. */
    {
        LRESULT code = CallWindowProcW(g_btn_proc, h, msg, wp, lp) | DLGC_WANTARROWS;
        const MSG *m = (const MSG *)lp;
        /* an auto-repeated Enter (lParam bit 30: the key was already down)
         * comes here instead of the dialog manager's IDOK, and is dropped
         * below: a key held down in another program when our window
         * appeared must not activate a control */
        if (m && m->message == WM_KEYDOWN && m->wParam == VK_RETURN && (m->lParam & 0x40000000)) code |= DLGC_WANTMESSAGE;
        return code;
    }
    case WM_KEYDOWN:
        /* auto-repeat of Enter / Space never activates a button (Space only
         * clicks on its key-up after a key-down the button saw) */
        if ((wp == VK_RETURN || wp == VK_SPACE) && (lp & 0x40000000)) return 0;
        if (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_UP || wp == VK_DOWN) {
            if (id >= ID_TAB0 && id <= ID_TAB2) {
                /* tab row: the next / previous tab, wrapping, selected at once
                 * (checked before it takes the focus, so it reports no click) */
                int p = id - ID_TAB0, n = (wp == VK_LEFT || wp == VK_UP) ? (p + 2) % 3 : (p + 1) % 3;
                show_page(n);
                SetFocus(ctl(ID_TAB0 + n)->hwnd);
            }
            return 0;
        }
        break;
    }
    return CallWindowProcW(g_btn_proc, h, msg, wp, lp);
}

/* Switches and tabs are painted here (NM_CUSTOMDRAW, see ctl_style) with the
 * same draw_item as the owner-drawn buttons: the state the owner-draw path
 * gets in DRAWITEMSTRUCT is read from the control. Everything is drawn at the
 * first stage and the control's own drawing is skipped. */
static LRESULT custom_draw(const NMCUSTOMDRAW *cd) {
    /* Normally unused: btn_proc paints these controls. Kept so that a
     * themed drawing that still reaches the button shows our picture. */
    if (cd->dwDrawStage != CDDS_PREERASE && cd->dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;
    paint_custom(cd->hdr.hwndFrom, cd->hdc);
    return CDRF_SKIPDEFAULT;
}

static void command(int id);
static RECT work_area_near(const RECT *r);

/* ---------- "Tanı raporu" window ----------
 * The whole report is shown before anything is copied: a small modal window
 * owned by the main one, in the system colours like the message boxes (and
 * so right in High Contrast). The text is shown and, on "Panoya kopyala",
 * put on the clipboard as CF_UNICODETEXT - nothing is written to disk or
 * sent. Esc / "Kapat" close it; Tab reaches the text box, whose Ctrl+A and
 * Ctrl+C work. The text arrives from the controller (WM_REPORT ->
 * app_report_take) or, in --ui-preview, from preview_report_text. */
#define RPT_W 600
#define RPT_H 440
enum { RPT_NOTE = 101, RPT_EDIT, RPT_DONE, RPT_COPY };
static HWND g_rpt_wnd, g_rpt_edit;
static HFONT g_rpt_font, g_rpt_mono;
static WNDPROC g_rpt_edit_proc;

static LRESULT CALLBACK rpt_edit_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_GETDLGCODE) {
        /* Tab, Esc and Enter belong to the window (IsDialogMessage); arrows
         * and page keys still scroll the text. No select-all on Tab. */
        LRESULT r = CallWindowProcW(g_rpt_edit_proc, h, msg, wp, lp);
        return r & ~(LRESULT)(DLGC_WANTALLKEYS | DLGC_WANTTAB | DLGC_HASSETSEL);
    }
    if (msg == WM_KEYDOWN && wp == 'A' && GetKeyState(VK_CONTROL) < 0) {
        SendMessageW(h, EM_SETSEL, 0, -1);
        return 0;
    }
    if (msg == WM_CHAR && wp == 1) return 0;   /* Ctrl+A's character: no beep */
    return CallWindowProcW(g_rpt_edit_proc, h, msg, wp, lp);
}

/* the box's whole text to the clipboard; 1 = done. The block is ours until
 * SetClipboardData succeeds and the clipboard's afterwards. */
static int rpt_copy(HWND owner) {
    int n = GetWindowTextLengthW(g_rpt_edit);
    HGLOBAL g;
    wchar_t *p;
    if (n <= 0) return 0;
    g = GlobalAlloc(GMEM_MOVEABLE, ((size_t)n + 1) * sizeof(wchar_t));
    if (!g) return 0;
    p = (wchar_t *)GlobalLock(g);
    if (!p) {
        GlobalFree(g);
        return 0;
    }
    GetWindowTextW(g_rpt_edit, p, n + 1);
    p[n] = 0;
    GlobalUnlock(g);
    if (!OpenClipboard(owner)) {
        GlobalFree(g);
        return 0;
    }
    if (!EmptyClipboard()) {
        CloseClipboard();
        GlobalFree(g);
        return 0;
    }
    if (!SetClipboardData(CF_UNICODETEXT, g)) {
        CloseClipboard();
        /* cppcheck-suppress doubleFree ; SetClipboardData owns the block only on success */
        GlobalFree(g);
        return 0;
    }
    CloseClipboard();   /* success: the clipboard owns g, it is never freed here */
    return 1;
}

static void rpt_close(HWND h) {
    if (g_wnd) EnableWindow(g_wnd, TRUE);   /* first: the owner gets the activation back */
    DestroyWindow(h);
}

static LRESULT CALLBACK rpt_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CTLCOLORSTATIC:
        if ((HWND)lp == g_rpt_edit) {      /* a read-only box asks here: keep it white */
            SetTextColor((HDC)wp, GetSysColor(COLOR_WINDOWTEXT));
            SetBkColor((HDC)wp, GetSysColor(COLOR_WINDOW));
            return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
        }
        break;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == IDOK) {                  /* Enter: the focused button */
            HWND f = GetFocus();
            id = f && GetParent(f) == h ? GetDlgCtrlID(f) : 0;
        }
        if (id == IDCANCEL) {              /* "Kapat", Esc */
            rpt_close(h);
        } else if (id == RPT_COPY) {
            HWND d = GetDlgItem(h, RPT_DONE);
            SetWindowTextW(d, rpt_copy(h) ? L"Panoya kopyalandı."
                                          : L"Kopyalanamadı: pano şu anda kullanımda. Tekrar deneyin.");
            NotifyWinEvent(EVENT_OBJECT_NAMECHANGE, d, OBJID_WINDOW, CHILDID_SELF);
        }
        return 0;
    }
    case WM_CLOSE:
        rpt_close(h);
        return 0;
    case WM_DESTROY:
        if (h == g_rpt_wnd) g_rpt_wnd = g_rpt_edit = NULL;
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* Opens the window with text (CR LF lines; copied into the box, the caller
 * may free it at once) and returns it, not yet shown. If it is open already,
 * only its text is replaced and NULL is returned. */
static HWND rpt_open(const wchar_t *text) {
    static const struct { int id; const wchar_t *cls, *txt; DWORD st; int x, y, w, h; } C[] = {
        { RPT_NOTE, L"STATIC", L"Bu metinde adres, site adı ya da kişisel bilgi yoktur. İsterseniz "
                               L"geliştiriciye gönderebilirsiniz.", SS_LEFT, 16, 12, RPT_W - 32, 36 },
        { RPT_EDIT, L"EDIT", L"", WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
          16, 52, RPT_W - 32, RPT_H - 52 - 60 },
        { RPT_DONE, L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, 16, RPT_H - 46, RPT_W - 32 - 266, 30 },
        { RPT_COPY, L"BUTTON", L"Panoya kopyala", WS_TABSTOP | BS_PUSHBUTTON, RPT_W - 16 - 104 - 146, RPT_H - 46,
          138, 30 },
        { IDCANCEL, L"BUTTON", L"Kapat", WS_TABSTOP | BS_PUSHBUTTON, RPT_W - 16 - 104, RPT_H - 46, 104, 30 },
    };
    static ATOM atom;
    DWORD st = WS_POPUP | WS_CAPTION | WS_SYSMENU, ex = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    RECT r = { 0, 0, S(RPT_W), S(RPT_H) }, o, wa;
    int w, hh, x, y;
    HWND h;

    if (g_rpt_wnd) {
        SetWindowTextW(g_rpt_edit, text);
        SetDlgItemTextW(g_rpt_wnd, RPT_DONE, L"");
        SetForegroundWindow(g_rpt_wnd);
        return NULL;
    }
    if (!atom) {
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = rpt_proc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        /* the preview's own class, like its main window */
        wc.lpszClassName = g_ui_preview ? L"TurkishDPI_preview_report" : L"TurkishDPI_report";
        atom = RegisterClassExW(&wc);
        if (!atom) return NULL;
    }
    if (g_rpt_font) DeleteObject(g_rpt_font);
    if (g_rpt_mono) DeleteObject(g_rpt_mono);
    g_rpt_font = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_rpt_mono = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    AdjustWindowRectEx(&r, st, FALSE, ex);
    w = r.right - r.left;
    hh = r.bottom - r.top;
    if (g_preview_shot) {
        x = y = -32000;                     /* off-screen, like the preview's main window */
    } else {
        GetWindowRect(g_wnd, &o);           /* over the main window, inside its work area */
        wa = work_area_near(&o);
        x = (o.left + o.right - w) / 2;
        y = (o.top + o.bottom - hh) / 2;
        if (x + w > wa.right) x = wa.right - w;
        if (y + hh > wa.bottom) y = wa.bottom - hh;
        if (x < wa.left) x = wa.left;
        if (y < wa.top) y = wa.top;
    }
    h = CreateWindowExW(ex | (g_preview_shot ? WS_EX_TOOLWINDOW : 0), (LPCWSTR)(ULONG_PTR)atom, L"Tanı raporu", st,
                        x, y, w, hh, g_wnd, NULL, g_inst, NULL);
    if (!h) return NULL;
    for (size_t i = 0; i < sizeof(C) / sizeof(C[0]); i++) {
        HWND c = CreateWindowExW(C[i].id == RPT_EDIT ? WS_EX_CLIENTEDGE : 0, C[i].cls, C[i].txt,
                                 WS_CHILD | WS_VISIBLE | C[i].st, S(C[i].x), S(C[i].y), S(C[i].w), S(C[i].h),
                                 h, (HMENU)(INT_PTR)C[i].id, g_inst, NULL);
        if (!c) { DestroyWindow(h); return NULL; }
        SendMessageW(c, WM_SETFONT, (WPARAM)(C[i].id == RPT_EDIT && g_rpt_mono ? g_rpt_mono : g_rpt_font), 0);
        if (C[i].id == RPT_EDIT) g_rpt_edit = c;
    }
    g_rpt_edit_proc = (WNDPROC)SetWindowLongPtrW(g_rpt_edit, GWLP_WNDPROC, (LONG_PTR)rpt_edit_proc);
    SetWindowTextW(g_rpt_edit, text);
    g_rpt_wnd = h;
    return h;
}

/* Shows the window modally (owner disabled, own loop) until it is closed. A
 * WM_QUIT that arrives meanwhile is put back for the outer loop. */
static void rpt_run(HWND h) {
    MSG m;
    EnableWindow(g_wnd, FALSE);
    ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);
    SetFocus(g_rpt_edit);
    while (IsWindow(h)) {
        BOOL r = GetMessageW(&m, NULL, 0, 0);
        if (r <= 0) {
            if (r == 0) PostQuitMessage((int)m.wParam);
            break;
        }
        if (!IsDialogMessageW(h, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    if (IsWindow(h)) rpt_close(h);
    if (g_wnd) EnableWindow(g_wnd, TRUE);
}

/* text from the controller or the preview; freed by the caller afterwards */
static void rpt_show(const wchar_t *text) {
    HWND h = rpt_open(text);
    if (h) rpt_run(h);
}

static void preview_report(void);   /* --ui-preview: the sample report */

static int g_pv_paygate;             /* --sim-paygate: the preview asks before payment protection goes off */

static void do_click(int id) {
    ui_state_t st;
    snapshot(&st);
    /* page switches and menus are UI only; everything else is an action */
    switch (id) {
    case ID_TAB0: case ID_TAB1: case ID_TAB2: show_page(id - ID_TAB0); return;
    case ID_PAYLINE: show_page(PG_SETTINGS); return;
    case ID_CHANGE:  profile_menu(); return;
    case ID_ACTION:
        if (action_for(&st) == A_SITE) {
            show_page(PG_DETAILS);
            SetFocus(g_edit);
            return;
        }
        break;
    }
    /* The three clicks that are answered later behave the same in the real app
     * and in the preview (whose mock controller answers): the result is shown
     * at once, with the accessible name, and repeat clicks wait. */
    switch (id) {
    case ID_BANNER: {
        int others, bk = banner_kind(&st, &others);
        if (bk == 1 && st.update_state != UPD_UI_BUSY) {
            /* offered / staged: install (one-click mode downloads first);
             * failed: check and download again - never a browser. want =
             * the state the click starts from: the item ends when it changes */
            unsigned t = st.update_state == UPD_UI_FAILED ? ui_post(CMD_UPDATE_CHECK, UPD_CHECK_RETRY)
                                                          : ui_post(CMD_UPDATE, UPD_CMD_USER);
            if (t) { pend_start(&g_pend_update, st.update_state, t); update_controls(); }
            return;
        }
        break;
    }
    case ID_T_AUTO: {
        /* off = stay on the current method (manual), on = automatic scan */
        int was = g_auto != 0;
        unsigned t;
        if (g_pend_auto.on) return;       /* the last click is still being carried out */
        t = ui_post(was ? CMD_SELECT : CMD_AUTO, was ? g_preset : 0);
        if (t) { pend_start(&g_pend_auto, !was, t); update_controls(); }
        return;
    }
    case ID_T_UPD: {
        int was = g_auto_update != 0;
        unsigned t;
        if (g_pend_upd.on) return;        /* the last click is still being carried out */
        t = ui_post(CMD_AUTOUPDATE, !was);
        if (t) { pend_start(&g_pend_upd, !was, t); update_controls(); }
        return;
    }
    case ID_T_START: {
        int was = autostart_real();
        unsigned t;
        /* still being carried out, or not known yet: a toggle from an unknown
         * state could only guess what the user wants (the switch is disabled
         * then; this also covers Enter, a screen reader and the preview) */
        if (g_pend_start.on || was < 0) return;
        t = ui_post(CMD_AUTOSTART, !was);
        if (t) { pend_start(&g_pend_start, !was, t); update_controls(); }
        return;
    }
    }
    if (g_ui_preview) {
        /* nothing else runs in the preview; the payment switch flips locally */
        if (id == ID_T_PAY) {
            /* --sim-paygate: the real app's confirmation box before turning
             * payment protection off (command IDM_PAYMENT), so the sim can see
             * the switch while a modal loop runs */
            if (g_pv_paygate && g_payment_shown &&
                MessageBoxW(g_wnd, L"Önizleme: ödeme koruması kapatılsın mı?", L"TurkishDPI",
                            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
                update_controls();
                return;
            }
            g_payment_shown = !g_payment_shown;
        }
        else if (id == ID_EXIT) { PostMessageW(g_wnd, WM_CLOSE, 0, 0); return; }
        else { wchar_t n[200]; GetWindowTextW(ctl(id)->hwnd, n, 200); preview_action(n); return; }
        update_controls();
        return;
    }
    switch (id) {
    case ID_POWER:  post_pause_or_resume(st.kind == ST_PAUSED); break;
    case ID_ACTION:
        switch (action_for(&st)) {
        case A_RETRY:  ui_post(CMD_RESCAN, 0); break;
        case A_FIX:    command(IDM_AVHELP); break;
        case A_RESUME: post_pause_or_resume(1); break;
        case A_DOWNLOAD: command(IDM_DOWNLOAD_PAGE); break;
        case A_NETGATE:
            /* the user's choice for this network, remembered: say what it means */
            if (MessageBoxW(g_wnd, L"Bu ağ bağlantıları denetliyor olabilir. TurkishDPI bu ağda yine de "
                                   L"çalıştırılsın mı?\n\nBu seçim bu ağ için hatırlanır.",
                            L"TurkishDPI", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
                ui_post(CMD_NETGATE_RUN, 0);
            break;
        }
        break;
    case ID_BANNER: {
        int others, bk = banner_kind(&st, &others);
        if (bk == 2 && banner_enabled(&st, bk)) command(IDM_PROXY);
        break;
    }
    case ID_RESCAN:    ui_post(CMD_RESCAN, 0); break;
    case ID_TEST:      do_site_test(); break;
    case ID_T_PAY:     command(IDM_PAYMENT); break;
    case ID_L_LOG:     command(IDM_LOG); break;
    case ID_L_INI:     command(IDM_INI); break;
    case ID_L_AV:      command(IDM_AVHELP); break;
    case ID_L_GH:      command(IDM_GITHUB); break;
    case ID_REPORT:
        /* the controller builds it and answers with WM_REPORT */
        if (g_ui_preview) preview_report();
        else ui_post(CMD_REPORT, 0);
        break;
    case ID_UNINSTALL: command(IDM_UNINSTALL); break;
    case ID_EXIT:      command(IDM_EXIT); break;
    }
}

static void command(int id) {
    if (g_ui_preview) {
        /* Single gate: no menu or banner action runs in preview, including
         * ones added later (ini writes, schtasks, uninstall, URLs, exit). */
        if (g_pv_menu_record) { g_pv_menu_cmd = id; return; }
        if (id == IDM_EXIT) { PostMessageW(g_wnd, WM_CLOSE, 0, 0); return; }
        if (id) preview_action(L"Menü komutu");
        return;
    }
    if (id >= IDM_PRESET && id < IDM_PRESET + PRESET_COUNT) {
        ui_post(CMD_SELECT, id - IDM_PRESET);
        return;
    }
    switch (id) {
    case IDM_AUTO:      ui_post(CMD_AUTO, 0); break;
    case IDM_AUTOSTART: {
        int was = autostart_enabled();
        if (was >= 0) ui_post(CMD_AUTOSTART, !was);   /* never from an unknown state */
        break;
    }
    case IDM_PAYMENT:
        if (g_payment_shown &&
            MessageBoxW(g_wnd, L"Ödeme koruması kapatılırsa banka ve ödeme sitelerinin trafiği de "
                               L"değiştirilir. Bu, 3D Secure ve ödeme hatalarına yol açabilir.\n\n"
                               L"Yine de kapatılsın mı?", L"TurkishDPI",
                        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            break;
        set_payment_protect(!g_payment_shown);   /* shown at once; no pending item, no ticket needed */
        update_controls();
        break;
    case IDM_LOG:       app_open_file(g_log); break;
    case IDM_INI:       app_open_file(g_ini); break;
    case IDM_GITHUB:    app_open_url(TURKISHDPI_URL); break;
    case IDM_EXIT:      app_exit(); break;
    /* only for files the user has to replace by hand (wrong WinDivert
     * files); updates themselves never open a browser */
    case IDM_DOWNLOAD_PAGE: app_open_url(TURKISHDPI_RELEASES_URL); break;
    case IDM_CHECK_UPDATE:  ui_post(CMD_UPDATE_CHECK, UPD_CHECK_USER); break;   /* only checks */
    case IDM_PROXY: {
        int managed;
        EnterCriticalSection(&g_lock);
        managed = g_ui.kind == ST_MANAGED;
        LeaveCriticalSection(&g_lock);
        if (managed) {   /* the controller refuses it too (app_repair_proxy) */
            MessageBoxW(g_wnd, L"Bu ağda proxy ayarına dokunulmuyor: ayar ağın kendisine ait olabilir.",
                        L"TurkishDPI", MB_OK | MB_ICONINFORMATION);
            break;
        }
    }
        if (MessageBoxW(g_wnd, L"Windows'un proxy ayarı bu bilgisayarda artık çalışmayan bir programı "
                               L"gösteriyor (eski bir DPI/proxy aracı). Bu yüzden bazı programlar internete "
                               L"çıkamaz.\n\nProxy kapatılsın mı? (Adres silinmez, isterseniz geri açabilirsiniz.)",
                        L"TurkishDPI", MB_YESNO | MB_ICONQUESTION) == IDYES)
            app_repair_proxy();
        break;
    case IDM_AVHELP:
        MessageBoxW(g_wnd,
            L"TurkishDPI, paketleri işlemek için imzalı WinDivert sürücüsünü kullanır. Bazı antivirüsler "
            L"bunu yanlışlıkla engelleyebilir.\n\n"
            L"1) Windows Güvenliği > Virüs ve tehdit koruması > Koruma geçmişi'nde TurkishDPI ile ilgili "
            L"bir kayıt varsa 'Geri yükle' deyin.\n"
            L"2) Gerekirse yalnızca şu klasörü dışlamalara ekleyin (İndirilenler gibi tüm "
            L"klasörleri değil):\n"
            L"     C:\\Program Files\\TurkishDPI (Windows ile başlat açıksa)\n"
            L"3) Kaspersky kullanıyorsanız kaldırmanız gerekebilir.\n\n"
            L"Tamam'a basınca Windows Güvenliği açılır.", L"Antivirüs yardımı", MB_ICONINFORMATION);
        app_open_url(L"windowsdefender://threat");
        break;
    case IDM_UNINSTALL:
        if (MessageBoxW(g_wnd, L"TurkishDPI durdurulacak; Windows başlangıç görevi, Program Files kopyası, "
                               L"ayarlar, öğrenilen bilgiler, günlük ve WinDivert sürücü hizmeti kaldırılacak.\n\n"
                               L"Not: GoodbyeDPI veya zapret gibi başka bir WinDivert aracı kullanıyorsanız "
                               L"onu yeniden başlatmanız gerekebilir.\n\nDevam edilsin mi?",
                        L"Kaldır ve temizle", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES)
            app_uninstall();
        break;
    case IDM_SHOW:      ui_show(); break;
    case IDM_PAUSE:     post_pause_or_resume(g_menu_resume); break;
    case IDM_RESCAN:    ui_post(CMD_RESCAN, 0); break;
    }
}

/* ---------- window ---------- */
static void load_logo(void) {
    if (g_logo) DestroyIcon(g_logo);
    g_logo = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, S(24), S(24), 0);
}

/* g_scale decides every size, font and position: set it in one place */
static void apply_scale(float sc) {
    g_scale = sc;
    g_shown_valid = 0;   /* the controls are re-laid out below: apply the view again */
    fonts_create();
    load_logo();
    layout();
}

static UINT window_dpi(HWND h) {
    typedef UINT (WINAPI *dpi_fn)(HWND);
    if (g_sim_dpi) return g_sim_dpi;
    dpi_fn f = (dpi_fn)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    if (f) return f(h);
    {
        HDC dc = GetDC(NULL);
        UINT d = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(NULL, dc);
        return d;
    }
}

/* --- begin pure helpers (tests extract this block; no Win32 calls) --- */
/*
 * The window is a fixed BASE_W x BASE_H client area times the scale. On a
 * small screen or a high DPI setting (1366x768 at 150 %) that is taller than
 * the work area, so the scale is lowered until frame + client fit; below
 * 0.01 steps it is rounded down so that rounding in S() never overshoots. A
 * scale that already fits is returned unchanged.
 */
static float fit_scale_for(float want, int work_w, int work_h, int frame_w, int frame_h) {
    float mw = (float)(work_w - frame_w) / BASE_W;
    float mh = (float)(work_h - frame_h) / BASE_H;
    float s = want;
    if (mw < s) s = mw;
    if (mh < s) s = mh;
    if (s >= want) return want;
    s = floorf(s * 100.0f) / 100.0f;
    return s < 0.5f ? 0.5f : s;
}

/* Can the user still grab the window? The caption strip (cap_h high) of a
 * window at (left, top) of width w must overlap this work area by at least
 * 100 px (or its whole width) horizontally and 10 px vertically. A window
 * dragged half off a screen edge passes; one whose monitor was unplugged does
 * not. */
static int caption_reachable_in(int left, int top, int w, int cap_h, int wl, int wt, int wr, int wb) {
    int ol = left > wl ? left : wl, or_ = left + w < wr ? left + w : wr;
    int ot = top > wt ? top : wt, ob = top + cap_h < wb ? top + cap_h : wb;
    int need = w < 100 ? w : 100;
    return or_ - ol >= need && ob - ot >= (cap_h < 10 ? cap_h : 10);
}

/* Position of a window of this size on one axis, kept inside [lo, hi];
 * if it is larger than the range, its start edge wins. */
static int fit_axis(int pos, int size, int lo, int hi) {
    if (pos + size > hi) pos = hi - size;
    if (pos < lo) pos = lo;
    return pos;
}
/* --- end pure helpers --- */

/* work area of the monitor nearest to r (the primary one if that cannot be asked) */
static RECT work_area_near(const RECT *r) {
    RECT wa = { 0, 0, g_force_wa_w, g_force_wa_h };
    HMONITOR m;
    MONITORINFO mi;
    if (g_force_wa_w > 0) return wa;               /* --ui-preview --workarea WxH */
    m = MonitorFromRect(r, MONITOR_DEFAULTTONEAREST);
    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (m && GetMonitorInfoW(m, &mi)) return mi.rcWork;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    return wa;
}

typedef struct { int left, top, w, cap_h, ok; } reach_t;

static BOOL CALLBACK reach_cb(HMONITOR m, HDC dc, LPRECT r, LPARAM lp) {
    reach_t *q = (reach_t *)lp;
    MONITORINFO mi;
    (void)dc; (void)r;
    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(m, &mi) &&
        caption_reachable_in(q->left, q->top, q->w, q->cap_h, mi.rcWork.left, mi.rcWork.top,
                             mi.rcWork.right, mi.rcWork.bottom))
        q->ok = 1;
    return TRUE;
}

/* Is the caption of a window at (x, y) of width w on some work area? */
static int window_reachable(int x, int y, int w) {
    reach_t q;
    q.left = x; q.top = y; q.w = w; q.cap_h = S(24); q.ok = 0;
    if (g_force_wa_w > 0)
        return caption_reachable_in(x, y, w, q.cap_h, 0, 0, g_force_wa_w, g_force_wa_h);
    EnumDisplayMonitors(NULL, NULL, reach_cb, (LPARAM)&q);
    return q.ok;
}

/* non-client size of the window at this DPI */
static void frame_size(UINT dpi, int *fw, int *fh) {
    typedef BOOL (WINAPI *adj_fn)(LPRECT, DWORD, BOOL, DWORD, UINT);
    RECT r = { 0, 0, BASE_W, BASE_H };
    DWORD style = (DWORD)GetWindowLongW(g_wnd, GWL_STYLE);
    /* per-monitor DPI: the frame must be sized for this window's DPI,
     * not the system DPI (Windows 10 1607+; older systems fall back) */
    adj_fn adj = (adj_fn)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"),
                                                "AdjustWindowRectExForDpi");
    if (!adj || !adj(&r, style, FALSE, 0, dpi)) AdjustWindowRect(&r, style, FALSE);
    *fw = (r.right - r.left) - BASE_W;
    *fh = (r.bottom - r.top) - BASE_H;
}

/*
 * Sizes the window for its DPI (dpi 0: ask the window) and lowers the scale
 * if the work area of its monitor is too small; the scale is worked out anew
 * every time, so it also goes back up on a bigger screen. The window is moved
 * only when it has to be:
 *   - center: first placement (middle of the work area), or
 *   - its caption is on no work area any more, or
 *   - it no longer fits the monitor it is on: it is not inside the work area
 *     now and either its size changed since the last fit (new DPI / scale),
 *     or the work area changed (resolution lowered, taskbar grew) while it
 *     was inside at the last fit and the user did not just move it: the
 *     whole window is pulled inside.
 * A window the user placed partly off-screen, or dropped across two monitors
 * of the same DPI (user_move: WM_EXITSIZEMOVE), stays where it is, also when
 * it is hidden and shown again or the work area changes (taskbar auto-hide).
 * Called at creation, on DPI change, after a move, on display / work area
 * changes, when restored from minimized and when shown. The preview's
 * screenshot mode keeps its exact scale unless --workarea asks for the clamp.
 */
static float g_fit_scale;            /* the scale of the last fit */
static int g_fit_inside;             /* the window was inside its work area after the last fit */
static RECT g_fit_wa;                /* the work area of the last fit */

static int rect_inside(int x, int y, int w, int h, const RECT *wa) {
    return x >= wa->left && y >= wa->top && x + w <= wa->right && y + h <= wa->bottom;
}

static void refit_window(int center, UINT dpi, int user_move) {
    RECT wr, wa = { 0, 0, 0, 0 };
    int fw, fh, w, h, x, y, clamp = !g_preview_shot || g_force_wa_w > 0, resized;
    float sc;
    if (!g_wnd || IsIconic(g_wnd)) return;
    if (!dpi) dpi = window_dpi(g_wnd);
    GetWindowRect(g_wnd, &wr);
    frame_size(dpi, &fw, &fh);
    sc = g_force_scale > 0 ? g_force_scale : dpi / 96.0f;
    if (clamp) {
        wa = work_area_near(&wr);
        sc = fit_scale_for(sc, wa.right - wa.left, wa.bottom - wa.top, fw, fh);
    }
    resized = fabsf(sc - g_fit_scale) > 0.0001f;
    if (fabsf(sc - g_scale) > 0.0001f) apply_scale(sc);
    w = S(BASE_W) + fw;
    h = S(BASE_H) + fh;
    x = wr.left;
    y = wr.top;
    if (clamp) {
        int pull;
        if (center) {
            x = wa.left + ((wa.right - wa.left) - w) / 2;
            y = wa.top + ((wa.bottom - wa.top) - h) / 2;
        }
        pull = center || !window_reachable(x, y, w) ||
               (!rect_inside(x, y, w, h, &wa) &&
                (resized || (!user_move && g_fit_inside && !EqualRect(&wa, &g_fit_wa))));
        if (pull) {
            x = fit_axis(x, w, wa.left, wa.right);
            y = fit_axis(y, h, wa.top, wa.bottom);
        }
        g_fit_inside = rect_inside(x, y, w, h, &wa);
    }
    g_fit_scale = sc;
    g_fit_wa = wa;
    if (x != wr.left || y != wr.top || w != wr.right - wr.left || h != wr.bottom - wr.top)
        SetWindowPos(g_wnd, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

/* The caption in the window's theme: dark only in the dark theme, its colour
 * bg.base of the theme (Windows 11); high contrast: the system's own. */
static void caption_theme(HWND h) {
    typedef HRESULT (WINAPI *dwm_fn)(HWND, DWORD, LPCVOID, DWORD);
    HMODULE m = load_system_dll(L"dwmapi.dll");
    if (m) {
        dwm_fn f = (dwm_fn)(void *)GetProcAddress(m, "DwmSetWindowAttribute");
        BOOL dark = !g_hc && !g_light;
        COLORREF cap = g_hc ? (COLORREF)0xFFFFFFFF /* DWMWA_COLOR_DEFAULT */ : P->bg;
        if (f) {
            f(h, 20, &dark, sizeof(dark));  /* DWMWA_USE_IMMERSIVE_DARK_MODE */
            f(h, 35, &cap, sizeof(cap));    /* DWMWA_CAPTION_COLOR (Win11)   */
        }
    }
}

/* High contrast switched on or off, system colours changed or the Windows
 * app mode (light / dark) changed: new palette, brushes, caption, menus; the
 * static layer dropped, everything redrawn (also the report window, which
 * keeps the system colours) and the view applied again. */
static void theme_changed(void) {
    if (!palette_refresh()) return;
    if (g_sunken_brush) DeleteObject(g_sunken_brush);
    g_sunken_brush = CreateSolidBrush(P->sunken);
    menu_theme();
    cache_drop();
    if (g_wnd) {
        caption_theme(g_wnd);
        g_shown_valid = 0;
        apply_view(1);
        RedrawWindow(g_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
    if (g_rpt_wnd) RedrawWindow(g_rpt_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

/*
 * Button styles. Push buttons are BS_OWNERDRAW. The switches are BS_3STATE
 * and the page tabs BS_RADIOBUTTON, painted through NM_CUSTOMDRAW (the same
 * draw_item): a real check box / radio button keeps its check state
 * (BM_SETCHECK), so UI Automation sees a CheckBox with the Toggle pattern
 * (On / Off / Indeterminate) and the tabs as RadioButtons with SelectionItem,
 * MSAA sees "checked", and the control itself raises the state-change event a
 * screen reader announces. Neither style changes its state by itself (not
 * AUTO): apply_view sets it from what is shown, a click only posts.
 * Only the selected tab is a Tab stop and the arrow keys move between the
 * tabs (btn_proc): an unchecked radio button that gets the focus reports a
 * click, so Tab must never land on one.
 */
static DWORD ctl_style(const ctl_t *c) {
    if (c->kind == K_TOGGLE) return BS_3STATE;
    if (c->kind == K_TAB) return BS_RADIOBUTTON;
    return BS_OWNERDRAW;
}

static void create_controls(HWND h) {
    for (int i = 0; i < NCTL; i++) {
        RECT r = ctl_rect(&g_ctl[i]);
        int tabstop = g_ctl[i].kind != K_TAB || g_ctl[i].id - ID_TAB0 == g_page;
        g_ctl[i].hwnd = CreateWindowExW(0, L"BUTTON", L"",
                                        WS_CHILD | (tabstop ? WS_TABSTOP : 0) | ctl_style(&g_ctl[i]),
                                        r.left, r.top, r.right - r.left, r.bottom - r.top,
                                        h, (HMENU)(INT_PTR)g_ctl[i].id, g_inst, NULL);
        g_btn_proc = (WNDPROC)SetWindowLongPtrW(g_ctl[i].hwnd, GWLP_WNDPROC, (LONG_PTR)btn_proc);
    }
    g_edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL,
                             0, 0, 10, 10, h, (HMENU)100, g_inst, NULL);
    SendMessageW(g_edit, WM_SETFONT, (WPARAM)f_body, FALSE);
    SendMessageW(g_edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"ör. discord.com");
    SendMessageW(g_edit, EM_SETLIMITTEXT, 200, 0);
    g_edit_proc = (WNDPROC)SetWindowLongPtrW(g_edit, GWLP_WNDPROC, (LONG_PTR)edit_proc);
    /* tab order follows creation order; the edit belongs before "Kontrol et" */
    SetWindowPos(g_edit, ctl(ID_RESCAN)->hwnd, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    /* screen-reader text, inserted into the reading (z-) order after the
     * control that precedes it on screen; the label right before the edit
     * also becomes the edit's accessible name */
    {
        static const int after[A_COUNT] = { ID_POWER, ID_TAB2, ID_RESCAN, 0, ID_TEST, ID_L_GH, ID_BANNER };
        for (int i = 0; i < A_COUNT; i++) {
            g_a11y[i] = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_LEFT | SS_NOPREFIX,
                                        0, 0, 10, 10, h, NULL, g_inst, NULL);
            SetWindowRgn(g_a11y[i], CreateRectRgn(0, 0, 0, 0), FALSE);
            g_static_proc = (WNDPROC)SetWindowLongPtrW(g_a11y[i], GWLP_WNDPROC, (LONG_PTR)a11y_proc);
        }
        for (int i = 0; i < A_COUNT; i++) {
            HWND prev = i == A_SITE_LABEL ? g_a11y[A_TARGETS] : ctl(after[i])->hwnd;
            SetWindowPos(g_a11y[i], prev, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        SetWindowPos(g_edit, g_a11y[A_SITE_LABEL], 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_taskbar_created && msg) { g_tray_tries = 0; tray_add(); tray_update(); return 0; }
    /* Posted by a second start of the (elevated) exe. Not in the UIPI
     * allow-list, so unprivileged programs cannot post it. Never registered
     * in --ui-preview (g_show_msg stays 0). */
    if (msg == g_show_msg && msg) { ui_show(); return 0; }
    switch (msg) {
    case WM_CREATE:
        g_wnd = h;
        g_scale = g_force_scale > 0 ? g_force_scale : window_dpi(h) / 96.0f;   /* refit_window() clamps it */
        cmd_done_now();   /* the controller's counter as it is before any click */
        fonts_create();
        load_logo();
        create_controls(h);
        layout();
        update_controls();
        return 0;
    case WM_DPICHANGED: {
        RECT *r = (RECT *)lp;
        if (g_force_scale > 0) return 0;   /* preview pins the scale */
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (g_moving) {
            /* While the user drags the window across monitors, Windows chooses
             * the rectangle and the cursor keeps it under the pointer: take the
             * new scale and that rectangle and nothing more (a clamp here would
             * be undone by the move loop and start a jitter). The fit comes
             * at WM_EXITSIZEMOVE. */
            apply_scale(HIWORD(wp) / 96.0f);
        } else {
            refit_window(0, HIWORD(wp), 0);   /* scale for the new DPI, inside the new work area */
        }
        page_invalidate(NULL);
        return 0;
    }
    case WM_ENTERSIZEMOVE:
        g_moving = 1;
        return 0;
    case WM_EXITSIZEMOVE:
        g_moving = 0;
        refit_window(0, 0, 1);            /* the scale may go up or down; moved only if it must be */
        return 0;
    case WM_DISPLAYCHANGE:
        if (IsWindowVisible(h) && !g_moving) refit_window(0, 0, 0);   /* hidden / minimized: ui_show / restore */
        break;
    case WM_SETTINGCHANGE:
        if (wp == SPI_SETWORKAREA && IsWindowVisible(h) && !g_moving) refit_window(0, 0, 0);
        if (wp == SPI_SETHIGHCONTRAST) theme_changed();
        if (wp == SPI_SETCLIENTAREAANIMATION) reduced_refresh();
        /* Settings > Personalization > Colours: the app mode changed (the
         * string is the system's; anything else in lParam is ignored) */
        if (lp && !wcscmp((const wchar_t *)lp, L"ImmersiveColorSet")) theme_changed();
        break;
    case WM_SHOWWINDOW:
        if (!wp) motion_stop_all();       /* hidden: every animation at its end, no timer */
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        CNT(g_cnt_paint);
        page_blit(dc, &ps.rcPaint);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_PRINTCLIENT: {             /* PrintWindow (preview screenshots) */
        RECT cr;
        GetClientRect(h, &cr);
        if (g_no_cache) paint((HDC)wp, cr);
        else page_blit((HDC)wp, &cr);
        return 0;
    }
    case WM_DRAWITEM:
        draw_item((const DRAWITEMSTRUCT *)lp);
        return TRUE;
    case WM_NOTIFY: {
        /* only from our own switch / tab buttons (WM_NOTIFY is not let
         * through UIPI; the sender is checked anyway) */
        const NMHDR *nh = (const NMHDR *)lp;
        ctl_t *c = nh->code == NM_CUSTOMDRAW ? ctl((int)nh->idFrom) : NULL;
        if (c && ctl_custom(c) && c->hwnd == nh->hwndFrom) return custom_draw((const NMCUSTOMDRAW *)lp);
        break;
    }
    case WM_SYSCOLORCHANGE:
    case WM_THEMECHANGED:
        theme_changed();
        break;
    case WM_ACTIVATE: {
        /* like a dialog: remember the focused control, restore it (or the
         * current tab) on activation so the keyboard always has a target. A
         * control that was disabled or hidden meanwhile (a banner that went
         * "Güncelleniyor") cannot take the focus: the tab gets it instead.
         * Only a visible window that is merely re-activated (Alt+Tab, a
         * click) gets its last focus back: a window that was hidden or
         * minimized, or is shown by ui_show (tray, second start - which a
         * forged WM_TRAY can cause), starts on the selected tab, whose
         * activation is harmless, never on "Çıkış", "Duraklat" or a switch
         * (traypolicy.h). */
        /* the app mode's WM_SETTINGCHANGE comes from a medium-integrity
         * process and UIPI may drop it: check on activation too (returns at
         * once, no repaint, when nothing changed) */
        if (LOWORD(wp) != WA_INACTIVE) theme_changed();
        if (LOWORD(wp) == WA_INACTIVE) {
            HWND f = GetFocus();
            if (IsWindowVisible(h) && !IsIconic(h)) {
                if (f && GetParent(f) == h) g_last_focus = f;
            } else {
                g_last_focus = NULL;
            }
        } else if (!g_preview_shot) {
            HWND f = g_last_focus && IsWindowVisible(g_last_focus) && IsWindowEnabled(g_last_focus)
                         ? g_last_focus : ctl(ID_TAB0 + g_page)->hwnd;
            SetFocus(f);
        }
        return 0;
    }
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp, P->text);
        SetBkColor((HDC)wp, P->sunken);
        return (LRESULT)g_sunken_brush;
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == IDCANCEL) {              /* Esc (IsDialogMessage) */
            /* in the site box: back to the tab; anywhere else: the same as the
             * close button (to the tray). An open menu or message box takes
             * Esc itself before it gets here. */
            if (GetFocus() == g_edit) SetFocus(ctl(ID_TAB0 + g_page)->hwnd);
            else SendMessageW(h, WM_CLOSE, 0, 0);
        } else if (id == IDOK) {           /* Enter (IsDialogMessage) */
            HWND f = GetFocus();
            int fid = f ? GetDlgCtrlID(f) : 0;
            if (f == g_edit) do_site_test();
            else if (uictl_known(fid) && GetParent(f) == h) do_click(fid);
        } else if (uictl_known(id)) {
            ctl_t *c = ctl(id);
            if (code == BN_CLICKED || code == BN_DOUBLECLICKED) {
                /* A switch or tab reports its click from inside one of its own
                 * messages (mouse up, Space up, BM_CLICK, double click, focus
                 * on an unchecked tab), which btn_proc runs with an empty
                 * window region. do_click may open a message box (payment
                 * switch) - a nested message loop that must not run while the
                 * switch is invisible and not hit-testable - so it runs later,
                 * from WM_UI_CLICK, once that message has returned and the
                 * region is back. One BN_CLICKED = one post = one do_click.
                 * The owner-drawn buttons are not wrapped: direct. */
                if (c && ctl_custom(c) && (HWND)lp == c->hwnd) PostMessageW(h, WM_UI_CLICK, (WPARAM)id, lp);
                else do_click(id);
            }
        } else if (id >= 1000) {
            command(id);
        }
        return 0;
    }
    case WM_UI_CLICK: {
        /* Posted by WM_COMMAND above, by this thread only. A private WM_APP
         * message, never registered and never let through UIPI: like
         * WM_COMMAND, a lower-integrity program cannot post it to this
         * elevated window, so it adds nothing for an unprivileged sender.
         * Checked anyway: only a switch or tab id with its own window. */
        ctl_t *c = ctl((int)wp);
        if (c && ctl_custom(c) && (HWND)lp == c->hwnd) do_click(c->id);
        return 0;
    }
    case WM_SIZE:            /* minimize/restore: start or stop the spinner, catch up */
        spinner_update();
        if (wp == SIZE_MINIMIZED) {
            g_was_min = 1;
            g_last_focus = NULL;
            motion_stop_all();   /* every animation at its end, no timer */
            cache_free();        /* nothing to show: the static layer costs nothing while minimised */
            return 0;
        }
        cache_drop();            /* a new size (or back from minimised) */
        if (g_was_min && !g_moving) {
            /* the DPI or the work area may have changed while minimized (refit
             * returns at once for an iconic window): refit if they differ from
             * what the scale was fitted for */
            g_was_min = 0;
            refit_window(0, 0, 0);
        }
        update_controls();
        return 0;
    case WM_TIMER:
        if (wp == TIMER_TRAY) { tray_add(); tray_update(); return 0; }
        if (wp == TIMER_PV) { pv_tick(); return 0; }
        if (wp == TIMER_PEND) {
            view_t v;
            view_make(&v);   /* lets answered or expired clicks drop out */
            update_controls();
            if (!g_pend_update.on && !g_pend_start.on && !g_pend_auto.on && !g_pend_upd.on) KillTimer(h, TIMER_PEND);
            return 0;
        }
        if (wp == TIMER_MOTION) motion_tick();
        return 0;
    case WM_TRAY: {
        /* WM_TRAY is let through UIPI, so any program could post it: what it
         * can make us do is bounded by tray_decide() (traypolicy.h: our own
         * window shown, or our own menu at the icon / the pointer, only when
         * the pointer is on our icon or the notification area has the
         * keyboard and the anchor is on our icon; never during a menu). */
        tray_input_t in;
        if (!tray_facts(wp, lp, &in)) return 0;
        switch (tray_decide(&in)) {
        case TRAY_TOGGLE: ui_toggle(); break;
        case TRAY_SHOW:   ui_show(); break;
        case TRAY_MENU_AT_CURSOR:
            tray_menu_at(in.cx, in.cy);
            break;
        case TRAY_MENU_AT_ANCHOR:
            tray_menu_at(in.anchor_x, in.anchor_y);
            g_tray_key_menu_at = GetTickCount();   /* the gap counts from the menu's end */
            g_tray_key_menu_valid = 1;
            break;
        }
        return 0;
    }
    case WM_STATUS:
        CNT(g_cnt_status);
        tray_update();
        update_controls();   /* nothing if hidden, minimized or unchanged */
        spinner_update();
        return 0;
    case WM_UPDATE_DONE:   /* posted by our own controller thread only */
        if (!g_ui_preview) app_update_done((int)wp, (int)lp);
        return 0;
    case WM_REPORT: {      /* posted by our own controller thread only; no pointer in it */
        wchar_t *t = g_ui_preview ? NULL : app_report_take();
        if (t) {
            HWND r = rpt_open(t);           /* the box keeps its own copy */
            HeapFree(GetProcessHeap(), 0, t);
            if (r) rpt_run(r);
        }
        return 0;
    }
    case WM_CLOSE:
        if (g_ui_preview) { DestroyWindow(h); PostQuitMessage(0); return 0; }
        ShowWindow(h, SW_HIDE);
        g_last_focus = NULL;    /* shown again: starts on the selected tab */
        spinner_update();
        motion_stop_all();
        cache_free();           /* the hidden window keeps no page bitmap */
        SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC && !g_ui_preview) app_network_event();
        return TRUE;
    case WM_ENDSESSION:
        if (wp && !g_ui_preview) app_exit();
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* A start that cannot show its window must say so: the exe has no console and
 * nothing else is on screen, so a silent exit looks like a crash. */
#define UI_FAIL_WINDOW L"TurkishDPI penceresi açılamadı.\n\nBilgisayarı yeniden başlatıp tekrar deneyin."
static int ui_fail(const wchar_t *why) {
    if (!g_ui_preview && !g_unattended)
        MessageBoxW(NULL, why, L"TurkishDPI", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return 0;
}

/* --selftest and other unattended runs: nobody can click the box away, so it
 * is not shown (ui_init still returns 0 and the caller exits). */
void ui_set_unattended(int on) {
    g_unattended = on;
}

int ui_init(HINSTANCE inst) {
    WNDCLASSEXW wc;
    GpStartupInput gi = { 1, NULL, FALSE, TRUE };
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };

    g_inst = inst;
    InitCommonControlsEx(&icc);
    if (!gdiplus_load() || GdiplusStartup(&g_gdip, &gi, NULL) != 0)
        return ui_fail(L"TurkishDPI açılamadı: çizim kitaplığı (gdiplus.dll) yüklenemedi.\n\n"
                       L"Windows'u güncelleyip bilgisayarı yeniden başlatın, sonra tekrar deneyin.");
    palette_refresh();
    menu_theme();
    reduced_refresh();
    g_sunken_brush = CreateSolidBrush(P->sunken);
    for (int i = 0; i < 6; i++)
        g_tray_icons[i] = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(i == 0 ? 1 : 10 + i), IMAGE_ICON,
                                            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    if (!g_tray_icons[5]) g_tray_icons[5] = g_tray_icons[2];

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = g_tray_icons[0];
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    /* the preview must not be found by the real app's FindWindowW() */
    wc.lpszClassName = g_ui_preview ? L"TurkishDPI_preview" : L"TurkishDPI_main";
    if (!RegisterClassExW(&wc)) return ui_fail(UI_FAIL_WINDOW);

    g_wnd = CreateWindowExW((g_preview_shot ? WS_EX_TOOLWINDOW : 0) | WS_EX_CONTROLPARENT,
                            wc.lpszClassName,
                            g_ui_preview ? L"TurkishDPI (önizleme)" : L"TurkishDPI",
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, NULL, NULL, inst, NULL);
    if (!g_wnd) return ui_fail(UI_FAIL_WINDOW);
    caption_theme(g_wnd);
    refit_window(1, 0, 0);   /* size for the DPI, centred in the work area, inside it */
    if (g_preview_shot)
        SetWindowPos(g_wnd, NULL, -32000, -32000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (g_ui_preview) return 1;   /* no tray icon, no UIPI changes */
    g_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    g_show_msg = RegisterWindowMessageW(TURKISHDPI_SHOW_MSG);   /* deliberately not allowed below */
    {
        /* We run elevated: UIPI drops messages from the (non-elevated)
         * Explorer unless allowed, so the icon would never come back after
         * Explorer restarts and tray clicks could be lost. Only these two are
         * let through: WM_COMMAND must NOT be, or any unprivileged program
         * could post menu commands (exit, autostart, profile...) to us. Our
         * own menus send WM_COMMAND from inside this process, which UIPI
         * never blocks. */
        typedef BOOL (WINAPI *filter_fn)(HWND, UINT, DWORD, void *);
        filter_fn f = (filter_fn)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"),
                                                        "ChangeWindowMessageFilterEx");
        if (f) {
            f(g_wnd, g_taskbar_created, 1 /* MSGFLT_ALLOW */, NULL);
            f(g_wnd, WM_TRAY, 1, NULL);
        }
    }
    tray_add();
    tray_update();
    return 1;
}

/* Shows the window (tray, second start, menu "aç"). Whatever had the focus
 * before, it starts on the selected tab (see WM_ACTIVATE): ui_show can be
 * caused by a forged WM_TRAY. */
void ui_show(void) {
    theme_changed();                     /* a theme broadcast UIPI dropped (nothing if unchanged) */
    apply_view(1);                       /* texts first: no empty buttons in the first frame */
    g_last_focus = NULL;
    if (!IsIconic(g_wnd)) refit_window(0, 0, 0);
    ShowWindow(g_wnd, SW_SHOW);
    if (IsIconic(g_wnd)) {
        ShowWindow(g_wnd, SW_RESTORE);
        refit_window(0, 0, 0);
    }
    spinner_update();                    /* the ring turns from the first frame on */
    SetForegroundWindow(g_wnd);
    if (GetForegroundWindow() == g_wnd) SetFocus(ctl(ID_TAB0 + g_page)->hwnd);   /* already active: no WM_ACTIVATE */
    PostMessageW(g_wnd, WM_STATUS, 0, 0);
}

void ui_toggle(void) {
    if (IsWindowVisible(g_wnd) && !IsIconic(g_wnd) && GetForegroundWindow() == g_wnd)
        PostMessageW(g_wnd, WM_CLOSE, 0, 0);
    else
        ui_show();
}

void ui_refresh(void) {
    if (g_wnd) PostMessageW(g_wnd, WM_STATUS, 0, 0);
}

HWND ui_hwnd(void) {
    return g_wnd;
}

void ui_hide_report(void) {
    HWND r = g_rpt_wnd;
    if (!r || !IsWindowVisible(r)) return;
    /* never wait on the UI thread from another one (app_exit on the controller thread) */
    if (GetWindowThreadProcessId(r, NULL) == GetCurrentThreadId()) ShowWindow(r, SW_HIDE);
    else ShowWindowAsync(r, SW_HIDE);
}

int ui_window_in_use(void) {
    HWND w = g_wnd;
    return w && IsWindowVisible(w) && !IsIconic(w) && GetForegroundWindow() == w;
}

void ui_restore_after_update(int show) {
    if (g_ui_preview || !g_wnd) return;
    g_tray_tries = 0;
    tray_add();
    tray_update();
    if (show) ui_show();      /* the user had the window open for the click */
}

/* ---------- --ui-preview ---------- */
/* Developer tool: shows the window with mock state so the design can be
 * reviewed and screenshotted without administrator rights. Nothing here
 * touches the data folder, the registry, the network, the engine or the
 * tray; every action is stopped by the gates in do_click(), do_site_test()
 * and command().
 *
 *   TurkishDPI.exe --ui-preview <scenario> [options]
 *     --scale F            pin the scale (0.5 .. 4)
 *     --page status|details|settings
 *     --shot out.bmp       render off-screen, write the client area, exit
 *     --report             open the "Tanı raporu" window with a sample report
 *                          (with --shot: that window's client area is written)
 *     --focus N / --press N  draw control N as focused / pressed
 *     --workarea WxH       pretend the monitor's work area is W x H (tests the
 *                          fit and clamp of the window, also with --shot)
 *     --pv-answer MS       the mock controller (see pv_tick) finishes a queued
 *                          command after MS ms (default 600; -1: never, so the
 *                          counter never moves); --pv-first MS: the first one
 *                          takes MS instead; --pv-fail: finished but without
 *                          effect (a failed toggle)
 *     --churn N out.txt [--churn-hidden]
 *                          N status refreshes with only the engine counters
 *                          changing; writes how many control updates, paints
 *                          and tray calls they cost (what an idle minute costs)
 *     --sim-dpi-move out.txt  scripted WM_ENTERSIZEMOVE / WM_DPICHANGED /
 *                          WM_EXITSIZEMOVE / WM_DISPLAYCHANGE / minimize /
 *                          show sequence (use with --workarea); rects to out.txt
 *     --sim-focus out.txt  focus restore with a banner disabled while inactive
 *     --hc black|white|system  force the high-contrast palette (fixed tables or
 *                          GetSysColor); the user's theme is not touched
 *     --sim-hc prefix      capture normal, then high contrast switched on live,
 *                          then off again: prefix-0/-1/-2.bmp (with --hc colours)
 *     --sim-keys K,K out.txt  key presses through IsDialogMessage (TAB STAB SPACE
 *                          ENTER ESC LEFT RIGHT UP DOWN, P0-P2 page jumps), focus log
 *     --sim-pend out.txt   the pending feedback against the mock controller:
 *                          never answered, answered, failed, two clicks, repeat,
 *                          dropped, merged rescan
 *     --sim-motion out.txt the motion clock: switch knob, hidden mid-slide, reduced
 *                          motion, spinner repaints per second, spin-max, minimise
 *     --sim-paygate out.txt  the payment switch clicked (mouse, BM_CLICK) with a modal
 *                          confirmation box open: region, hit test, repaint
 *     --sim-menu out.txt   the tray menu opened from the preview, keys typed into
 *                          it (letters must do nothing; arrows + Enter work)
 *     --sim-unthemed       visual styles off for the preview process only (the
 *                          common controls draw as on Windows 7 Classic / HC)
 *     --pv-drop            the mock controller drops every post (ticket 0)
 *     --pv-ticket0 N       first ticket N+1, cmd_done N (try 4294967294: wrap)
 *     --theme dark|light|system  the colour theme (default dark, so shots are
 *                          reproducible; system = Windows' app mode, as the app)
 *     --reduced-motion     as if Windows' animations were off (still spinner arc)
 *     --full-motion        as if Windows' animations were on (whatever the system says)
 *     --no-cache           paint the page directly instead of through its static
 *                          layer (a shot must be byte-identical either way)
 *     --from S[,PAGE[,THEME[,SCALE]]]  with --shot: first render scenario S (on
 *                          that page / theme / scale) so the static layer is full,
 *                          then switch to the target through the normal paths
 *                          (status refresh, page, theme message, scale) and shoot:
 *                          compared with --no-cache it proves no stale pixels
 *     --race S2            with --shot: render the scenario, then let the state turn
 *                          into S2 and the static layer be repainted (as by a focus
 *                          border) before any status refresh, then the state back
 *                          to the scenario and a refresh, which finds the view
 *                          unchanged: the shot must still equal --no-cache
 *     --layout-report      print every text that does not fit its rectangle and
 *                          every pair of overlapping controls on the shown page
 *                          (stdout); exit code 2 if there is any, 0 if none
 * Sim outputs are UTF-8.
 * Nothing but --shot and the sims exits by itself; the other windows run until
 * closed. The real app never reads any of this. */
static void preview_action(const wchar_t *what) {
    EnterCriticalSection(&g_lock);
    _snwprintf(g_ui.site_result, 159, L"Önizleme: \"%ls\" çalıştırılmadı.", what);
    g_ui.site_result[159] = 0;
    LeaveCriticalSection(&g_lock);
    update_controls();
}

static void pv_state(state_kind_t k, const wchar_t *status, const wchar_t *detail) {
    g_ui.kind = k;
    _snwprintf(g_ui.status, 127, L"%ls", status);
    g_ui.status[127] = 0;
    _snwprintf(g_ui.detail, 159, L"%ls", detail);
    g_ui.detail[159] = 0;
}

static void pv_targets(int n, const wchar_t *const *names, const int *ok, const int *ms) {
    int sum = 0, cnt = 0;
    g_ui.ntargets = n;
    g_ui.nreq = n;
    for (int i = 0; i < n; i++) {
        _snwprintf(g_ui.target[i], 63, L"%ls", names[i]);
        g_ui.target[i][63] = 0;
        g_ui.target_ok[i] = ok ? ok[i] : -1;
        g_ui.target_ms[i] = ms ? ms[i] : -1;
        if (ok && ok[i] == 1 && ms && ms[i] > 0) { sum += ms[i]; cnt++; }
    }
    g_ui.avg_ms = cnt ? sum / cnt : -1;
}

/* Returns 0 for an unknown scenario. All values are mock data. */
static int preview_fill(const char *name) {
    static const wchar_t *t3[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com" };
    static const wchar_t *t8[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com",
                                   L"pastebin.com", L"imgur.com", L"cdn.discordapp.com",
                                   L"bir-cok-uzun-alt-alan-adi.ornek-site.com.tr", L"www.example.org" };
    static const int ok3[] = { 1, 1, 1 }, ms3[] = { 148, 162, 139 };
    static const int okp[] = { 1, 0, 1 }, msp[] = { 151, -1, 143 };
    static const int ok8[] = { 1, 1, 1, 1, 0, 1, 1, -1 };
    static const int ms8[] = { 148, 162, 139, 201, -1, 187, 1234, -1 };
    static const int unk[] = { -1, -1, -1 }, none[] = { 0, 0, 0 };

    ZeroMemory(&g_ui, sizeof(g_ui));
    g_ui.preset = 4;
    g_ui.dns = 4;
    g_ui.dns_ms = 42;
    g_ui.hybrid = 1;
    g_ui.n_block_ips = 1;
    g_ui.autostart = 1;
    g_ui.learned = 3;
    g_ui.scan_total = 10;
    wcscpy(g_ui.network, L"Ev Wi-Fi");
    g_auto = 1; g_preset = 4; g_paused = 0; g_payment_shown = 1;
    pv_targets(3, t3, ok3, ms3);
    g_ui.st_packets = 18432; g_ui.st_https = 812; g_ui.st_http = 37;
    g_ui.st_dns = 655; g_ui.st_excluded = 6;
    pv_state(ST_ACTIVE, L"Koruma aktif", L"SNI Parçalama + Sahte SNI (DNS)");

    if (!strcmp(name, "active")) {
        /* defaults above */
    } else if (!strcmp(name, "active-long")) {
        wcscpy(g_ui.network, L"Çok Uzun Bir Kablosuz Ağ Adı (5 GHz) – Misafir");
        pv_targets(8, t8, ok8, ms8);
        g_ui.nreq = 6;   /* the last two rows are the user's sites */
        g_ui.st_packets = 4294967295UL; g_ui.st_https = 123456789UL;
        g_ui.st_dns = 98765432UL; g_ui.st_excluded = 1234567UL;
        pv_state(ST_ACTIVE, L"Koruma aktif", L"Agresif SNI (DNS, 2x sahte paket)");
        g_ui.preset = 5; g_preset = 5;
        _snwprintf(g_ui.site_result, 159, L"%ls",
                   L"bir-cok-uzun-alt-alan-adi.ornek-site.com.tr açılıyor (1234 ms). Mevcut yöntem "
                   L"bu siteyi de açıyor, değişiklik gerekmedi.");
        g_ui.site_result[159] = 0;
    } else if (!strcmp(name, "partial")) {
        pv_targets(3, t3, okp, msp);
        pv_state(ST_PARTIAL, L"Kısmen aktif", L"Türkiye Standart (-5, TTL 5, DNS)");
        g_ui.preset = 0; g_preset = 0;
    } else if (!strcmp(name, "scanning") || !strcmp(name, "first-run")) {
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.scan_pos = 3;
        g_ui.st_packets = 0;
        if (name[0] == 'f') { g_ui.learned = 0; g_ui.dns_ms = 0; }
        pv_state(ST_SCANNING, L"Yöntem 3/10 deneniyor…", L"Auto-TTL (-5, DNS)");
    } else if (!strcmp(name, "standby")) {
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        pv_state(ST_STANDBY, L"Engel algılanmadı", L"Bekleme modunda – engel çıkarsa devreye girer");
    } else if (!strcmp(name, "paused")) {
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1; g_paused = 1;
        g_ui.st_packets = 0;
        pv_state(ST_PAUSED, L"Duraklatıldı", L"Açmak için düğmeye basın");
    } else if (!strcmp(name, "offline")) {
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.network[0] = 0;
        g_ui.st_packets = 0;
        pv_state(ST_OFFLINE, L"İnternet bağlantısı yok", L"Bağlantı gelince otomatik başlayacak");
    } else if (!strcmp(name, "captive") || !strcmp(name, "clock")) {
        /* offline with the network-kind note (netgate.h) */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        wcscpy(g_ui.network, L"Kafe Wi-Fi");
        if (name[1] == 'a') {
            g_ui.net_note = NOTE_CAPTIVE;
            pv_state(ST_OFFLINE, L"Ağa giriş gerekiyor", L"Ağın giriş sayfasını açın; ardından otomatik başlayacak");
        } else {
            g_ui.net_note = NOTE_CLOCK;
            pv_state(ST_OFFLINE, L"Bilgisayarın saati yanlış olabilir",
                     L"Saati düzeltin; bağlantı gelince otomatik başlayacak");
        }
    } else if (!strcmp(name, "managed")) {
        /* a school / company network that inspects connections (netgate.h) */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        wcscpy(g_ui.network, L"Okul-Ogrenci");
        pv_state(ST_MANAGED, L"Bu ağda kapalı",
                 L"Okul ya da kurum ağı bağlantıları denetliyor olabilir. TurkishDPI bu ağda kapalı kalır.");
    } else if (!strcmp(name, "error-driver")) {
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1; g_ui.driver_err = 2;
        g_ui.st_packets = 0;
        pv_state(ST_ERROR, L"Sürücü başlatılamadı (2)",
                 L"WinDivert64.sys bulunamadı. Zip'teki tüm dosyaları TurkishDPI.exe ile aynı "
                 L"klasöre çıkarın; dosya oradaysa antivirüs karantinasına bakın.");
    } else if (!strcmp(name, "error-av")) {
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1; g_ui.driver_err = 1275;
        g_ui.st_packets = 0;
        pv_state(ST_ERROR, L"Sürücü başlatılamadı (1275)",
                 L"Sürücü bir güvenlik yazılımı tarafından engellendi (ör. Kaspersky).");
    } else if (!strcmp(name, "error-engine")) {
        /* an app-defined start error (ENGINE_ERR_IMAGE): no retry offered */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1; g_ui.app_err = 2;
        g_ui.st_packets = 0;
        pv_state(ST_ERROR, L"Motor başlatılamadı",
                 L"Motor başlatılmadı: başlatılan dosya çalışan TurkishDPI.exe değildi (güvenlik "
                 L"denetimi). TurkishDPI'ı kapatıp yeniden açın.");
    } else if (!strcmp(name, "error-noprofile")) {
        pv_targets(3, t3, none, NULL);
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        pv_state(ST_ERROR, L"Çalışan yöntem bulunamadı", L"Engel bu ağda aşılamadı; biraz sonra Yeniden dene'ye basın.");
    } else if (!strcmp(name, "banner-update")) {
        wcscpy(g_ui.update_tag, L"v2.0.2");
    } else if (!strcmp(name, "banner-updating")) {
        wcscpy(g_ui.update_tag, L"v2.0.2");
        g_ui.update_state = 1;
    } else if (!strcmp(name, "banner-update-failed")) {
        wcscpy(g_ui.update_tag, L"v2.0.2");
        g_ui.update_state = UPD_UI_FAILED;
        wcscpy(g_ui.update_why, L"Güncelleme indirilemedi");
    } else if (!strcmp(name, "banner-update-rolledback")) {
        wcscpy(g_ui.update_tag, L"v2.1.1");
        g_ui.update_state = UPD_UI_FAILED;
        wcscpy(g_ui.update_why, L"v2.1.1 açılmadı; eski sürüme dönüldü");
    } else if (!strcmp(name, "banner-update-staged")) {
        wcscpy(g_ui.update_tag, L"v2.1.1");
        g_ui.update_state = UPD_UI_STAGED;
    } else if (!strcmp(name, "banner-update-checking")) {
        wcscpy(g_ui.update_tag, L"-");
        g_ui.update_state = UPD_UI_BUSY;
    } else if (!strcmp(name, "updated")) {
        /* after an automatic update: the settings line says so */
        wcscpy(g_ui.updated_from, L"2.0.2");
        g_ui.update_checked = 1796220000;   /* 2026-12-02 (a fixed time: reproducible shots) */
    } else if (!strcmp(name, "autoupdate-off")) {
        g_auto_update = 0;
        wcscpy(g_ui.update_tag, L"v2.1.1");
        g_ui.update_state = UPD_UI_OFFER;
    } else if (!strcmp(name, "banner-proxy")) {
        g_ui.proxy_broken = 1;
    } else if (!strcmp(name, "banner-rival")) {
        wcscpy(g_ui.rival, L"GoodbyeDPI");
    } else if (!strcmp(name, "banner-multi")) {
        wcscpy(g_ui.update_tag, L"v2.0.2");
        g_ui.proxy_broken = 1;
        wcscpy(g_ui.rival, L"GoodbyeDPI");
    } else if (!strcmp(name, "manual")) {
        g_auto = 0; g_preset = 7; g_ui.preset = 7;
        pv_state(ST_ACTIVE, L"Koruma aktif", L"Superonline (-9)");
    } else if (!strcmp(name, "payment-off")) {
        g_payment_shown = 0;
    } else if (!strcmp(name, "conflict")) {
        /* quiet start held by a conflicting service: the texts app.c sets
         * (CONFLICT_STATUS / CONFLICT_DETAIL) while its question is open */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        g_ui.scan_total = 0;
        pv_state(ST_STARTING, L"Çakışan hizmet bulundu", L"Açılan soruyu yanıtlayın; koruma ondan sonra başlar");
    } else if (!strcmp(name, "autostart-unknown")) {
        g_ui.autostart = -1;   /* the controller has not asked Task Scheduler yet */
    } else {
        return 0;
    }
    return 1;
}

/* Writes the client area as a top-down 32-bit BMP (no GDI+ codecs). */
static int preview_capture(HWND h, const char *path) {
    RECT cr;
    BITMAPINFO bi;
    BITMAPFILEHEADER fh;
    void *bits = NULL;
    HDC sdc, mem;
    HBITMAP bmp, old;
    FILE *f;
    int ok = 0, w, hh;

    GetClientRect(h, &cr);
    w = cr.right;
    hh = cr.bottom;
    if (w <= 0 || hh <= 0) return 0;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -hh;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    sdc = GetDC(NULL);
    mem = CreateCompatibleDC(sdc);
    bmp = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, sdc);
    if (!mem || !bmp) {
        if (mem) DeleteDC(mem);
        if (bmp) DeleteObject(bmp);
        return 0;
    }
    old = SelectObject(mem, bmp);
    if (!PrintWindow(h, mem, 1 /* PW_CLIENTONLY */)) {
        ok = 0;
    } else if (!path) {
        ok = 1;                         /* rendered, nothing written (--from, --layout-report) */
    } else {
        GdiFlush();
        ZeroMemory(&fh, sizeof(fh));
        fh.bfType = 0x4D42;
        fh.bfOffBits = sizeof(fh) + sizeof(bi.bmiHeader);
        fh.bfSize = fh.bfOffBits + (DWORD)w * (DWORD)hh * 4;
        f = fopen(path, "wb");
        if (f) {
            ok = fwrite(&fh, sizeof(fh), 1, f) == 1 &&
                 fwrite(&bi.bmiHeader, sizeof(bi.bmiHeader), 1, f) == 1 &&
                 fwrite(bits, (size_t)w * hh * 4, 1, f) == 1;
            ok = (fclose(f) == 0) && ok;
        }
    }
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    return ok;
}

/* ---- mock controller: what the real controller thread does for the clicks that
 * are answered later (commands popped in order, an effect, cmd_done bumped) ---- */
static int g_pv_answer = 600, g_pv_first = -2, g_pv_fail, g_pv_drop;
typedef struct { LONG cmd, arg; DWORD at; unsigned ticket; } pv_cmd_t;
static pv_cmd_t g_pv_q[16];
static int g_pv_n, g_pv_done_n;
static DWORD g_pv_last;
static unsigned g_pv_ticket;   /* the last ticket issued; --pv-ticket0 starts it near the wrap */

/* Issues tickets the way the controller's queue does: 0 when dropped (full
 * queue, or --pv-drop), +1 per queued entry (0 is skipped on wrap), and a
 * rescan merged into a rescan that is still queued gets that entry's ticket. */
static unsigned pv_post(LONG cmd, LONG arg) {
    if (g_pv_drop || g_pv_n >= 16) return 0;
    if (cmd == CMD_RESCAN && g_pv_n > 0 && g_pv_q[g_pv_n - 1].cmd == CMD_RESCAN)
        return g_pv_q[g_pv_n - 1].ticket;
    if (++g_pv_ticket == 0) g_pv_ticket = 1;
    g_pv_q[g_pv_n].cmd = cmd;
    g_pv_q[g_pv_n].arg = arg;
    g_pv_q[g_pv_n].at = GetTickCount();
    g_pv_q[g_pv_n].ticket = g_pv_ticket;
    g_pv_n++;
    return g_pv_ticket;
}

static void pv_tick(void) {
    DWORD now = GetTickCount(), from;
    int need = g_pv_done_n == 0 && g_pv_first != -2 ? g_pv_first : g_pv_answer;
    pv_cmd_t c;
    if (need < 0 || g_pv_n == 0) return;
    from = g_pv_q[0].at > g_pv_last ? g_pv_q[0].at : g_pv_last;
    if ((int)(now - from) < need) return;
    c = g_pv_q[0];
    memmove(&g_pv_q[0], &g_pv_q[1], sizeof(g_pv_q[0]) * (size_t)(--g_pv_n));
    g_pv_last = now;
    g_pv_done_n++;
    if (!g_pv_fail) {
        if (c.cmd == CMD_AUTO) g_auto = 1;
        else if (c.cmd == CMD_SELECT) g_auto = 0;
    }
    EnterCriticalSection(&g_lock);
    if (!g_pv_fail) {
        if (c.cmd == CMD_AUTOSTART) g_ui.autostart = c.arg != 0;
        else if (c.cmd == CMD_UPDATE || c.cmd == CMD_UPDATE_CHECK) g_ui.update_state = UPD_UI_BUSY;
        else if (c.cmd == CMD_AUTOUPDATE) g_auto_update = c.arg != 0;
    } else if (c.cmd == CMD_UPDATE || c.cmd == CMD_UPDATE_CHECK) {
        g_ui.update_state = UPD_UI_FAILED;
        wcscpy(g_ui.update_why, L"Güncelleme indirilemedi");
    }
    g_ui.cmd_done = c.ticket;      /* finished, effects written first */
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

/* --churn N: what does an idle minute cost? Sends N status refreshes the way
 * the controller does (the engine counters change, nothing shown changes
 * except them), lets every paint run, writes the counters to <out>. With
 * "hidden" the window is hidden first (tray only). */
static void pump(void) {
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

static int preview_churn(int n, int hidden, const char *out) {
    FILE *f;
    ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
    pump();
    if (hidden) ShowWindow(g_wnd, SW_HIDE);
    pump();
    g_cnt_status = g_cnt_ctl = g_cnt_paint = g_cnt_item = g_cnt_a11y = g_cnt_tray = 0;
    for (int i = 0; i < n; i++) {
        EnterCriticalSection(&g_lock);
        g_ui.st_packets += 7;
        g_ui.st_https += 1;
        LeaveCriticalSection(&g_lock);
        ui_refresh();
        pump();
    }
    f = fopen(out, "wb");
    if (!f) return 4;
    fprintf(f, "refreshes=%d status_msgs=%lu update_controls=%lu a11y_update=%lu parent_paints=%lu "
               "button_draws=%lu tray_modify=%lu\n",
            n, g_cnt_status, g_cnt_ctl, g_cnt_a11y, g_cnt_paint, g_cnt_item, g_cnt_tray);
    return fclose(f) == 0 ? 0 : 4;
}

static void sim_rect(FILE *f, const char *tag) {
    RECT r;
    GetWindowRect(g_wnd, &r);
    fprintf(f, "%-44s rect %5ld,%-5ld %4ldx%-4ld scale %.2f\n", tag, r.left, r.top, r.right - r.left,
            r.bottom - r.top, g_scale);
}

/* --sim-dpi-move: the messages a drag from a 96-dpi monitor to a 144-dpi one
 * produces, in the order Windows sends them, then what the other fit triggers
 * do. Run with --workarea; the "monitor" has that work area and g_sim_dpi. */
static int preview_sim_dpi(const char *out) {
    FILE *f = fopen(out, "wb");
    RECT sug;
    int fw, fh, w, h;
    if (!f) return 4;
    ui_show();
    pump();
    sim_rect(f, "start (96 dpi)");
    SendMessageW(g_wnd, WM_ENTERSIZEMOVE, 0, 0);
    g_sim_dpi = 144;
    frame_size(144, &fw, &fh);
    w = 600 + fw;
    h = 780 + fh;
    sug.left = g_force_wa_w - 150;      /* half off the right edge, where the cursor put it */
    sug.top = 300;
    sug.right = sug.left + w;
    sug.bottom = sug.top + h;
    fprintf(f, "suggested by Windows (144 dpi)               rect %5ld,%-5ld %4ldx%-4ld\n", sug.left, sug.top,
            sug.right - sug.left, sug.bottom - sug.top);
    SendMessageW(g_wnd, WM_DPICHANGED, MAKEWPARAM(144, 144), (LPARAM)&sug);
    pump();
    sim_rect(f, "during the drag, after WM_DPICHANGED");
    SendMessageW(g_wnd, WM_EXITSIZEMOVE, 0, 0);
    pump();
    sim_rect(f, "after WM_EXITSIZEMOVE (fit, clamp)");
    g_force_wa_w = 1920;
    g_force_wa_h = 1080;
    SendMessageW(g_wnd, WM_DISPLAYCHANGE, 0, 0);
    pump();
    sim_rect(f, "work area 1920x1080 (scale goes up)");
    SetWindowPos(g_wnd, NULL, 1750, 300, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(g_wnd, SW_HIDE);
    pump();
    ui_show();
    pump();
    sim_rect(f, "placed half off-screen, hidden, shown");
    SetWindowPos(g_wnd, NULL, 5000, 300, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(g_wnd, SW_HIDE);
    pump();
    ui_show();
    pump();
    sim_rect(f, "caption on no screen, hidden, shown");
    ShowWindow(g_wnd, SW_MINIMIZE);
    pump();
    g_force_wa_w = 1366;
    g_force_wa_h = 708;
    ShowWindow(g_wnd, SW_RESTORE);
    pump();
    sim_rect(f, "work area 1366x708 while minimized, restored");
    /* the user drops the window half across the right edge (onto a second
     * monitor of the same DPI): it stays where it was dropped */
    g_force_wa_w = 1920;
    g_force_wa_h = 1080;
    SendMessageW(g_wnd, WM_DISPLAYCHANGE, 0, 0);
    pump();
    sim_rect(f, "work area 1920x1080");
    SendMessageW(g_wnd, WM_ENTERSIZEMOVE, 0, 0);
    SetWindowPos(g_wnd, NULL, 1700, 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(g_wnd, WM_EXITSIZEMOVE, 0, 0);
    pump();
    sim_rect(f, "dropped across the edge, same dpi (stays)");
    g_force_wa_h = 1040;                /* taskbar shown again (auto-hide) */
    SendMessageW(g_wnd, WM_SETTINGCHANGE, SPI_SETWORKAREA, 0);
    pump();
    sim_rect(f, "work area 1920x1040, was not inside (stays)");
    SendMessageW(g_wnd, WM_ENTERSIZEMOVE, 0, 0);
    SetWindowPos(g_wnd, NULL, 600, 1040 - 20 - (S(BASE_H) + 60), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(g_wnd, WM_EXITSIZEMOVE, 0, 0);
    pump();
    sim_rect(f, "moved fully inside near the bottom");
    g_force_wa_h = 960;                 /* the taskbar grows: the window no longer fits */
    SendMessageW(g_wnd, WM_SETTINGCHANGE, SPI_SETWORKAREA, 0);
    pump();
    sim_rect(f, "work area 1920x960, was inside (pulled in)");
    return fclose(f) == 0 ? 0 : 4;
}

/* The sim outputs are UTF-8: fprintf("%ls") converts through the C locale,
 * which cuts every non-ASCII character. */
static const char *u8(const wchar_t *w, char *buf, int n) {
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, n, NULL, NULL) <= 0) buf[0] = 0;
    buf[n - 1] = 0;
    return buf;
}

/* --sim-focus: the focus was on the update banner when the window went
 * inactive; the click that took its action away came meanwhile (the banner
 * button is hidden now, the notice is painted); the window is activated
 * again. */
static int preview_sim_focus(const char *out) {
    FILE *f = fopen(out, "wb");
    wchar_t t[200];
    char a[600];
    HWND fh;
    if (!f) return 4;
    ui_show();
    pump();
    SetFocus(ctl(ID_BANNER)->hwnd);
    fh = GetFocus();
    GetWindowTextW(fh, t, 200);
    fprintf(f, "focus before: '%s' enabled=%d\n", u8(t, a, 600), IsWindowEnabled(fh) != 0);
    SendMessageW(g_wnd, WM_ACTIVATE, WA_INACTIVE, 0);
    SetFocus(NULL);
    do_click(ID_BANNER);
    pump();
    SetFocus(NULL);                       /* inactive window: nothing has the focus */
    fprintf(f, "banner now enabled=%d visible=%d, focus=%p\n", IsWindowEnabled(ctl(ID_BANNER)->hwnd) != 0,
            IsWindowVisible(ctl(ID_BANNER)->hwnd) != 0, (void *)GetFocus());
    GetWindowTextW(g_a11y[A_BANNER], t, 200);
    fprintf(f, "notice text for screen readers: '%s'\n", u8(t, a, 600));
    SendMessageW(g_wnd, WM_ACTIVATE, WA_ACTIVE, 0);
    fh = GetFocus();
    t[0] = 0;
    if (fh) GetWindowTextW(fh, t, 200);
    fprintf(f, "focus after activation: %p '%s'\n", (void *)fh, u8(t, a, 600));
    fprintf(f, "announcements: %lu asked, %lu raised to a listening client, last '%s'\n", g_cnt_say, g_cnt_raised,
            u8(g_last_said, a, 600));
    {
        BOOL reader = FALSE;
        SystemParametersInfoW(SPI_GETSCREENREADER, 0, &reader, 0);
        fprintf(f, "screen reader flag=%d, uiautomationcore.dll loaded=%d, oleaut32.dll loaded=%d\n", reader != 0,
                GetModuleHandleW(L"uiautomationcore.dll") != NULL, GetModuleHandleW(L"oleaut32.dll") != NULL);
    }
    /* the focus rule (traypolicy.h): re-activation keeps the last focus, a
     * window shown by ui_show (tray, second start) or after being hidden
     * starts on the selected tab */
    {
        static const struct { const char *how; int hide; } cases[] = {
            { "re-activated (Alt+Tab)", 0 }, { "hidden, then ui_show", 1 }, { "visible, ui_show (tray)", 2 },
        };
        for (int i = 0; i < 3; i++) {
            SetFocus(ctl(ID_POWER)->hwnd);   /* "Duraklat" */
            SendMessageW(g_wnd, WM_ACTIVATE, WA_INACTIVE, 0);
            if (cases[i].hide == 1) ShowWindow(g_wnd, SW_HIDE);
            SetFocus(NULL);
            if (cases[i].hide == 0) SendMessageW(g_wnd, WM_ACTIVATE, WA_ACTIVE, 0);
            else { ui_show(); SendMessageW(g_wnd, WM_ACTIVATE, WA_ACTIVE, 0); }
            pump();
            fh = GetFocus();
            t[0] = 0;
            if (fh) GetWindowTextW(fh, t, 200);
            fprintf(f, "focus on 'Duraklat', %-24s -> '%s'\n", cases[i].how, u8(t, a, 600));
        }
    }
    return fclose(f) == 0 ? 0 : 4;
}

/* message pump that routes keys like the real loop (IsDialogMessage) */
static void pump_dlg(void) {
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
        if (!g_wnd || !IsDialogMessageW(g_wnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
}

static void sim_wait(DWORD ms) {
    DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < ms) {
        MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
        pump_dlg();
    }
}

/* one line: which control has the focus and what the controls say */
static void sim_focus_line(FILE *f, const char *key) {
    HWND fh = GetFocus();
    wchar_t t[200], cls[32];
    char a[600];
    int id = fh ? GetDlgCtrlID(fh) : 0;
    t[0] = cls[0] = 0;
    if (fh) { GetWindowTextW(fh, t, 200); GetClassNameW(fh, cls, 32); }
    if (fh == g_edit) wcscpy(t, L"(site box)");
    fprintf(f, "%-6s page=%d focus id=%-4d %-7s visible=%d check=%d '%s'\n", key, g_page, id,
            cls[0] == L'B' ? "button" : cls[0] == L'E' ? "edit" : cls[0] ? "other" : "none",
            fh ? IsWindowVisible(fh) != 0 : 0, fh && cls[0] == L'B' ? (int)SendMessageW(fh, BM_GETCHECK, 0, 0) : -1,
            u8(t, a, 600));
}

/* --sim-keys K1,K2,... out.txt: presses keys in the window the way the user
 * would (WM_KEYDOWN / WM_KEYUP to the focused control, through
 * IsDialogMessage; Shift via the thread's keyboard state) and logs where the
 * focus is after each. Keys: TAB STAB SPACE ENTER ESC LEFT RIGHT UP DOWN, or
 * a page jump P0/P1/P2 (no key: show_page, for walking each page). */
static int preview_sim_keys(const char *keys, const char *out) {
    FILE *f = fopen(out, "wb");
    char list[1000], *k, *next;
    if (!f) return 4;
    ui_show();
    pump_dlg();
    SetFocus(ctl(ID_TAB0 + g_page)->hwnd);
    pump_dlg();
    sim_focus_line(f, "start");
    _snprintf(list, 999, "%s", keys);
    list[999] = 0;
    for (k = list; k && *k; k = next) {
        UINT vk = 0;
        int shift = 0, rep = 0;
        BYTE ks[256];
        HWND to;
        wchar_t before[160];
        next = strchr(k, ',');
        if (next) *next++ = 0;
        if (!strcmp(k, "HOVER")) {
            /* 30 mouse moves over the focused control: what do they cost? */
            HWND fc = GetFocus();
            unsigned long p0 = g_cnt_paint, i0 = g_cnt_item;
            for (int m = 0; m < 30 && fc; m++) {
                PostMessageW(fc, WM_MOUSEMOVE, 0, MAKELPARAM(10 + m, 10));
                pump_dlg();
            }
            UpdateWindow(g_wnd);
            fprintf(f, "%-6s parent paints %lu, control draws %lu\n", k, g_cnt_paint - p0, g_cnt_item - i0);
            continue;
        }
        if (k[0] == 'P' && k[1] >= '0' && k[1] <= '2') {
            show_page(k[1] - '0');
            SetFocus(ctl(ID_TAB0 + g_page)->hwnd);
            pump_dlg();
            sim_focus_line(f, k);
            continue;
        }
        if (!strcmp(k, "TAB")) vk = VK_TAB;
        else if (!strcmp(k, "STAB")) { vk = VK_TAB; shift = 1; }
        else if (!strcmp(k, "SPACE")) vk = VK_SPACE;
        else if (!strcmp(k, "ENTER")) vk = VK_RETURN;
        else if (!strcmp(k, "ESC")) vk = VK_ESCAPE;
        else if (!strcmp(k, "LEFT")) vk = VK_LEFT;
        else if (!strcmp(k, "RIGHT")) vk = VK_RIGHT;
        else if (!strcmp(k, "UP")) vk = VK_UP;
        else if (!strcmp(k, "DOWN")) vk = VK_DOWN;
        else if (!strcmp(k, "RENTER")) { vk = VK_RETURN; rep = 1; }   /* auto-repeat only: the key went */
        else if (!strcmp(k, "RSPACE")) { vk = VK_SPACE; rep = 1; }    /* down in another program */
        else { fclose(f); return 2; }
        GetKeyboardState(ks);
        ks[VK_SHIFT] = shift ? 0x80 : 0;
        SetKeyboardState(ks);
        to = GetFocus() ? GetFocus() : g_wnd;
        EnterCriticalSection(&g_lock);
        _snwprintf(before, 159, L"%ls", g_ui.site_result);
        LeaveCriticalSection(&g_lock);
        before[159] = 0;
        if (rep) {
            /* three repeats (lParam bit 30 set), then the key-up */
            for (int r = 0; r < 3; r++) {
                PostMessageW(to, WM_KEYDOWN, vk, 0x40000001);
                PostMessageW(to, WM_CHAR, vk == VK_SPACE ? L' ' : L'\r', 0x40000001);
            }
        } else {
            PostMessageW(to, WM_KEYDOWN, vk, 1);
            if (vk == VK_SPACE) PostMessageW(to, WM_CHAR, L' ', 1);
            if (vk == VK_RETURN) PostMessageW(to, WM_CHAR, L'\r', 1);
            if (vk == VK_ESCAPE) PostMessageW(to, WM_CHAR, 27, 1);
        }
        PostMessageW(to, WM_KEYUP, vk, 0xC0000001);
        pump_dlg();
        ks[VK_SHIFT] = 0;
        SetKeyboardState(ks);
        if (!IsWindow(g_wnd) || !IsWindowVisible(g_wnd)) { fprintf(f, "%-6s window closed\n", k); break; }
        sim_focus_line(f, k);
        EnterCriticalSection(&g_lock);
        if (wcscmp(before, g_ui.site_result)) {   /* preview_action: a control was activated */
            char a[600];
            fprintf(f, "       activated: %s\n", u8(g_ui.site_result, a, 600));
        }
        LeaveCriticalSection(&g_lock);
    }
    return fclose(f) == 0 ? 0 : 4;
}

/* --sim-pend out.txt: the clicks answered later, against the mock controller
 * (tickets): never answered, answered, failed, two quick clicks on two
 * switches, a repeat click while pending, a dropped post, a merged rescan.
 * Logs what the switches show, whether they are pending, cmd_done. */
static void sim_pend_line(FILE *f, const char *what) {
    ui_state_t st;
    snapshot(&st);
    fprintf(f, "%-34s start: shown=%d check=%d pend=%d(t%u) real=%d | auto: shown=%d check=%d pend=%d(t%u) real=%d"
               " | cmd_done=%u issued=%u queued=%d\n", what,
            ui_autostart(), (int)SendMessageW(ctl(ID_T_START)->hwnd, BM_GETCHECK, 0, 0), g_pend_start.on,
            g_pend_start.ticket, autostart_real(),
            ui_auto(), (int)SendMessageW(ctl(ID_T_AUTO)->hwnd, BM_GETCHECK, 0, 0), g_pend_auto.on,
            g_pend_auto.ticket, g_auto != 0, st.cmd_done, g_pv_ticket, g_pv_n);
}

static int preview_sim_pend(const char *out) {
    FILE *f = fopen(out, "wb");
    unsigned t1, t2;
    if (!f) return 4;
    SetTimer(g_wnd, TIMER_PV, 100, NULL);
    ui_show();
    sim_wait(200);
    sim_pend_line(f, "start");
    /* 1. never answered, counter never moved: shown until PEND_MS */
    g_pv_answer = -1;
    do_click(ID_T_START);
    sim_pend_line(f, "1 never answered: click");
    sim_wait(PEND_MS - 1000);
    sim_pend_line(f, "1 ... after 9 s");
    sim_wait(1800);
    sim_pend_line(f, "1 ... after 10.8 s (fallback)");
    /* the mock now answers the queued command (the counter moves) */
    g_pv_answer = 600;
    sim_wait(900);
    sim_pend_line(f, "1 late answer arrives");
    /* 2. answered */
    do_click(ID_T_START);
    sim_pend_line(f, "2 answered: click");
    do_click(ID_T_START);
    sim_pend_line(f, "2 repeat click while pending");
    sim_wait(900);
    sim_pend_line(f, "2 after 0.9 s");
    /* 3. failed: finished without effect */
    g_pv_fail = 1;
    do_click(ID_T_START);
    sim_pend_line(f, "3 failed: click");
    sim_wait(900);
    sim_pend_line(f, "3 after 0.9 s (back to real)");
    g_pv_fail = 0;
    /* 4. two quick clicks on two switches: answered one after the other */
    do_click(ID_T_START);
    do_click(ID_T_AUTO);
    sim_pend_line(f, "4 two clicks");
    sim_wait(800);
    sim_pend_line(f, "4 after 0.8 s (first answered)");
    sim_wait(700);
    sim_pend_line(f, "4 after 1.5 s (both answered)");
    /* 5. dropped post: no pending item */
    g_pv_drop = 1;
    do_click(ID_T_START);
    sim_pend_line(f, "5 dropped: click");
    g_pv_drop = 0;
    /* 6. merged rescan gets the queued entry's ticket */
    g_pv_answer = -1;
    t1 = ui_post(CMD_RESCAN, 0);
    t2 = ui_post(CMD_RESCAN, 0);
    fprintf(f, "6 two rescans: tickets %u and %u (%s)\n", t1, t2, t1 == t2 ? "merged" : "NOT merged");
    return fclose(f) == 0 ? 0 : 4;
}

/* --sim-menu out.txt: opens the tray menu from the preview window (the same
 * tray_menu_at) and types into it from a thread timer that runs inside the
 * menu loop: keys go to the menu window like typed keys. Each run logs the
 * command the menu sent (none = 0) and whether the menu was still open after
 * the keys (then it is closed with EndMenu). One run without the letter
 * filter shows what the filter prevents. */
static const char *g_sm_keys;         /* comma separated: d, c (ç), ENTER, DOWN, ESC */
static int g_sm_still_open;

static BOOL CALLBACK sm_find_menu(HWND w, LPARAM lp) {
    wchar_t cls[16];
    if (GetClassNameW(w, cls, 16) && !wcscmp(cls, L"#32768") && IsWindowVisible(w)) { *(HWND *)lp = w; return FALSE; }
    return TRUE;
}

static void CALLBACK sm_timer(HWND h, UINT msg, UINT_PTR id, DWORD t) {
    HWND pop = NULL;
    char key[16];
    const char *e;
    size_t n;
    (void)h; (void)msg; (void)t;
    EnumThreadWindows(GetCurrentThreadId(), sm_find_menu, (LPARAM)&pop);
    if (!g_sm_keys) { KillTimer(NULL, id); return; }
    if (!*g_sm_keys) {                  /* all keys typed: close what is left */
        if (pop) { g_sm_still_open = 1; EndMenu(); }
        g_sm_keys = NULL;
        KillTimer(NULL, id);
        return;
    }
    if (!pop) return;                   /* not open (yet) */
    e = strchr(g_sm_keys, ',');
    n = e ? (size_t)(e - g_sm_keys) : strlen(g_sm_keys);
    if (n > 15) n = 15;
    memcpy(key, g_sm_keys, n);
    key[n] = 0;
    g_sm_keys += n + (e ? 1 : 0);
    if (!strcmp(key, "ENTER")) { PostMessageW(pop, WM_KEYDOWN, VK_RETURN, 1); PostMessageW(pop, WM_KEYUP, VK_RETURN, 0xC0000001); }
    else if (!strcmp(key, "DOWN")) { PostMessageW(pop, WM_KEYDOWN, VK_DOWN, 1); PostMessageW(pop, WM_KEYUP, VK_DOWN, 0xC0000001); }
    else if (!strcmp(key, "ESC")) { PostMessageW(pop, WM_KEYDOWN, VK_ESCAPE, 1); PostMessageW(pop, WM_KEYUP, VK_ESCAPE, 0xC0000001); }
    else if (!strcmp(key, "c")) PostMessageW(pop, WM_CHAR, 0x00E7, 1);   /* ç */
    else PostMessageW(pop, WM_CHAR, (WPARAM)(unsigned char)key[0], 1);
}

static int preview_sim_menu(const char *out) {
    static const struct { const char *keys; int nofilter; } runs[] = {
        { "d", 0 }, { "c", 0 }, { "y", 0 }, { "ENTER", 0 }, { "d,c,ENTER", 0 },
        { "DOWN,ENTER", 0 }, { "DOWN,DOWN,ENTER", 0 }, { "DOWN,DOWN,DOWN,ENTER", 0 },
        { "c", 1 }, { "d", 1 },
    };
    FILE *f = fopen(out, "wb");
    RECT r;
    if (!f) return 4;
    ui_show();
    pump();
    GetWindowRect(g_wnd, &r);
    g_pv_menu_record = 1;
    for (size_t i = 0; i < sizeof(runs) / sizeof(runs[0]); i++) {
        g_pv_menu_cmd = 0;
        g_sm_still_open = 0;
        g_sm_keys = runs[i].keys;
        g_pv_menu_nofilter = runs[i].nofilter;
        SetTimer(NULL, 0, 150, sm_timer);
        tray_menu_at(r.left + 60, r.top + 300);   /* returns when the menu closes */
        pump();
        fprintf(f, "%-26s filter=%-3s command=%-5d%-14s menu still open after the keys=%d\n", runs[i].keys,
                runs[i].nofilter ? "off" : "on", g_pv_menu_cmd,
                g_pv_menu_cmd == IDM_EXIT ? " (Çıkış)" : g_pv_menu_cmd == IDM_PAUSE ? " (Duraklat)" :
                g_pv_menu_cmd == IDM_RESCAN ? " (Yeniden)" : g_pv_menu_cmd == IDM_SHOW ? " (aç)" : "",
                g_sm_still_open);
    }
    g_pv_menu_nofilter = 0;
    g_pv_menu_record = 0;
    return fclose(f) == 0 ? 0 : 4;
}

/* --sim-paygate out.txt: the payment switch is clicked (mouse down/up, then
 * BM_CLICK as UI Automation's Invoke/Toggle does) while protection is on, so
 * a modal confirmation box opens. While the box is open a thread timer looks
 * at the switch - window region, hit test at its centre, visible - and
 * answers "Hayır"; afterwards: region, pending repaint, a paint. */
static int g_pg_seen, g_pg_rgn, g_pg_hit, g_pg_vis;

static BOOL CALLBACK pg_find_box(HWND w, LPARAM lp) {
    wchar_t cls[16];
    if (GetClassNameW(w, cls, 16) && !wcscmp(cls, L"#32770") && IsWindowVisible(w)) { *(HWND *)lp = w; return FALSE; }
    return TRUE;
}

static void CALLBACK pg_timer(HWND h, UINT msg, UINT_PTR id, DWORD t) {
    HWND box = NULL, sw = ctl(ID_T_PAY)->hwnd;
    RECT r;
    POINT pt;
    HRGN rg = CreateRectRgn(0, 0, 0, 0);
    (void)h; (void)msg; (void)t;
    EnumThreadWindows(GetCurrentThreadId(), pg_find_box, (LPARAM)&box);
    if (!box) { DeleteObject(rg); return; }
    g_pg_seen = 1;
    g_pg_rgn = rg ? GetWindowRgn(sw, rg) : -1;      /* ERROR (0) = no region set */
    GetClientRect(sw, &r);
    pt.x = r.right / 2; pt.y = r.bottom / 2;
    MapWindowPoints(sw, g_wnd, &pt, 1);
    g_pg_hit = ChildWindowFromPointEx(g_wnd, pt, CWP_SKIPINVISIBLE) == sw;
    g_pg_vis = IsWindowVisible(sw) != 0;
    if (rg) DeleteObject(rg);
    KillTimer(NULL, id);
    PostMessageW(box, WM_COMMAND, IDNO, 0);           /* "Hayır" */
}

static int preview_sim_paygate(const char *out) {
    static const char *how[] = { "mouse click", "BM_CLICK (UIA Invoke/Toggle)" };
    FILE *f = fopen(out, "wb");
    HWND sw;
    if (!f) return 4;
    g_pv_paygate = 1;
    show_page(PG_SETTINGS);
    ui_show();
    pump();
    sw = ctl(ID_T_PAY)->hwnd;
    for (int i = 0; i < 2; i++) {
        RECT ur, r;
        unsigned long d0;
        HRGN rg = CreateRectRgn(0, 0, 0, 0);
        int rgn_after, pending;
        g_pg_seen = g_pg_rgn = g_pg_hit = g_pg_vis = 0;
        SetTimer(NULL, 0, 200, pg_timer);
        GetClientRect(sw, &r);
        if (i == 0) {
            PostMessageW(sw, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(r.right / 2, r.bottom / 2));
            PostMessageW(sw, WM_LBUTTONUP, 0, MAKELPARAM(r.right / 2, r.bottom / 2));
        } else {
            SendMessageW(sw, BM_CLICK, 0, 0);
        }
        sim_wait(1500);                               /* the posted click, the box, the timer's answer */
        rgn_after = rg ? GetWindowRgn(sw, rg) : -1;
        if (rg) DeleteObject(rg);
        pending = GetUpdateRect(sw, &ur, FALSE) != 0;
        d0 = g_cnt_item;
        UpdateWindow(sw);
        fprintf(f, "%-30s box seen=%d | while open: region=%s hit test on switch=%d visible=%d | after: region=%s "
                   "repaint pending=%d painted=%lu switch=%d\n", how[i], g_pg_seen,
                g_pg_rgn == NULLREGION ? "EMPTY" : g_pg_rgn == 0 ? "none" : "set", g_pg_hit, g_pg_vis,
                rgn_after == NULLREGION ? "EMPTY" : rgn_after == 0 ? "none" : "set", pending, g_cnt_item - d0,
                (int)SendMessageW(sw, BM_GETCHECK, 0, 0));
    }
    g_pv_paygate = 0;
    return fclose(f) == 0 ? 0 : 4;
}

/* --sim-motion out.txt: the motion clock in a real (shown) window: the
 * payment switch's knob after a click (sampled while it slides), a click
 * then the window hidden mid-slide, a click with reduced motion, the busy
 * spinner's repaints in one second, the spinner after spin-max, a minimise
 * while it spins. Logs the knob value, whether it runs, the timer, repaints. */
static void sm_line(FILE *f, const char *what, motion_ms_t t0) {
    motion_ms_t now = now_ms();
    int i = knob_index(ID_T_PAY);
    fprintf(f, "%-34s t=%4d ms knob=%.4f running=%d timer=%d visible=%d\n", what, (int)(now - t0),
            motion_value(&g_knob[i], now), g_knob[i].running, g_motion_timer, view_visible());
}

static int preview_sim_motion(const char *out) {
    FILE *f = fopen(out, "wb");
    motion_ms_t t0;
    unsigned long d0;
    int keep_force;
    if (!f) return 4;
    show_page(PG_SETTINGS);
    ui_show();
    sim_wait(200);
    {
        BOOL anim = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0);
        fprintf(f, "system: animations %s; this run: %s\n", anim ? "on" : "off (reduced motion)",
                g_force_reduced == 2 ? "--full-motion" : g_force_reduced == 1 ? "--reduced-motion" : "as the system");
    }
    t0 = now_ms();
    sm_line(f, "1 before the click", t0);
    do_click(ID_T_PAY);                       /* the preview flips the setting at once */
    sm_line(f, "1 click (protection off)", t0);
    for (int i = 0; i < 14; i++) {
        sim_wait(15);
        sm_line(f, "1 ... sliding", t0);
    }
    sim_wait(100);
    sm_line(f, "1 after 300 ms", t0);
    t0 = now_ms();
    do_click(ID_T_PAY);
    sim_wait(40);
    sm_line(f, "2 click, 40 ms later", t0);
    ShowWindow(g_wnd, SW_HIDE);
    sm_line(f, "2 window hidden mid-slide", t0);
    ui_show();
    sim_wait(100);
    sm_line(f, "2 shown again", t0);
    keep_force = g_force_reduced;
    g_force_reduced = 1;
    reduced_refresh();
    t0 = now_ms();
    do_click(ID_T_PAY);
    sm_line(f, "3 reduced motion: click", t0);
    g_force_reduced = keep_force;
    reduced_refresh();
    /* the busy spinner */
    EnterCriticalSection(&g_lock);
    preview_fill("scanning");
    LeaveCriticalSection(&g_lock);
    show_page(PG_STATUS);
    ui_refresh();
    sim_wait(100);
    d0 = g_cnt_item;
    t0 = now_ms();
    sim_wait(1000);
    fprintf(f, "4 spinner: %lu control repaints in %d ms (cap %d fps), timer=%d on=%d\n", g_cnt_item - d0,
            (int)(now_ms() - t0), TOK_MOTION_FPS_SPIN_CAP, g_motion_timer, g_spin_on);
    g_spin_start -= TOK_MOTION_DURATION_SPIN_MAX;   /* as if it had run for spin-max */
    sim_wait(100);
    d0 = g_cnt_item;
    sim_wait(500);
    fprintf(f, "5 after spin-max: still=%d timer=%d, %lu repaints in 500 ms\n", g_spin_still, g_motion_timer,
            g_cnt_item - d0);
    show_page(PG_DETAILS);                        /* the ring disappears and comes back: it spins again */
    show_page(PG_STATUS);
    sim_wait(100);
    fprintf(f, "6 page away and back: on=%d moving=%d timer=%d\n", g_spin_on, spin_moving(now_ms()), g_motion_timer);
    ShowWindow(g_wnd, SW_MINIMIZE);
    sim_wait(100);
    fprintf(f, "7 minimised: on=%d timer=%d\n", g_spin_on, g_motion_timer);
    ShowWindow(g_wnd, SW_RESTORE);
    sim_wait(100);
    fprintf(f, "8 restored: on=%d timer=%d\n", g_spin_on, g_motion_timer);
    ShowWindow(g_wnd, SW_HIDE);                   /* hidden without WM_CLOSE (no spinner_update) */
    fprintf(f, "8b hidden by SW_HIDE: on=%d timer=%d\n", g_spin_on, g_motion_timer);
    ui_show();                                    /* its WM_STATUS is still in the queue */
    fprintf(f, "8c ui_show, before WM_STATUS: on=%d moving=%d timer=%d\n", g_spin_on,
            spin_moving(now_ms()), g_motion_timer);
    d0 = g_cnt_item;
    sim_wait(500);
    fprintf(f, "8d 500 ms later: on=%d timer=%d, %lu repaints\n", g_spin_on, g_motion_timer,
            g_cnt_item - d0);
    g_force_reduced = 1;
    reduced_refresh();
    sim_wait(100);
    fprintf(f, "9 reduced motion while spinning: moving=%d timer=%d\n", spin_moving(now_ms()), g_motion_timer);
    return fclose(f) == 0 ? 0 : 4;
}

/* --sim-hc prefix: normal -> high contrast switched on (WM_SYSCOLORCHANGE)
 * -> off (WM_THEMECHANGED), one capture each: <prefix>-0.bmp, -1, -2. Uses
 * the --hc colours given (default black) for the "on" step. */
static int preview_sim_hc(const char *prefix, int hc) {
    char p[MAX_PATH];
    int ok = 1;
    ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
    update_controls();
    UpdateWindow(g_wnd);
    for (int i = 0; i < 3; i++) {
        if (i == 1) { g_force_hc = hc ? hc : 1; SendMessageW(g_wnd, WM_SYSCOLORCHANGE, 0, 0); }
        if (i == 2) { g_force_hc = 0; SendMessageW(g_wnd, WM_THEMECHANGED, 0, 0); }
        pump();
        UpdateWindow(g_wnd);
        _snprintf(p, MAX_PATH - 1, "%s-%d.bmp", prefix, i);
        p[MAX_PATH - 1] = 0;
        ok = preview_capture(g_wnd, p) && ok;
    }
    return ok ? 0 : 4;
}

/* --report / the "Göster" click in the preview: a sample report built by the
 * real report_build from made-up facts (a school-like network that re-signs
 * TLS; nothing of this machine), shown in the real window. Returns the text
 * (heap, the caller frees it) or NULL. */
static wchar_t *preview_report_text(void) {
    static const int ms[] = { 148, 0, 171, 0 };
    report_in_t in;
    char *u8 = (char *)HeapAlloc(GetProcessHeap(), 0, REPORT_MAX);
    wchar_t *w = NULL;
    int n, wn;
    if (!u8) return NULL;
    memset(&in, 0, sizeof(in));
    in.ver_major = TURKISHDPI_VER_MAJOR;
    in.ver_minor = TURKISHDPI_VER_MINOR;
    in.ver_patch = TURKISHDPI_VER_PATCH;
    in.arch = REPORT_ARCH_X64;
    in.win_major = 10;
    in.win_build = 26100;
    in.elevated = 1;
    in.state = REPORT_STATE_NOT_HERE;
    in.reason = 3;
    in.mode = REPORT_MODE_AUTO;
    in.netkind = NET_MANAGED_INTERCEPT;
    in.captive = NK_CAPTIVE_OPEN;
    in.clock = NK_CLOCK_OK;
    in.proxy_autodetect = 1;
    in.net_up = 1;
    in.nsites = 3;
    for (int i = 0; i < 3; i++) {
        in.site[i].seen = 1;
        in.site[i].https = DIAG_HTTPS_CERT;
        in.site[i].cert_flags = DIAG_CERT_UNKNOWN_CA;
        in.site[i].root = NK_ROOT_FOREIGN;
        in.site[i].issuer_group = 1;
    }
    in.dns_hybrid = 1;
    in.dns_resolver = 2;
    in.dns_block_count = 1;
    in.nmethods = 2;
    in.method[0].index = 0;
    in.method[0].cls = LEARN_CLASS_WORKED;
    in.method[0].trials = 12;
    in.method[0].ok = 11;
    in.method[0].ms = 152;
    in.method[1].index = 3;
    in.method[1].cls = LEARN_CLASS_FAILED;
    in.method[1].trials = 2;
    in.ntargets = 4;
    for (int i = 0; i < 4; i++) {
        in.target[i].result = ms[i] > 0 ? REPORT_RES_OK : REPORT_RES_NOT_TRIED;
        in.target[i].ms = ms[i];
    }
    in.user_sites = 2;
    in.user_sites_open = 1;
    in.has_last_test = 1;
    in.last_diag = DIAG_CERT;
    in.last_https = DIAG_HTTPS_CERT;
    in.last_outcome = REPORT_OUT_NOT_BYPASSABLE;
    in.payment_protection = 1;
    in.autostart = 1;
    in.auto_update = 1;
    in.watchdog_min = 10;
    in.age_last_scan_s = 300 + 1;
    in.age_last_netchange_s = 420 + 1;
    in.engine_running = REPORT_TRI_NO;
    in.filter_open = REPORT_TRI_NO;
    in.proxy_repaired = REPORT_TRI_NO;
    in.managed_override = REPORT_TRI_NO;
    in.netkind_runs = 2;
    in.rescans_1h = 1;
    n = report_build(&in, u8, REPORT_MAX);
    wn = n > 0 ? MultiByteToWideChar(CP_UTF8, 0, u8, n, NULL, 0) : 0;
    if (wn > 0) w = (wchar_t *)HeapAlloc(GetProcessHeap(), 0, ((size_t)wn + 1) * sizeof(wchar_t));
    if (w) {
        MultiByteToWideChar(CP_UTF8, 0, u8, n, w, wn);
        w[wn] = 0;
    }
    HeapFree(GetProcessHeap(), 0, u8);
    return w;
}

static void preview_report(void) {
    wchar_t *t = preview_report_text();
    if (!t) return;
    rpt_show(t);   /* rpt_open copies it before the window runs */
    HeapFree(GetProcessHeap(), 0, t);
}

#define UICTL_NAME_(id, page, kind, x, y, w, h) case id: return #id;
static const char *ctl_name(int id) {
    switch (id) {
    UICTL_LIST(UICTL_NAME_)
    case 0: return "page";
    case 100: return "site box";
    default: return "?";
    }
}

/* --layout-report: what lr_note recorded while the page and its visible
 * controls were drawn, plus every pair of visible controls that overlap and
 * every control reaching outside the client area. Logical px (device px /
 * scale). Returns the number of findings. */
static int lr_report(FILE *f, const char *scenario, const char *theme) {
    static const char *pages[] = { "status", "details", "settings" };
    HWND w[NCTL + 1];
    int id[NCTL + 1], n = 0, found = 0;
    RECT cr;
    char a[600];
#define LX(v) ((double)(v) / g_scale)
    GetClientRect(g_wnd, &cr);
    for (int i = 0; i < NCTL; i++)
        if (g_ctl[i].hwnd && IsWindowVisible(g_ctl[i].hwnd)) { w[n] = g_ctl[i].hwnd; id[n++] = g_ctl[i].id; }
    if (g_edit && IsWindowVisible(g_edit)) { w[n] = g_edit; id[n++] = 100; }
    for (int i = 0; i < g_lr_n; i++, found++)
        fprintf(f, "%s %s %s %.2f text %-12s at %.0f,%.0f %.0fx%.0f needs %.0fx%.0f: \"%s\"\n", scenario, pages[g_page],
                theme, g_scale, ctl_name(g_lr[i].ctl), LX(g_lr[i].r.left), LX(g_lr[i].r.top),
                LX(g_lr[i].r.right - g_lr[i].r.left), LX(g_lr[i].r.bottom - g_lr[i].r.top), LX(g_lr[i].need_w),
                LX(g_lr[i].need_h), u8(g_lr[i].s, a, 600));
    for (int i = 0; i < n; i++) {
        RECT ri, rj, x;
        GetWindowRect(w[i], &ri);
        MapWindowPoints(NULL, g_wnd, (POINT *)&ri, 2);
        if (ri.left < 0 || ri.top < 0 || ri.right > cr.right || ri.bottom > cr.bottom) {
            fprintf(f, "%s %s %s %.2f outside %s at %.0f,%.0f %.0fx%.0f (client %.0fx%.0f)\n", scenario, pages[g_page],
                    theme, g_scale, ctl_name(id[i]), LX(ri.left), LX(ri.top), LX(ri.right - ri.left),
                    LX(ri.bottom - ri.top), LX(cr.right), LX(cr.bottom));
            found++;
        }
        for (int j = i + 1; j < n; j++) {
            GetWindowRect(w[j], &rj);
            MapWindowPoints(NULL, g_wnd, (POINT *)&rj, 2);
            if (IntersectRect(&x, &ri, &rj)) {
                fprintf(f, "%s %s %s %.2f overlap %s and %s: %.0f,%.0f %.0fx%.0f\n", scenario, pages[g_page], theme,
                        g_scale, ctl_name(id[i]), ctl_name(id[j]), LX(x.left), LX(x.top), LX(x.right - x.left),
                        LX(x.bottom - x.top));
                found++;
            }
        }
    }
#undef LX
    return found;
}

/* "scenario[,page[,theme[,scale]]]" of --from; 0 if malformed */
static int parse_from(const char *arg, char *scen, int n, int *page, int *theme, float *scale) {
    char buf[200], *part[4] = { NULL, NULL, NULL, NULL }, *q;
    int k = 0;
    _snprintf(buf, sizeof(buf) - 1, "%s", arg);
    buf[sizeof(buf) - 1] = 0;
    q = buf;
    for (;;) {                          /* up to 4 comma-separated parts */
        part[k++] = q;
        q = strchr(q, ',');
        if (!q) break;
        *q++ = 0;
        if (k == 4) return 0;           /* a fifth part (also an empty one after a trailing comma) */
    }
    if (!part[0][0]) return 0;
    _snprintf(scen, n - 1, "%s", part[0]);
    scen[n - 1] = 0;
    if (part[1] && part[1][0]) {
        if (!strcmp(part[1], "status")) *page = PG_STATUS;
        else if (!strcmp(part[1], "details")) *page = PG_DETAILS;
        else if (!strcmp(part[1], "settings")) *page = PG_SETTINGS;
        else return 0;
    }
    if (part[2] && part[2][0]) {
        if (!strcmp(part[2], "dark")) *theme = 1;
        else if (!strcmp(part[2], "light")) *theme = 2;
        else if (!strcmp(part[2], "system")) *theme = 0;
        else return 0;
    }
    if (part[3] && part[3][0]) {
        *scale = (float)atof(part[3]);
        if (*scale < 0.5f || *scale > 4.0f) return 0;
    }
    return 1;
}

/* Exit codes: 0 ok, 2 bad arguments/scenario (--layout-report: findings), 3 window failed, 4 capture failed. */
int ui_preview_main(int argc, char **argv) {
    const char *scenario, *shot = NULL, *churn_out = NULL, *sim_dpi = NULL, *sim_focus = NULL;
    const char *sim_keys = NULL, *sim_keys_out = NULL, *sim_pend = NULL, *sim_hc = NULL, *sim_menu = NULL, *sim_paygate = NULL;
    const char *sim_motion = NULL;
    int page = PG_STATUS, churn = 0, churn_hidden = 0, hc_arg = 0, unthemed = 0, report = 0;
    int theme = 1, layout_report = 0, from_page = -1, from_theme = -1;
    float from_scale = 0.0f;
    char from[64] = "";
    const char *race = NULL;
    const char *theme_name = "dark";
    MSG m;

    if (argc < 3 || argv[2][0] == '-') return 2;
    scenario = argv[2];
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--scale") && i + 1 < argc) {
            g_force_scale = (float)atof(argv[++i]);
            if (g_force_scale < 0.5f || g_force_scale > 4.0f) return 2;
        } else if (!strcmp(argv[i], "--page") && i + 1 < argc) {
            const char *p = argv[++i];
            if (strcmp(p, "status") && strcmp(p, "details") && strcmp(p, "settings")) return 2;
            page = !strcmp(p, "details") ? PG_DETAILS : !strcmp(p, "settings") ? PG_SETTINGS : PG_STATUS;
        } else if (!strcmp(argv[i], "--shot") && i + 1 < argc) {
            shot = argv[++i];
        } else if (!strcmp(argv[i], "--focus") && i + 1 < argc) {
            g_preview_focus = ID_TAB0 + atoi(argv[++i]);   /* index into g_ctl ids */
            if (!ctl(g_preview_focus)) return 2;
        } else if (!strcmp(argv[i], "--churn") && i + 2 < argc) {
            churn = atoi(argv[++i]);
            churn_out = argv[++i];
        } else if (!strcmp(argv[i], "--workarea") && i + 1 < argc) {
            if (sscanf(argv[++i], "%dx%d", &g_force_wa_w, &g_force_wa_h) != 2 || g_force_wa_w < 200 ||
                g_force_wa_h < 200) return 2;
        } else if (!strcmp(argv[i], "--pv-answer") && i + 1 < argc) {
            g_pv_answer = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--pv-first") && i + 1 < argc) {
            g_pv_first = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--pv-fail")) {
            g_pv_fail = 1;
        } else if (!strcmp(argv[i], "--sim-dpi-move") && i + 1 < argc) {
            sim_dpi = argv[++i];
        } else if (!strcmp(argv[i], "--sim-focus") && i + 1 < argc) {
            sim_focus = argv[++i];
        } else if (!strcmp(argv[i], "--churn-hidden")) {
            churn_hidden = 1;
        } else if (!strcmp(argv[i], "--press") && i + 1 < argc) {
            g_preview_press = ID_TAB0 + atoi(argv[++i]);
            if (!ctl(g_preview_press)) return 2;
        } else if (!strcmp(argv[i], "--hc") && i + 1 < argc) {
            const char *v = argv[++i];
            hc_arg = !strcmp(v, "black") ? 1 : !strcmp(v, "white") ? 2 : !strcmp(v, "system") ? 3 : 0;
            if (!hc_arg) return 2;
        } else if (!strcmp(argv[i], "--sim-menu") && i + 1 < argc) {
            sim_menu = argv[++i];
        } else if (!strcmp(argv[i], "--sim-paygate") && i + 1 < argc) {
            sim_paygate = argv[++i];
        } else if (!strcmp(argv[i], "--sim-motion") && i + 1 < argc) {
            sim_motion = argv[++i];
        } else if (!strcmp(argv[i], "--sim-unthemed")) {
            unthemed = 1;
        } else if (!strcmp(argv[i], "--report")) {
            report = 1;
        } else if (!strcmp(argv[i], "--pv-drop")) {
            g_pv_drop = 1;
        } else if (!strcmp(argv[i], "--pv-ticket0") && i + 1 < argc) {
            /* tickets start here, cmd_done too (e.g. 4294967294 to cross the wrap) */
            g_pv_ticket = (unsigned)strtoul(argv[++i], NULL, 10);
        } else if (!strcmp(argv[i], "--sim-keys") && i + 2 < argc) {
            sim_keys = argv[++i];
            sim_keys_out = argv[++i];
        } else if (!strcmp(argv[i], "--sim-pend") && i + 1 < argc) {
            sim_pend = argv[++i];
        } else if (!strcmp(argv[i], "--sim-hc") && i + 1 < argc) {
            sim_hc = argv[++i];
        } else if (!strcmp(argv[i], "--theme") && i + 1 < argc) {
            theme_name = argv[++i];
            theme = !strcmp(theme_name, "dark") ? 1 : !strcmp(theme_name, "light") ? 2
                  : !strcmp(theme_name, "system") ? 0 : -1;
            if (theme < 0) return 2;
        } else if (!strcmp(argv[i], "--reduced-motion")) {
            g_force_reduced = 1;
        } else if (!strcmp(argv[i], "--full-motion")) {
            g_force_reduced = 2;
        } else if (!strcmp(argv[i], "--no-cache")) {
            g_no_cache = 1;
        } else if (!strcmp(argv[i], "--from") && i + 1 < argc) {
            if (!parse_from(argv[++i], from, (int)sizeof(from), &from_page, &from_theme, &from_scale)) return 2;
        } else if (!strcmp(argv[i], "--race") && i + 1 < argc) {
            race = argv[++i];
        } else if (!strcmp(argv[i], "--layout-report")) {
            layout_report = 1;
        } else {
            return 2;
        }
    }
    if ((from[0] || race) && !shot) return 2;   /* --from / --race only make sense for a shot */
    g_ui_preview = 1;
    g_preview_shot = shot != NULL || sim_hc != NULL || layout_report;
    if (!sim_hc) g_force_hc = hc_arg;
    g_force_theme = theme;
    InitializeCriticalSection(&g_lock);
    if (!preview_fill(scenario)) return 2;
    if (from[0]) {
        /* start from the other state; the target is applied after the first render */
        float target_scale = g_force_scale;
        if (!preview_fill(from)) return 2;
        if (from_theme >= 0) g_force_theme = from_theme;
        if (from_scale > 0) g_force_scale = from_scale;
        g_ui.cmd_done = g_pv_ticket;
        if (!ui_init(GetModuleHandleW(NULL))) return 3;
        show_page(from_page >= 0 ? from_page : page);
        ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
        update_controls();
        UpdateWindow(g_wnd);
        if (!preview_capture(g_wnd, NULL)) return 4;   /* the static layer now holds the "from" page */
        EnterCriticalSection(&g_lock);
        preview_fill(scenario);
        g_ui.cmd_done = g_pv_ticket;
        LeaveCriticalSection(&g_lock);
        if (g_force_theme != theme) {
            g_force_theme = theme;
            SendMessageW(g_wnd, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
        }
        if (g_force_scale != target_scale) {
            g_force_scale = target_scale;
            refit_window(0, 0, 0);
        }
        show_page(page);
        ui_refresh();
        pump();
        UpdateWindow(g_wnd);
        return preview_capture(g_wnd, shot) ? 0 : 4;
    }
    g_ui.cmd_done = g_pv_ticket;   /* nothing finished yet */
    if (unthemed) {
        /* visual styles off for this process only (Windows 7 Classic / High
         * Contrast look of the common controls); no system setting changes */
        typedef void (WINAPI *stap_fn)(DWORD);
        HMODULE ux = load_system_dll(L"uxtheme.dll");
        stap_fn f = ux ? (stap_fn)(void *)GetProcAddress(ux, "SetThemeAppProperties") : NULL;
        if (!f) return 2;
        f(0);
    }
    if (!ui_init(GetModuleHandleW(NULL))) return 3;
    show_page(page);
    if (layout_report) {
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        int found;
        if ((out == NULL || out == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS))
            freopen("CONOUT$", "w", stdout);
        ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
        update_controls();
        g_lr_on = 1;
        g_lr_n = 0;
        cache_drop();
        if (!preview_capture(g_wnd, NULL)) return 4;
        g_lr_on = 0;
        found = lr_report(stdout, scenario, theme_name);
        fflush(stdout);
        return found ? 2 : 0;
    }
    if (churn > 0) return preview_churn(churn, churn_hidden, churn_out);
    if (sim_dpi) return preview_sim_dpi(sim_dpi);
    if (sim_focus) return preview_sim_focus(sim_focus);
    if (sim_keys) return preview_sim_keys(sim_keys, sim_keys_out);
    if (sim_pend) return preview_sim_pend(sim_pend);
    if (sim_hc) return preview_sim_hc(sim_hc, hc_arg);
    if (sim_menu) return preview_sim_menu(sim_menu);
    if (sim_paygate) return preview_sim_paygate(sim_paygate);
    if (sim_motion) return preview_sim_motion(sim_motion);
    if (report && shot) {
        /* the report window alone, off-screen, over the drawn main window */
        wchar_t *t = preview_report_text();
        HWND r = t ? rpt_open(t) : NULL;
        int ok;
        if (t) HeapFree(GetProcessHeap(), 0, t);
        if (!r) return 3;
        ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
        update_controls();
        ShowWindow(r, SW_SHOWNOACTIVATE);
        pump();
        UpdateWindow(r);
        ok = preview_capture(r, shot);
        DestroyWindow(r);
        return ok ? 0 : 4;
    }
    if (report) {   /* the window as a click on "Göster" opens it; the preview goes on after it */
        ui_show();
        preview_report();
    }
    if (shot && race) {
        ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
        update_controls();
        UpdateWindow(g_wnd);
        if (!preview_capture(g_wnd, NULL)) return 4;   /* layer and view: the scenario */
        EnterCriticalSection(&g_lock);
        if (!preview_fill(race)) { LeaveCriticalSection(&g_lock); return 2; }
        g_ui.cmd_done = g_pv_ticket;
        LeaveCriticalSection(&g_lock);
        page_invalidate(NULL);                          /* repainted from S2, no WM_STATUS yet */
        if (!preview_capture(g_wnd, NULL)) return 4;
        EnterCriticalSection(&g_lock);
        preview_fill(scenario);
        g_ui.cmd_done = g_pv_ticket;
        LeaveCriticalSection(&g_lock);
        ui_refresh();                                   /* apply_view: the same view as shown */
        pump();
        UpdateWindow(g_wnd);
        return preview_capture(g_wnd, shot) ? 0 : 4;
    }
    if (shot) {
        ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
        update_controls();
        UpdateWindow(g_wnd);
        return preview_capture(g_wnd, shot) ? 0 : 4;
    }
    SetTimer(g_wnd, TIMER_PV, 100, NULL);   /* the mock controller */
    ui_show();
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(g_wnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    return 0;
}
