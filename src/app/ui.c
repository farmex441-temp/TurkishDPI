/*
 * TurkishDPI - main window and tray icon.
 *
 * Hand-drawn dark UI: plain Win32 + GDI+ (flat API, anti-aliased shapes) and
 * GDI ClearType text. No framework, no web view: the window costs a few
 * hundred KB while open and nothing at all while hidden.
 *
 * Layout (docs/design/V3-SPEC.md): one fixed 400x520 window. Home is the
 * root (status glyph, headline, sub-line, action slot, one notice, footer);
 * Ayrıntılar, Ayarlar and Site kontrolü are pages pushed on top of it with an
 * app bar (back button + title); back = the button, Esc or Alt+Left. What
 * home shows comes from uihome.c (pure, unit tested). Everything clickable
 * is a native BUTTON with BS_OWNERDRAW, so Tab/Space/Enter work through
 * IsDialogMessageW and screen readers read the button text. The parent
 * paints the rest: a static layer (cached) and a live layer over it (status
 * glyph, home texts, notice, focus rings) that animations repaint.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <ole2.h>
#include <shellapi.h>
#include <commctrl.h>
#include <psapi.h>      /* PROCESS_MEMORY_COUNTERS_EX only (--realize-report); psapi is not linked */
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
#include "dnswire.h"
#include "learn.h"
#include "motion.h"
#include "uihome.h"
#include "uidetails.h"
#include "uisettings.h"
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
typedef int (GPAPI *GdipSetPixelOffsetMode_t)(GpGraphics *, int);
static GdipSetPixelOffsetMode_t p_GdipSetPixelOffsetMode;
#define GdipSetPixelOffsetMode p_GdipSetPixelOffsetMode
typedef int (GPAPI *GdipAddPathLine_t)(GpPath *, float, float, float, float);
static GdipAddPathLine_t p_GdipAddPathLine;
#define GdipAddPathLine p_GdipAddPathLine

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
    p_GdipSetPixelOffsetMode = (GdipSetPixelOffsetMode_t)(void *)GetProcAddress(h, "GdipSetPixelOffsetMode");
    p_GdipAddPathLine = (GdipAddPathLine_t)(void *)GetProcAddress(h, "GdipAddPathLine");
    return p_GdiplusStartup && p_GdipCreateFromHDC && p_GdipDeleteGraphics && p_GdipSetSmoothingMode && p_GdipCreateSolidFill && p_GdipDeleteBrush && p_GdipCreatePen1 && p_GdipSetPenStartCap && p_GdipSetPenEndCap && p_GdipSetPenLineJoin && p_GdipDeletePen && p_GdipFillEllipse && p_GdipDrawEllipse && p_GdipDrawArc && p_GdipDrawLine && p_GdipDrawLines && p_GdipFillPolygon && p_GdipCreatePath && p_GdipAddPathArc && p_GdipClosePathFigure && p_GdipFillPath && p_GdipDrawPath && p_GdipDeletePath && p_GdipSetPixelOffsetMode && p_GdipAddPathLine;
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
    COLORREF tint_ok, tint_error, tint_idle;   /* status glyph discs (and the other notice tones) */
    COLORREF pressed;    /* bg.pressed: a pressed secondary / text / icon button */
    COLORREF accent_pressed;   /* button.primary.pressed */
    COLORREF brand;      /* brand.red: the brand mark only */
    COLORREF accent_text;      /* accent: "n bildirim daha ›", "Devam et" in the footer */
    COLORREF danger, danger_hover, danger_pressed, on_danger;   /* button.danger.* (U3d: "Kaldır") */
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
    .tint_ok = TC(TOK_COLOR_##T##_TINT_OK), .tint_error = TC(TOK_COLOR_##T##_TINT_ERROR),                     \
    .tint_idle = TC(TOK_COLOR_##T##_TINT_IDLE), .pressed = TC(TOK_COLOR_##T##_BG_PRESSED),                    \
    .accent_pressed = TC(TOK_COLOR_##T##_BUTTON_PRIMARY_PRESSED), .brand = TC(TOK_COLOR_##T##_BRAND_RED),     \
    .accent_text = TC(TOK_COLOR_##T##_ACCENT),                                                                \
    .danger = TC(TOK_COLOR_##T##_BUTTON_DANGER_BG), .danger_hover = TC(TOK_COLOR_##T##_BUTTON_DANGER_HOVER),  \
    .danger_pressed = TC(TOK_COLOR_##T##_BUTTON_DANGER_PRESSED), .on_danger = TC(TOK_COLOR_##T##_BUTTON_DANGER_FG), \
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
        n.tint_busy = n.tint_warn = n.tint_ok = n.tint_error = n.tint_idle = win;   /* no tints */
        n.pressed = hi;
        n.accent_pressed = hi;
        n.brand = txt;                     /* outline only (brand_mark) */
        n.accent_text = sys_color(COLOR_HOTLIGHT);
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
        /* the destructive button: a ButtonFace button with a ButtonText
         * border, like the primary one (no colour meaning in high contrast) */
        n.danger = sys_color(COLOR_BTNFACE);
        n.danger_hover = n.danger_pressed = hi;
        n.on_danger = sys_color(COLOR_BTNTEXT);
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
static int g_hot = 0;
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
static int g_pv_scroll = -1;         /* --scroll N: Ayrıntılar' offset after the page is shown; -2 = end */
static int g_pv_wheel_lines = 3;     /* --wheel-lines: lines per notch in the preview; -1 = a page */
static void preview_action(const wchar_t *what);
static void cache_drop(void);
static void page_invalidate(const RECT *r);

/*
 * H5: lazy window build-up. A quiet start (--tray, the logon task) builds only
 * what the tray needs: the top-level window (it receives WM_TRAY,
 * TaskbarCreated, the controller's posts, timers, power and session
 * messages), the tray icons and the menus' theme. Everything that exists only
 * to show the page - GDI+ (and gdiplus.dll), fonts, the logo, the controls,
 * the screen-reader mirrors, the tooltips, the crossfade's window class, the
 * edit's brush, the layout - is built once by ui_realize() on the first show
 * (ui_show: tray, second start, balloon, menu). Until then the state lives in
 * the model only (g_ui, g_page, g_scale, the palette, home_track's clock)
 * and every function that needs the content returns at its top
 * (!g_realized); realizing applies that state as a refresh would. A start
 * that shows the window builds it in WM_CREATE, as before. UI thread only.
 */
static int g_lazy;                    /* ui_init leaves the content to ui_realize (ui_set_lazy) */
static int g_realized;                /* the content exists */
static int g_gdip_state;              /* GDI+: 0 not tried, 1 started, -1 failed */
static int g_page_deferred;           /* a page switch came before the content: ui_realize replays it */
static int ui_show_as(int say);
static void ui_tray_toggle(unsigned ev);

static int gdip_start(void) {
    GpStartupInput gi = { 1, NULL, FALSE, TRUE };
    if (!g_gdip_state) g_gdip_state = gdiplus_load() && GdiplusStartup(&g_gdip, &gi, NULL) == 0 ? 1 : -1;
    return g_gdip_state > 0;
}

/* The page shown and how it was reached: home is the root, every other page
 * is pushed on top of it (nav_push) and left with back (nav_back), which
 * returns the focus to the control that opened it. */
static int g_page = PG_HOME;
typedef struct { int page, opener; } nav_t;
static nav_t g_nav[4];
static int g_nav_n;

enum { IDM_AUTO = 1000, IDM_AUTOSTART, IDM_PAYMENT, IDM_LOG,
       IDM_RETIRED_1004 /* was IDM_INI */, IDM_RETIRED_1005 /* was IDM_GITHUB: nothing sent them in 3.0.0 */,
       IDM_EXIT, IDM_SHOW, IDM_PAUSE, IDM_RESCAN, IDM_UNINSTALL, IDM_AVHELP, IDM_PROXY,
       IDM_DOWNLOAD_PAGE /* wrong WinDivert files (driver error 193/1006): the download page */,
       IDM_CHECK_UPDATE /* "Güncellemeleri denetle": ask GitHub now (no browser) */,
       IDM_PAUSE_1H /* 3.0.0 tray "1 saat duraklat" (CMD_PAUSE_FOR 60) */,
       IDM_SITECHECK /* 3.0.0 tray "Bir siteyi kontrol et…": the window on Site kontrolü */,
       IDM_PRESET = 1100 };

#define BASE_W UICTL_BASE_W
#define BASE_H UICTL_BASE_H

static int S(int v) { return (int)(v * g_scale + 0.5f); }
static float SF(float v) { return v * g_scale; }

/* ---------- controls ---------- */
/* the ids, kinds, pages and positions: uictl.h (one list, unit tested) */
typedef struct {
    int id, page, kind;
    int x, y, w, h;          /* logical px in the window */
    HWND hwnd;
    /* Ayrıntılar' scrolling content (ctl_scrolls): the content y (y is
     * UD_VIEW_TOP + cy - g_scroll) and the part inside the viewport, in the
     * control's own device px (its window region; empty: out of view) */
    int cy;
    RECT clip;
    int clip_full, clip_known;
} ctl_t;

#define UICTL_CTL_(id, page, kind, x, y, w, h) { id, page, kind, x, y, w, h, NULL, 0, { 0, 0, 0, 0 }, 0, 0 },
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

/* switches: real check boxes, custom-drawn (ctl_style) */
static int ctl_custom(const ctl_t *c) {
    return c->kind == K_TOGGLE;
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
/* A_TITLE: the app bar's page title; A_HOME: "{headline}. {sub-line}" over
 * the status glyph and the texts; A_NOTICE: the notice's text (its buttons
 * follow it); A_SITE_LABEL: the site field's name ("Site adresi"); A_DN0..5:
 * the text of Ayrıntılar's notice row n (its action button follows it);
 * A_D_*: Ayrıntılar' rows, each "label: value" over its row (the method
 * control follows "Yöntem", "Yeniden tara" the heading), then one per test
 * site ("discord.com: 148 ms"). Site kontrolü (U3e) in reading order:
 * A_SITE_PROMPT, A_SITE_LABEL, the field, A_SITE_ERR (its error line),
 * "Kontrol et", A_SITE_RESULT (the card: "title. sentence", or the empty
 * hint; its description is the technical verdict), "İptal", A_SITE_NEXT. */
enum { A_TITLE, A_HOME, A_NOTICE, A_D_NET, A_D_METHOD, A_D_SPEED, A_D_DNS, A_D_LEARNED, A_D_HEAD,
       A_D_SITE0, A_D_SITE1, A_D_SITE2, A_D_SITE3, A_D_SITE4, A_D_SITE5, A_D_SITE6, A_D_SITE7,
       A_SITE_LABEL, A_SITE_RESULT, A_SETTINGS, A_DN0, A_DN1, A_DN2, A_DN3, A_DN4, A_DN5,
       /* U3d: A_SETTINGS is Ayarlar' version row (its label, and why an update
        * failed; "Denetle" follows it); A_S_CAP0..2: each switch's caption,
        * right after its switch; A_MS_INTRO: Sitelerim's intro or empty text;
        * A_MS0..7: one per user site row ("{site}: 148 ms"), each before its
        * trash button; A_UN_TEXT: what the uninstall confirmation says */
       A_S_CAP0, A_S_CAP1, A_S_CAP2, A_MS_INTRO, A_MS0, A_MS1, A_MS2, A_MS3, A_MS4, A_MS5, A_MS6, A_MS7,
       A_UN_TEXT,
       /* U3e: Site kontrolü's prompt, error line and next hint */
       A_SITE_PROMPT, A_SITE_ERR, A_SITE_NEXT,
       A_COUNT };
_Static_assert(A_D_SITE7 - A_D_SITE0 + 1 == PROBE_MAX_HOSTS, "one site mirror per possible test site");
_Static_assert(A_MS7 - A_MS0 + 1 == US_MS_MAX && US_MS_MAX == UICTL_MS_ROWS && US_MS_MAX == PROBE_MAX_HOSTS &&
               ID_MS_DEL7 - ID_MS_DEL0 + 1 == US_MS_MAX && A_S_CAP2 - A_S_CAP0 + 1 == US_SW_COUNT,
               "Sitelerim: one mirror and one trash button per possible user site; one caption per switch");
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
static pend_t g_pend_update, g_pend_start, g_pend_upd;
/* U3d review: "Denetle" (Ayarlar' version row) until the controller has taken
 * the check: shown as "Güncellemeler denetleniyor…", repeated presses queue
 * nothing (each CMD_UPDATE_CHECK would interrupt a running scan) */
static pend_t g_pend_check;
static int g_ver_laid_act = -1;       /* US_VA_* the version button was laid out with */
static unsigned g_ver_stale;          /* version-button presses refused as stale or busy (sim) */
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
    if (g_pend_check.on) {    /* "Denetle": checking until the controller has taken it */
        if (pend_over(&g_pend_check)) {
            g_pend_check.on = 0;
        } else if (!st->update_tag[0]) {
            wcscpy(st->update_tag, L"-");
            st->update_state = UPD_UI_BUSY;
        }
    }
}

/* tray icons (traypolicy.h TRAY_ICON_*): 1 ok, 2 busy, 3 idle, 4 error,
 * 5 warn (0 = app icon); tray_icon_pick turns ok into warn when nothing
 * verifies the method (L2) */
static int tray_icon_index(state_kind_t k) {
    switch (k) {
    case ST_ACTIVE:   return TRAY_ICON_OK;
    case ST_SCANNING:
    case ST_STARTING: return TRAY_ICON_BUSY;
    case ST_STANDBY:
    case ST_PAUSED:
    case ST_OFFLINE:
    case ST_MANAGED:  return TRAY_ICON_IDLE;   /* idle, never the error icon */
    case ST_PARTIAL:  return TRAY_ICON_WARN;
    default:          return TRAY_ICON_ERROR;
    }
}

/* "." unless the text already ends a sentence ("…", ".", "!", "?") */
static const wchar_t *stop(const wchar_t *s) {
    size_t n = wcslen(s);
    wchar_t c = n ? s[n - 1] : 0;
    return !n || c == L'.' || c == L'…' || c == L'!' || c == L'?' ? L"" : L".";
}

/* the tag shown; "-" is the placeholder of a check without a known tag */
static const wchar_t *shown_tag(const ui_state_t *st) {
    return wcscmp(st->update_tag, L"-") ? st->update_tag : L"";
}

/* uihome.h numbers the controller's states and notes like app.h (compared as
 * int: two enum types, MSVC C5287) */
#define SAME_NUM(a, b) ((int)(a) == (int)(b))
_Static_assert(SAME_NUM(UH_ST_STARTING, ST_STARTING) && SAME_NUM(UH_ST_SCANNING, ST_SCANNING) &&
               SAME_NUM(UH_ST_ACTIVE, ST_ACTIVE) && SAME_NUM(UH_ST_PARTIAL, ST_PARTIAL) &&
               SAME_NUM(UH_ST_STANDBY, ST_STANDBY) && SAME_NUM(UH_ST_PAUSED, ST_PAUSED) &&
               SAME_NUM(UH_ST_OFFLINE, ST_OFFLINE) && SAME_NUM(UH_ST_ERROR, ST_ERROR) &&
               SAME_NUM(UH_ST_MANAGED, ST_MANAGED),
               "uihome.h state numbers differ from app.h");
_Static_assert(SAME_NUM(UH_NOTE_NONE, NOTE_NONE) && SAME_NUM(UH_NOTE_CAPTIVE, NOTE_CAPTIVE) &&
               SAME_NUM(UH_NOTE_CLOCK, NOTE_CLOCK),
               "uihome.h note numbers differ from app.h");
/* the tray offers pause / resume exactly when home's footer does (traypolicy.h) */
_Static_assert(SAME_NUM(TRAY_FOOT_NONE, UH_FOOT_NONE) && SAME_NUM(TRAY_FOOT_PAUSE, UH_FOOT_PAUSE) &&
               SAME_NUM(TRAY_FOOT_RESUME, UH_FOOT_RESUME), "traypolicy.h footer numbers differ from uihome.h");
/* uisite.h numbers the diagnosis like diag.h (site_verdict = diag_t + 1) */
_Static_assert(SAME_NUM(US_V_OK, DIAG_OK) && SAME_NUM(US_V_NO_DNS, DIAG_NO_DNS) &&
               SAME_NUM(US_V_DNS_POISON, DIAG_DNS_POISON) && SAME_NUM(US_V_TLS_BLOCK, DIAG_TLS_BLOCK) &&
               SAME_NUM(US_V_IP_BLOCK, DIAG_IP_BLOCK) && SAME_NUM(US_V_CERT, DIAG_CERT),
               "uisite.h verdict numbers differ from diag.h");
#undef SAME_NUM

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

/* ---------- Sitelerim (U3d; V3-SPEC 4.1, decision 16.24) ----------
 * One row per user site: the targets after the built-in ones (i >= nreq).
 * A trash button removes the site its row was LAID OUT for (g_ms_laid), not
 * whatever the row shows when the click arrives. A removal does not make the
 * row vanish: it stays, disabled, "kaldırılıyor…", until the controller has
 * answered (the site is gone from g_ui) - so a fast second click lands on a
 * disabled button, not on the next site. When the answer comes and a row
 * now shows another site (one above it went), its button ignores clicks for
 * one double-click time (us_click_armed): the second click of a double
 * click that began before the rows moved up is never taken as a removal of
 * the site that moved under the pointer. Keyboard focus follows its site. */
typedef struct { pend_t p; wchar_t host[UI_HOST_CAP]; } ms_pend_t;
static ms_pend_t g_ms_pend[US_MS_MAX];
static wchar_t g_ms_laid[US_MS_MAX][UI_HOST_CAP];   /* the site each trash button was laid out for */
static unsigned long long g_ms_laid_at[US_MS_MAX];  /* when that changed while the page was shown (0: not) */
static int g_ms_n;                                  /* rows laid out */
static unsigned g_ms_ignored;                       /* --sim-keys: clicks the rule above ignored */
static us_out_t g_us;                               /* Ayarlar' rows as apply_view last mapped them */
static wchar_t g_pv_rm[16][UI_HOST_CAP];            /* --ui-preview: CMD_SITE_REMOVE's hosts (its arg) */
static int g_pv_rm_next;
static void ms_remove(int k);

/* the user rows of st: their indexes into st->target, at most US_MS_MAX */
static int ms_rows(const ui_state_t *st, int *idx) {
    int nt = st->ntargets < 0 ? 0 : st->ntargets > PROBE_MAX_HOSTS ? PROBE_MAX_HOSTS : st->ntargets;
    int nreq = st->nreq < 0 ? 0 : st->nreq > nt ? nt : st->nreq, n = 0;
    for (int i = nreq; i < nt && n < US_MS_MAX; i++) idx[n++] = i;
    return n;
}

static int ms_has(const ui_state_t *st, const wchar_t *host) {
    int idx[US_MS_MAX], n = ms_rows(st, idx);
    for (int k = 0; k < n; k++)
        if (!_wcsicmp(st->target[idx[k]], host)) return 1;
    return 0;
}

/* the removals that are over end: the site is gone from st, or the
 * controller answered / went silent. U3g: only on the update path (view_make:
 * the timer, a status update, a click) - never while painting, so a row is
 * painted "kaldırılıyor…" exactly while its button was laid out disabled */
static void ms_pend_expire(const ui_state_t *st) {
    for (int k = 0; k < US_MS_MAX; k++) {
        ms_pend_t *m = &g_ms_pend[k];
        if (m->p.on && (!ms_has(st, m->host) || pend_over(&m->p))) m->p.on = 0;
    }
}

/* host's removal is waiting for the controller (read only; ms_pend_expire
 * ends the ones that are over) */
static int ms_removing(const ui_state_t *st, const wchar_t *host) {
    (void)st;
    for (int k = 0; k < US_MS_MAX; k++)
        if (g_ms_pend[k].p.on && !_wcsicmp(g_ms_pend[k].host, host)) return 1;
    return 0;
}

static int ms_any_pending(void) {
    for (int k = 0; k < US_MS_MAX; k++)
        if (g_ms_pend[k].p.on) return 1;
    return 0;
}

/* Ayarlar' switch controls -> uisettings.h's switches (top to bottom) */
static int sw_index(int id) {
    return id == ID_T_PAY ? US_SW_PAY : id == ID_T_START ? US_SW_START : US_SW_UPD;
}

/* ---------- home: the input of uihome.c ----------
 * uh_map() decides every text, glyph and button of home from the controller
 * state, which says everything as codes (g_ui.phase, first_run, new_method,
 * why, no_method, retry_due, conflict, conflict_name, pause_until): nothing
 * here reads the controller's texts. The few facts only the window knows are
 * kept here: whether this session saw a first scan (the "Windows ile
 * başlasın mı?" offer after it, unless the ini says it was answered once),
 * which one-time notices were closed, how long the indeterminate wait has
 * lasted ("Hâlâ deneniyor…" after still-trying). */
static int g_fr_scan_seen;            /* a first scan (g_ui.first_run) was seen this session */
static int g_fr_dismissed;            /* the first-run offer was answered or closed */
static int g_updated_dismissed;       /* the "Sürüm x yüklendi" note was closed or has faded */
static int g_still_trying;            /* the indeterminate wait has lasted still-trying */
static ULONGLONG g_wait_since;        /* GetTickCount64() when it began; 0 = no such wait */
static int g_pv_conflict_box;         /* --ui-preview: the conflict question's box counts as open */
#define TIMER_STILL 6                 /* the still-trying moment */
#define TIMER_NOTE 7                  /* the one-time note's hold */

/* (int) casts: two different enum types compared (MSVC C5287) */
_Static_assert((int)UH_PH_NONE == (int)PH_NONE && (int)UH_PH_CHECK == (int)PH_CHECK &&
               (int)UH_PH_SCAN == (int)PH_SCAN && (int)UH_PH_RESTART == (int)PH_RESTART &&
               (int)UH_PH_SITE == (int)PH_SITE && (int)UH_PH_START == (int)PH_START,
               "uihome.h phase numbers differ from app.h");

/* a scan trial with a known step: home shows "k / n" (uh_map) */
static int scan_step_known(const ui_state_t *st) {
    return st->kind == ST_SCANNING && st->phase == PH_SCAN && st->scan_total > 0 && st->scan_pos > 0;
}

/* busy without a known step, not the first run and not the conflict question:
 * home's "Bağlantı denetleniyor" (uh_map), which becomes "Hâlâ deneniyor…" -
 * in every busy phase (check, restart, site search, start) */
static int waiting_blind(const ui_state_t *st) {
    if (st->kind == ST_STARTING) return !st->conflict;
    if (st->kind != ST_SCANNING || st->first_run) return 0;
    return !scan_step_known(st);
}

/* Every status refresh, visible or not: the first scan and the wait's clock. */
static void home_track(const ui_state_t *st) {
    if (st->kind == ST_SCANNING && st->first_run) g_fr_scan_seen = 1;
    if (waiting_blind(st)) {
        if (!g_wait_since) {
            g_wait_since = GetTickCount64();
            g_still_trying = 0;
            if (g_wnd) SetTimer(g_wnd, TIMER_STILL, TOK_MOTION_DURATION_STILL_TRYING, NULL);
        }
    } else if (g_wait_since) {
        g_wait_since = 0;
        g_still_trying = 0;
        if (g_wnd) KillTimer(g_wnd, TIMER_STILL);
    }
}

/* g_ui.pause_until (FILETIME, UTC) as local "ss:dd"; "" when not timed */
static void pause_at_text(unsigned long long until, wchar_t *out, int n) {
    FILETIME ft;
    SYSTEMTIME utc, loc;
    out[0] = 0;
    if (!until) return;
    ft.dwLowDateTime = (DWORD)until;
    ft.dwHighDateTime = (DWORD)(until >> 32);
    if (!FileTimeToSystemTime(&ft, &utc) || !SystemTimeToTzSpecificLocalTime(NULL, &utc, &loc)) return;
    _snwprintf(out, n - 1, L"%02u:%02u", (unsigned)loc.wHour, (unsigned)loc.wMinute);
    out[n - 1] = 0;
}

/* the conflict question's box is open (its button can bring it forward) */
static int conflict_box_open(void) {
    return g_ui_preview ? g_pv_conflict_box : app_conflict_box() != NULL;
}

/* the first-run offer (uh_firstrun_offer): after a first scan this session,
 * never once the ini says it was answered (AutostartOffered), only while
 * autostart is off, never while nothing verifies the method */
static int firstrun_offer(const ui_state_t *st) {
    return uh_firstrun_offer(g_fr_scan_seen, g_fr_dismissed, st->autostart_offered, (int)st->kind, st->reach_empty,
                             ui_autostart());
}

/* pause_at points into buf (kept by the caller while in is used) */
static void home_input(const ui_state_t *st, uh_in_t *in, wchar_t *pause_buf, int pause_n) {
    memset(in, 0, sizeof(*in));
    in->state = (int)st->kind;
    in->net_note = st->net_note;
    in->network = st->network;
    in->phase = st->phase;
    in->scan_pos = st->scan_pos;
    in->scan_total = st->scan_total;
    in->first_run = st->first_run;
    in->still_trying = g_still_trying;
    in->new_method = st->new_method;
    in->learned_net = st->why == WHY_KNOWN_NET;
    in->unverified = st->reach_empty;
    pause_at_text(st->kind == ST_PAUSED ? st->pause_until : 0, pause_buf, pause_n);
    in->pause_at = pause_buf;
    in->driver_err = st->driver_err;
    in->app_err = st->app_err;
    in->no_method = st->no_method;
    in->retry_due = st->retry_due;
    in->detail = st->detail;
    in->conflict = st->conflict;
    in->conflict_name = st->conflict_name;
    in->conflict_box = st->conflict && conflict_box_open();
    in->payment_off = !g_payment_shown;
    in->firstrun_offer = firstrun_offer(st);
    in->updated_ver = st->updated_from[0] && !g_updated_dismissed ? TURKISHDPI_VERSION_W : NULL;
    in->proxy_broken = st->proxy_broken;
    in->rival = st->rival;
    if (st->update_tag[0]) {
        switch (st->update_state) {
        case UPD_UI_BUSY:   in->upd = shown_tag(st)[0] ? UH_UPD_BUSY : UH_UPD_CHECKING; break;
        case UPD_UI_FAILED: in->upd = UH_UPD_FAILED; break;
        case UPD_UI_STAGED: in->upd = UH_UPD_STAGED; break;
        default:            in->upd = UH_UPD_OFFER; break;
        }
    }
    in->upd_tag = shown_tag(st);
    in->upd_why = st->update_why;
}

static void home_map(const ui_state_t *st, uh_out_t *out) {
    uh_in_t in;
    wchar_t at[16];
    home_input(st, &in, at, 16);
    uh_map(&in, out);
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

/* U3f: a stroke's width in whole device pixels - the logical width times the
 * scale, rounded down, at least 1 (1 px: 1 device pixel at 100/125/150 %, 2 at
 * 200 %; the 2 px focus ring 2/2/3/4) - so it covers whole pixel rows */
static float stroke_px(float logical_px) {
    int w = (int)(logical_px * g_scale + 0.01f);
    return (float)(w < 1 ? 1 : w);
}

/* A path of whole-pixel rectangle r for a stroke of whole width w (0: a fill
 * alone). GDI+'s default pixel offset puts pixel i's centre at i, so a pixel
 * covers [i - 0.5, i + 0.5]: the fill's edge goes at left - 0.5 / right - 0.5
 * and a stroke's centre line w/2 inside that - the fill covers exactly the
 * pixels of r and the stroke exactly w pixel rows, no half-covered
 * (anti-aliased) row along the straight edges. */
static void crisp_round_path(GpPath *p, RECT r, float w, float rad) {
    float in = w / 2 - 0.5f;
    round_rect_path(p, r.left + in, r.top + in, (r.right - r.left) - w, (r.bottom - r.top) - w, rad);
}

/* border < 0: none; bw: the border's logical width (whole device pixels, stroke_px) */
static void fill_round(HDC dc, RECT r, float rad, COLORREF fill, long border, float bw) {
    GpGraphics *g = gp(dc);
    GpPath *p;
    GpBrush *b;
    bw = border >= 0 ? stroke_px(bw / g_scale) : 0;
    GdipCreatePath(0, &p);
    crisp_round_path(p, r, bw, SF(rad));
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
    float w = stroke_px(TOK_SIZE_FOCUS_WIDTH);   /* whole device pixels from r's outer edge in (U3f) */
    GdipCreatePath(0, &p);
    crisp_round_path(p, r, w, SF(rad));
    GdipCreatePen1(AR(on_fill(filled, P->focus), 255), w, 2, &pen);
    GdipDrawPath(g, pen, p);
    GdipDeletePen(pen);
    GdipDeletePath(p);
    GdipDeleteGraphics(g);
}

static void focus_ring(HDC dc, RECT r, float rad) {
    focus_ring_on(dc, r, rad, 0);
}

/* Line icons (V3-SPEC section 1: outline, round caps and joins). */
enum { GL_CHECK, GL_BANG, GL_PAUSE, GL_PLAY, GL_CROSS, GL_DASH, GL_SHIELD, GL_NOWIFI, GL_UP, GL_CHEVRON_L,
       GL_CHEVRON_R, GL_GEAR, GL_INFO, GL_QUESTION, GL_GLOBE, GL_CLOCK, GL_SHIELD_OFF, GL_PLAY_O, GL_CIRCLE_BANG,
       GL_CIRCLE_CROSS, GL_CHEVRON_D, GL_REFRESH, GL_EXTERNAL, GL_TRASH /* U3d: Sitelerim */ };

/* the six corners of the shield (GL_SHIELD, GL_SHIELD_OFF) */
static void shield_points(GpPointF *pts, float cx, float cy, float s) {
    GpPointF p[7] = { { cx, cy - s * 0.48f }, { cx + s * 0.4f, cy - s * 0.32f }, { cx + s * 0.36f, cy + s * 0.1f },
                      { cx, cy + s * 0.48f }, { cx - s * 0.36f, cy + s * 0.1f }, { cx - s * 0.4f, cy - s * 0.32f },
                      { cx, cy - s * 0.48f } };
    memcpy(pts, p, sizeof(p));
}

/* Line glyph centred on (cx, cy); s = glyph size, t = stroke width. */
static void glyph_g(GpGraphics *g, int kind, float cx, float cy, float s, float t, COLORREF col) {
    GpPen *pen;
    GpBrush *b;
    GdipCreatePen1(AR(col, 255), t, 2, &pen);
    GdipSetPenStartCap(pen, 2);
    GdipSetPenEndCap(pen, 2);
    GdipSetPenLineJoin(pen, 2);
    switch (kind) {
    case GL_CHECK: {
        /* the 24-grid check: (4,12) (9,17) (20,6) */
        GpPointF pts[3] = { { cx - s * 0.333f, cy }, { cx - s * 0.125f, cy + s * 0.208f },
                            { cx + s * 0.333f, cy - s * 0.25f } };
        GdipDrawLines(g, pen, pts, 3);
        break;
    }
    case GL_BANG:
        GdipDrawLine(g, pen, cx, cy - s * 0.4f, cx, cy + s * 0.1f);
        GdipCreateSolidFill(AR(col, 255), &b);
        GdipFillEllipse(g, b, cx - t * 0.65f, cy + s * 0.36f - t * 0.65f, t * 1.3f, t * 1.3f);
        GdipDeleteBrush(b);
        break;
    case GL_PAUSE:
        GdipDrawLine(g, pen, cx - s * 0.16f, cy - s * 0.32f, cx - s * 0.16f, cy + s * 0.32f);
        GdipDrawLine(g, pen, cx + s * 0.16f, cy - s * 0.32f, cx + s * 0.16f, cy + s * 0.32f);
        break;
    case GL_PLAY: {
        GpPointF pts[3] = { { cx - s * 0.3f, cy - s * 0.42f }, { cx + s * 0.42f, cy },
                            { cx - s * 0.3f, cy + s * 0.42f } };
        GdipCreateSolidFill(AR(col, 255), &b);
        GdipFillPolygon(g, b, pts, 3, 0);
        GdipDeleteBrush(b);
        break;
    }
    case GL_PLAY_O: {
        GpPointF pts[4] = { { cx - s * 0.24f, cy - s * 0.34f }, { cx + s * 0.34f, cy },
                            { cx - s * 0.24f, cy + s * 0.34f }, { cx - s * 0.24f, cy - s * 0.34f } };
        GdipDrawLines(g, pen, pts, 4);
        break;
    }
    case GL_CROSS:
        GdipDrawLine(g, pen, cx - s * 0.25f, cy - s * 0.25f, cx + s * 0.25f, cy + s * 0.25f);
        GdipDrawLine(g, pen, cx + s * 0.25f, cy - s * 0.25f, cx - s * 0.25f, cy + s * 0.25f);
        break;
    case GL_DASH:
        GdipDrawLine(g, pen, cx - s * 0.3f, cy, cx + s * 0.3f, cy);
        break;
    case GL_SHIELD:
    case GL_SHIELD_OFF: {
        GpPointF pts[7];
        shield_points(pts, cx, cy, s);
        GdipDrawLines(g, pen, pts, 7);
        if (kind == GL_SHIELD_OFF) GdipDrawLine(g, pen, cx - s * 0.5f, cy - s * 0.5f, cx + s * 0.5f, cy + s * 0.5f);
        break;
    }
    case GL_NOWIFI:
        GdipDrawArc(g, pen, cx - s * 0.5f, cy - s * 0.28f, s, s, 225, 90);
        GdipDrawArc(g, pen, cx - s * 0.28f, cy - s * 0.02f, s * 0.56f, s * 0.56f, 225, 90);
        GdipCreateSolidFill(AR(col, 255), &b);
        GdipFillEllipse(g, b, cx - t * 0.65f, cy + s * 0.36f - t * 0.65f, t * 1.3f, t * 1.3f);
        GdipDeleteBrush(b);
        GdipDrawLine(g, pen, cx - s * 0.45f, cy - s * 0.45f, cx + s * 0.45f, cy + s * 0.45f);
        break;
    case GL_UP:
        GdipDrawLine(g, pen, cx, cy + s * 0.4f, cx, cy - s * 0.4f);
        GdipDrawLine(g, pen, cx - s * 0.32f, cy - s * 0.08f, cx, cy - s * 0.4f);
        GdipDrawLine(g, pen, cx + s * 0.32f, cy - s * 0.08f, cx, cy - s * 0.4f);
        break;
    case GL_CHEVRON_L:
    case GL_CHEVRON_R: {
        float d = kind == GL_CHEVRON_L ? 1.0f : -1.0f;
        GpPointF pts[3] = { { cx + d * s * 0.16f, cy - s * 0.32f }, { cx - d * s * 0.16f, cy },
                            { cx + d * s * 0.16f, cy + s * 0.32f } };
        GdipDrawLines(g, pen, pts, 3);
        break;
    }
    case GL_CHEVRON_D: {
        GpPointF pts[3] = { { cx - s * 0.32f, cy - s * 0.16f }, { cx, cy + s * 0.16f },
                            { cx + s * 0.32f, cy - s * 0.16f } };
        GdipDrawLines(g, pen, pts, 3);
        break;
    }
    case GL_REFRESH: {
        /* an open circle, clockwise from 1 o'clock round to 11, and its arrow head at the end */
        float r = s * 0.36f;
        double a = (-60.0) * 3.14159265358979 / 180.0;
        float ex = cx + (float)cos(a) * r, ey = cy + (float)sin(a) * r;
        GdipDrawArc(g, pen, cx - r, cy - r, r * 2, r * 2, -30, 300);
        GdipDrawLine(g, pen, ex, ey, ex - s * 0.02f, ey - s * 0.26f);
        GdipDrawLine(g, pen, ex, ey, ex - s * 0.26f, ey + s * 0.02f);
        break;
    }
    case GL_EXTERNAL: {
        /* a box open at the top right, and an arrow out of it */
        GpPointF box[5] = { { cx + s * 0.06f, cy - s * 0.38f }, { cx - s * 0.38f, cy - s * 0.38f },
                            { cx - s * 0.38f, cy + s * 0.38f }, { cx + s * 0.38f, cy + s * 0.38f },
                            { cx + s * 0.38f, cy - s * 0.06f } };
        GdipDrawLines(g, pen, box, 5);
        GdipDrawLine(g, pen, cx - s * 0.04f, cy + s * 0.04f, cx + s * 0.42f, cy - s * 0.42f);
        GdipDrawLine(g, pen, cx + s * 0.14f, cy - s * 0.42f, cx + s * 0.42f, cy - s * 0.42f);
        GdipDrawLine(g, pen, cx + s * 0.42f, cy - s * 0.42f, cx + s * 0.42f, cy - s * 0.14f);
        break;
    }
    case GL_TRASH: {
        /* a bin: the lid with its handle, a body narrowing downwards, two ribs */
        GpPointF handle[4] = { { cx - s * 0.14f, cy - s * 0.27f }, { cx - s * 0.14f, cy - s * 0.4f },
                               { cx + s * 0.14f, cy - s * 0.4f }, { cx + s * 0.14f, cy - s * 0.27f } };
        GpPointF body[4] = { { cx - s * 0.3f, cy - s * 0.27f }, { cx - s * 0.24f, cy + s * 0.42f },
                             { cx + s * 0.24f, cy + s * 0.42f }, { cx + s * 0.3f, cy - s * 0.27f } };
        GdipDrawLine(g, pen, cx - s * 0.42f, cy - s * 0.27f, cx + s * 0.42f, cy - s * 0.27f);
        GdipDrawLines(g, pen, handle, 4);
        GdipDrawLines(g, pen, body, 4);
        GdipDrawLine(g, pen, cx - s * 0.08f, cy - s * 0.08f, cx - s * 0.08f, cy + s * 0.24f);
        GdipDrawLine(g, pen, cx + s * 0.08f, cy - s * 0.08f, cx + s * 0.08f, cy + s * 0.24f);
        break;
    }
    case GL_GEAR:
    {
        /* a cog: one outline with eight teeth, and the hub */
        static const float tooth[4][2] = { { 0.33f, -17 }, { 0.46f, -9 }, { 0.46f, 9 }, { 0.33f, 17 } };
        GpPointF cog[33];
        for (int i = 0; i < 8; i++)
            for (int j = 0; j < 4; j++) {
                double a = (i * 45.0 + 22.5 + tooth[j][1]) * 3.14159265358979 / 180.0;
                cog[i * 4 + j].X = cx + (float)cos(a) * s * tooth[j][0];
                cog[i * 4 + j].Y = cy + (float)sin(a) * s * tooth[j][0];
            }
        cog[32] = cog[0];
        GdipDrawLines(g, pen, cog, 33);
        GdipDrawEllipse(g, pen, cx - s * 0.13f, cy - s * 0.13f, s * 0.26f, s * 0.26f);
        break;
    }
    case GL_INFO:
        GdipDrawEllipse(g, pen, cx - s * 0.45f, cy - s * 0.45f, s * 0.9f, s * 0.9f);
        GdipDrawLine(g, pen, cx, cy - s * 0.02f, cx, cy + s * 0.22f);
        GdipCreateSolidFill(AR(col, 255), &b);
        GdipFillEllipse(g, b, cx - t * 0.6f, cy - s * 0.22f - t * 0.6f, t * 1.2f, t * 1.2f);
        GdipDeleteBrush(b);
        break;
    case GL_CIRCLE_BANG:
    case GL_CIRCLE_CROSS:
        GdipDrawEllipse(g, pen, cx - s * 0.45f, cy - s * 0.45f, s * 0.9f, s * 0.9f);
        if (kind == GL_CIRCLE_CROSS) {
            GdipDrawLine(g, pen, cx - s * 0.16f, cy - s * 0.16f, cx + s * 0.16f, cy + s * 0.16f);
            GdipDrawLine(g, pen, cx + s * 0.16f, cy - s * 0.16f, cx - s * 0.16f, cy + s * 0.16f);
        } else {
            GdipDrawLine(g, pen, cx, cy - s * 0.24f, cx, cy + s * 0.04f);
            GdipCreateSolidFill(AR(col, 255), &b);
            GdipFillEllipse(g, b, cx - t * 0.6f, cy + s * 0.22f - t * 0.6f, t * 1.2f, t * 1.2f);
            GdipDeleteBrush(b);
        }
        break;
    case GL_QUESTION: {
        /* the hook: an arc from 9 o'clock over the top to half past four */
        float r = s * 0.2f, ax = cx, ay = cy - s * 0.18f;
        float ex = ax + r * 0.7071f, ey = ay + r * 0.7071f;
        GdipDrawArc(g, pen, ax - r, ay - r, r * 2, r * 2, 180, 225);
        GdipDrawLine(g, pen, ex, ey, cx, cy + s * 0.1f);
        GdipDrawLine(g, pen, cx, cy + s * 0.1f, cx, cy + s * 0.14f);
        GdipCreateSolidFill(AR(col, 255), &b);
        GdipFillEllipse(g, b, cx - t * 0.65f, cy + s * 0.38f - t * 0.65f, t * 1.3f, t * 1.3f);
        GdipDeleteBrush(b);
        break;
    }
    case GL_GLOBE:
        GdipDrawEllipse(g, pen, cx - s * 0.45f, cy - s * 0.45f, s * 0.9f, s * 0.9f);
        GdipDrawEllipse(g, pen, cx - s * 0.19f, cy - s * 0.45f, s * 0.38f, s * 0.9f);
        GdipDrawLine(g, pen, cx - s * 0.45f, cy, cx + s * 0.45f, cy);
        break;
    case GL_CLOCK:
        GdipDrawEllipse(g, pen, cx - s * 0.45f, cy - s * 0.45f, s * 0.9f, s * 0.9f);
        GdipDrawLine(g, pen, cx, cy, cx, cy - s * 0.26f);
        GdipDrawLine(g, pen, cx, cy, cx + s * 0.18f, cy + s * 0.12f);
        break;
    }
    GdipDeletePen(pen);
}

static void glyph(HDC dc, int kind, float cx, float cy, float s, float t, COLORREF col) {
    GpGraphics *g = gp(dc);
    glyph_g(g, kind, cx, cy, s, t, col);
    GdipDeleteGraphics(g);
}

/* A Graphics for the parts that must be pixel-snapped at fractional scales
 * (decision 16.14): pixel centres at +0.5, so a shape whose edges lie on
 * whole device pixels is drawn without a blurred edge. */
static GpGraphics *gp_snap(HDC dc) {
    GpGraphics *g = gp(dc);
    GdipSetPixelOffsetMode(g, 4);   /* PixelOffsetModeHalf */
    return g;
}

/* ---------- status glyph (V3-SPEC 6.1) ----------
 * 96 x 96: a disc of 90 (tint), a 3 px ring (status colour), the mark 40 x
 * 40 in the middle (4 px for check, cross, minus; 3 px for the others).
 * Busy: a full track in border.control and an arc from 12 o'clock, clockwise,
 * of `arc` of a turn; busy-indeterminate: a 90-degree arc at `spin` degrees
 * (or the still 3/4 arc). One routine draws every variant and every
 * animation frame; the caller lerps the colours. High contrast: no track (it
 * would have the arc's colour), the meaning is in the mark's shape. */
typedef struct {
    int mark;          /* GL_* of the mark, -1 none */
    int mark_bold;     /* 4 px (check, cross, minus) instead of 3 */
    COLORREF ring, disc, mark_col;
    int full;          /* the ring is closed */
    double arc;        /* !full: the arc's length, a fraction of a turn from 12 o'clock */
    double spin;       /* !full and >= 0: a 90-degree arc starting at this angle (indeterminate) */
    int still;         /* !full: the still 3/4 arc (spin-max, reduced motion) */
    int track;         /* draw the track under the arc */
} glyph_look_t;

/* (ox, oy): the device position of the 96 x 96 box's top-left corner */
static void status_glyph(HDC dc, int ox, int oy, const glyph_look_t *l) {
    GpGraphics *g = gp_snap(dc);
    GpBrush *b;
    GpPen *pen;
    int c = S(48), cx = ox + c, cy = oy + c;
    int sw = S(TOK_SIZE_GLYPH_RING_STROKE) > 0 ? S(TOK_SIZE_GLYPH_RING_STROKE) : 1;
    float rr = (float)S(48) - sw / 2.0f, rd = (float)S(45);   /* ring centre line, disc radius */
    if (!g) return;
    GdipCreateSolidFill(AR(l->disc, 255), &b);
    GdipFillEllipse(g, b, cx - rd, cy - rd, rd * 2, rd * 2);
    GdipDeleteBrush(b);
    if (l->track && !l->full && !g_hc) {
        GdipCreatePen1(AR(P->control, 255), (float)sw, 2, &pen);
        GdipDrawEllipse(g, pen, cx - rr, cy - rr, rr * 2, rr * 2);
        GdipDeletePen(pen);
    }
    GdipCreatePen1(AR(l->ring, 255), (float)sw, 2, &pen);
    if (l->full) {
        GdipDrawEllipse(g, pen, cx - rr, cy - rr, rr * 2, rr * 2);
    } else {
        GdipSetPenStartCap(pen, 2);
        GdipSetPenEndCap(pen, 2);
        if (l->still) GdipDrawArc(g, pen, cx - rr, cy - rr, rr * 2, rr * 2, 315, 270);   /* the gap at the top */
        else if (l->spin >= 0) GdipDrawArc(g, pen, cx - rr, cy - rr, rr * 2, rr * 2, (float)l->spin, 90);
        else if (l->arc > 0.0005) GdipDrawArc(g, pen, cx - rr, cy - rr, rr * 2, rr * 2, 270, (float)(l->arc * 360.0));
    }
    GdipDeletePen(pen);
    if (l->mark >= 0) {
        int t = S(l->mark_bold ? TOK_SIZE_GLYPH_ICON_STROKE : 3);
        glyph_g(g, l->mark, (float)cx, (float)cy, (float)S(TOK_SIZE_GLYPH_ICON), (float)(t > 0 ? t : 1), l->mark_col);
    }
    GdipDeleteGraphics(g);
}

/* The mark of a status glyph variant (UH_GL_*); -1 none. */
static int glyph_mark(int v, int *bold) {
    *bold = v == UH_GL_OK || v == UH_GL_ERROR || v == UH_GL_IDLE;
    switch (v) {
    case UH_GL_OK:       return GL_CHECK;
    case UH_GL_WARN:     return GL_BANG;
    case UH_GL_ERROR:    return GL_CROSS;
    case UH_GL_IDLE:     return GL_DASH;
    case UH_GL_MANAGED:  return GL_SHIELD_OFF;
    case UH_GL_PAUSED:   return GL_PAUSE;
    case UH_GL_OFFLINE:  return GL_NOWIFI;
    case UH_GL_QUESTION: return GL_QUESTION;
    case UH_GL_CAPTIVE:  return GL_GLOBE;
    case UH_GL_CLOCK:    return GL_CLOCK;
    default:             return -1;   /* busy, busy-indeterminate, completing */
    }
}

static COLORREF tone_color(int tone) {
    switch (tone) {
    case UH_TONE_OK:    return P->ok;
    case UH_TONE_WARN:  return P->warn;
    case UH_TONE_ERROR: return P->error;
    case UH_TONE_BUSY:  return P->busy;
    default:            return P->idle;
    }
}

static COLORREF tone_tint(int tone) {
    switch (tone) {
    case UH_TONE_OK:    return P->tint_ok;
    case UH_TONE_WARN:  return P->tint_warn;
    case UH_TONE_ERROR: return P->tint_error;
    case UH_TONE_BUSY:  return P->tint_busy;
    default:            return P->tint_idle;
    }
}

static int glyph_busy(int v) {
    return v == UH_GL_BUSY || v == UH_GL_BUSY_IND;
}

/* The brand mark (V3-SPEC 2.1, decision 16.12): a notched shield, no inner
 * mark, 20 x 20 at (x, y) logical; high contrast: an outline in WindowText. */
static void brand_mark(HDC dc, int x, int y) {
    static const float sp[10][2] = { { 2, 2.5f }, { 7.5f, 2.5f }, { 10, 4 }, { 12.5f, 2.5f }, { 18, 2.5f },
                                     { 18, 9.5f }, { 16, 14 }, { 10, 18.5f }, { 4, 14 }, { 2, 9.5f } };
    GpPointF pts[11];
    GpGraphics *g = gp(dc);
    for (int i = 0; i < 10; i++) {
        pts[i].X = SF((float)x + sp[i][0]);
        pts[i].Y = SF((float)y + sp[i][1]);
    }
    pts[10] = pts[0];
    if (g_hc) {
        GpPen *pen;
        GdipCreatePen1(AR(P->brand, 255), SF(1.5f), 2, &pen);
        GdipSetPenLineJoin(pen, 2);
        GdipDrawLines(g, pen, pts, 11);
        GdipDeletePen(pen);
    } else {
        GpBrush *b;
        GdipCreateSolidFill(AR(P->brand, 255), &b);
        GdipFillPolygon(g, b, pts, 10, 0);
        GdipDeleteBrush(b);
    }
    GdipDeleteGraphics(g);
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

/* Segoe UI Variable on Windows 11: the Text cut below 20 px, the Display cut
 * from 20 px on, each asked for by its exact family name (decision 16.14);
 * Segoe UI elsewhere. */
static int font_family_exists(const wchar_t *name) {
    LOGFONTW lf;
    int found = 0;
    HDC dc = GetDC(NULL);
    ZeroMemory(&lf, sizeof(lf));
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy(lf.lfFaceName, name, LF_FACESIZE - 1);
    EnumFontFamiliesExW(dc, &lf, font_exists_cb, (LPARAM)&found, 0);
    ReleaseDC(NULL, dc);
    return found;
}

static const wchar_t *font_face(int px) {
    static int checked = 0, text_cut = 0, display_cut = 0;
    if (!checked) {
        text_cut = font_family_exists(L"Segoe UI Variable Text");
        display_cut = font_family_exists(L"Segoe UI Variable Display");
        checked = 1;
    }
    if (px >= 20 && display_cut) return L"Segoe UI Variable Display";
    return text_cut ? L"Segoe UI Variable Text" : L"Segoe UI";
}

/* U3f: GDI maps weight 600 on "Segoe UI" / "Segoe UI Variable Text" to the
 * family's Bold (tmWeight 700): semibold (type.*.weight 600) is asked for by
 * the "... Semibold" family name when it exists */
static HFONT mkfont(int px, int weight) {
    const wchar_t *face = font_face(px);
    wchar_t semi[LF_FACESIZE];
    if (weight == FW_SEMIBOLD) {
        /* asked once per face (font_face gives one of three literals) */
        static const wchar_t *seen[4];
        static int has[4], nseen;
        int k = 0;
        _snwprintf(semi, LF_FACESIZE - 1, L"%ls Semibold", face);
        semi[LF_FACESIZE - 1] = 0;
        while (k < nseen && seen[k] != face) k++;
        if (k == nseen && k < 4) {
            seen[k] = face;
            has[k] = font_family_exists(semi);
            nseen++;
        }
        if (k < nseen ? has[k] : font_family_exists(semi)) face = semi;
    }
    return CreateFontW(-S(px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}

/* The five type styles (V3-SPEC section 1); f_label is the 2.x row label
 * of the re-housed Ayrıntılar / Ayarlar pages (no redesign in 3.0.0). */
static void fonts_create(void) {
    HFONT *all[] = { &f_display, &f_title, &f_body, &f_caption, &f_label, &f_button };
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
        if (*all[i]) DeleteObject(*all[i]);
    f_display = mkfont(TOK_TYPE_DISPLAY_SIZE, TOK_TYPE_DISPLAY_WEIGHT);
    f_title   = mkfont(TOK_TYPE_TITLE_SIZE, TOK_TYPE_TITLE_WEIGHT);
    f_body    = mkfont(TOK_TYPE_BODY_SIZE, TOK_TYPE_BODY_WEIGHT);
    f_caption = mkfont(TOK_TYPE_CAPTION_SIZE, TOK_TYPE_CAPTION_WEIGHT);
    f_label   = mkfont(12, FW_SEMIBOLD);
    f_button  = mkfont(TOK_TYPE_BODY_STRONG_SIZE, TOK_TYPE_BODY_STRONG_WEIGHT);   /* type.body-strong */
    if (g_edit) SendMessageW(g_edit, WM_SETFONT, (WPARAM)f_body, TRUE);
}

/* ---------- layout ---------- */
/*
 * Ayrıntılar (decision 16.23): the app bar (0..52) and the bottom (the "Site
 * kontrolü" row at 423, the footer divider at 463, "Günlüğü aç" at 476) stay
 * where they are; everything between y 52 and 421 is ONE content that
 * scrolls (uidetails.c lays it out): the notice rows, the info rows, a
 * divider, the "Test siteleri" heading with "Yeniden tara", every test site.
 * Its controls stay children of the window, placed at UD_VIEW_TOP + content
 * y - g_scroll and clipped to the viewport by a window region (ctl_clip: a
 * control out of view takes no click and paints nothing; draw_item clips
 * too, for PrintWindow). The static layer paints the content at the same
 * offset, clipped to the viewport (paint_details); a scroll drops it.
 */
_Static_assert(A_DN5 - A_DN0 + 1 == UH_MAX_NOTICES && ID_DN_ACT5 - ID_DN_ACT0 + 1 == UH_MAX_NOTICES,
               "one notice row (text + button) per possible notice");
_Static_assert(A_D_LEARNED - A_D_NET == UD_ROW_LEARNED && A_D_METHOD - A_D_NET == UD_ROW_METHOD,
               "one row mirror per info row, in the rows' order");
static ud_layout_t g_dl;              /* the content's geometry (apply_view: details_measure) */
static int g_scroll;                  /* the content y at the viewport's top */
static int g_wheel_acc;               /* ud_wheel's remainder (1/120 px) */
/* How a content control got the focus (btn_proc_inner WM_SETFOCUS). Both are
 * counters raised and lowered around one synchronous call, so they cannot go
 * stale: g_focus_by_mouse around a mouse button-down handed to the button,
 * g_focus_noscroll around the app's own SetFocus calls that must leave the
 * offset alone (the activation's restore, details_focus_fix's hand-on).
 * Focus from anything else (Tab, a screen reader's SetFocus, BM_CLICK)
 * scrolls the control into view. (BM_CLICK reveals in its own handler first;
 * the button-down it makes then counts as the mouse, harmlessly.) */
static int g_focus_by_mouse;
static int g_focus_noscroll;
static int g_dt_mode_w;               /* the method control's width (0: not laid out yet) */
static int g_dt_auto = 1;             /* g_auto as this layout pass read it (view_make): the method
                                         control's label, its width and the method tooltip agree */
static int g_click_shortcut;          /* do_click from a shortcut (F5), not from the control itself */
static unsigned g_clicks_run, g_clicks_blocked;   /* do_click (sim-keys reports them) */
static const char *g_click_why = "";  /* why the last refused click was refused */
static int g_click_last;
#define DTL_EDGE 384                   /* the right edge of the method control and "Yeniden tara" */
#define DTL_VALUE_X 136                /* the info rows' values */
#define DTL_VALUE_W 240

/* the window y (logical) of content y */
static int vy(int cy) { return UD_VIEW_TOP + cy - g_scroll; }

static RECT view_rect(void) { return rc(0, UD_VIEW_TOP, BASE_W, UD_VIEW_H); }

/* a control of Ayrıntılar' scrolling content */
static int ctl_scrolls(const ctl_t *c) {
    return (c->id >= ID_DN_ACT0 && c->id <= ID_DN_ACT5) || c->id == ID_CHANGE || c->id == ID_RESCAN;
}

/* the width of the "Yöntem" value: up to 8 px before the method control */
static int dt_method_w(void) {
    return g_dt_mode_w > 0 ? DTL_EDGE - g_dt_mode_w - 8 - DTL_VALUE_X : DTL_VALUE_W;
}

/* Site kontrolü's result card (V3-SPEC section 5): its top, its height and
 * whether the next hint sits under it, as apply_view last laid it out */
#define SC_CARD_Y 216
static int g_card_h;                  /* logical px; 0: no card (the empty hint shows) */
static usite_out_t g_card;               /* what it shows (usite_map; kind US_K_NONE: no card) */
static int g_site_err;                /* US_IN_* of the field's error line (US_IN_OK: none) */
static int g_field_edited;            /* the field's text changed since the last check was posted */

/* "Kontrol et" was posted: a checking card for the name until the
 * controller's test begins (site_seq moves past g_site_seq0) or the post is
 * answered / given up (pend_over) */
static pend_t g_site_pend;
static unsigned g_site_seq0;
static wchar_t g_site_pend_host[UI_HOST_CAP];
/* "İptal" was posted: no card until the test numbered g_cancel_seq has ended
 * (its code is no longer a busy one), a later test began, or the cancel is
 * answered / given up */
static pend_t g_site_cancel;
static unsigned g_cancel_seq;
static unsigned g_inv_hidden;         /* site_seq + 1 of a refused name the user has edited since */

static int site_code_busy(int c) {
    return c == SR_CHECKING || c == SR_SEARCHING || c == SR_HELD;
}

/* the pending test / cancel end when the controller's state shows their effect */
static void site_pend_check(const ui_state_t *st) {
    if (g_site_pend.on && (st->site_seq != g_site_seq0 || pend_over(&g_site_pend))) g_site_pend.on = 0;
    if (g_site_cancel.on && ((int)(st->site_seq - g_cancel_seq) > 0 ||
                             (st->site_seq == g_cancel_seq && !site_code_busy(st->site_code)) ||
                             pend_over(&g_site_cancel)))
        g_site_cancel.on = 0;
}

/* the field's error line: the user's input refused here, or (rarely: the
 * check here is the controller's own) by the controller; "" none */
static const wchar_t *site_err_text(void) {
    if (g_site_err != US_IN_OK) return us_input_error(g_site_err);
    return g_card.field_error ? us_input_error(US_IN_BAD) : L"";
}

static RECT a11y_rect(int i) {
    if (i >= A_DN0 && i <= A_DN5) {
        int k = i - A_DN0;
        /* inside notice row k, left of its button (empty and hidden when there is no row) */
        int in = k < g_dl.nnotice;
        return rc(52, vy(in ? g_dl.notice_y[k] : 0), 236, in ? g_dl.notice_h[k] : UD_NOTICE_H);
    }
    if (i >= A_D_SITE0 && i <= A_D_SITE7)
        return rc(24, vy(g_dl.sites_y + UD_SITE_H * (i - A_D_SITE0)), 352, UD_SITE_H);
    /* U3d: the switch captions, Sitelerim's rows, the confirmation's text */
    if (i >= A_S_CAP0 && i <= A_S_CAP2) {
        static const int y[US_SW_COUNT] = { US_Y_PAY, US_Y_START, US_Y_UPD };
        return rc(US_ROW_X + US_SW_TEXT_X, y[i - A_S_CAP0] + US_SW_CAP_Y, US_SW_CAP_W, 16);
    }
    if (i >= A_MS0 && i <= A_MS7) return rc(24, us_ms_row_y(i - A_MS0), US_MS_TRASH_X - 24, US_MS_ROW_H);
    if (i == A_MS_INTRO) return rc(24, US_MS_INTRO_Y, 352, US_MS_INTRO_H);
    if (i == A_UN_TEXT) return rc(24, US_UN_LEAD_Y, 352, US_UN_NOTE_Y + US_UN_NOTE_H - US_UN_LEAD_Y);
    if (i == A_SETTINGS) return rc(24, US_Y_VER, 264, US_NAV_H);   /* the version row, left of its button */
    if (i >= A_D_NET && i <= A_D_LEARNED) {
        int r = i - A_D_NET;
        /* "Yöntem": label and value, left of the method control that follows it */
        return rc(24, vy(g_dl.row_y[r]), r == UD_ROW_METHOD ? DTL_VALUE_X - 24 + dt_method_w() : 352,
                  g_dl.row_h[r] > 0 ? g_dl.row_h[r] : UD_ROW_H);
    }
    switch (i) {
    case A_TITLE:       return rc(52, 13, 300, 22);
    case A_HOME:        return rc(24, 92, 352, 222);   /* the glyph, the headline and the sub-line */
    case A_NOTICE:      return rc(24, 375, 240, 48);
    case A_D_HEAD:      return rc(24, vy(g_dl.rescan_y), 200, 32);
    case A_SITE_PROMPT: return rc(24, 64, 352, 20);
    case A_SITE_LABEL:  return rc(24, 92, 352, 40);    /* over the field: the label before it names it */
    case A_SITE_ERR:    return rc(24, 136, 352, 16);
    case A_SITE_RESULT: return rc(24, SC_CARD_Y, 352, g_card_h > 0 ? g_card_h : 32);
    case A_SITE_NEXT:   return rc(24, SC_CARD_Y + g_card_h + 12, 352, 20);
    default:            return rc(24, 358, 352, 104);
    }
}

/* the page an element is read on (A_TITLE: every pushed page) */
static int a11y_on(int i) {
    switch (i) {
    case A_TITLE:       return g_page != PG_HOME;
    case A_HOME:
    case A_NOTICE:      return g_page == PG_HOME;
    case A_SETTINGS:
    case A_S_CAP0: case A_S_CAP1: case A_S_CAP2:
                        return g_page == PG_SETTINGS;
    case A_MS_INTRO:
    case A_MS0: case A_MS1: case A_MS2: case A_MS3:
    case A_MS4: case A_MS5: case A_MS6: case A_MS7:
                        return g_page == PG_MYSITES;
    case A_UN_TEXT:     return g_page == PG_UNINSTALL;
    case A_SITE_PROMPT:
    case A_SITE_LABEL:
    case A_SITE_ERR:
    case A_SITE_RESULT:
    case A_SITE_NEXT:   return g_page == PG_SITE;
    default:            return g_page == PG_DETAILS;
    }
}

/* an empty text hides the element (nothing to read) */
static void a11y_set(int i, const wchar_t *text) {
    wchar_t cur[600];
    if (!g_a11y[i]) return;
    GetWindowTextW(g_a11y[i], cur, 600);
    if (wcscmp(cur, text)) SetWindowTextW(g_a11y[i], text);   /* raises a name-change event */
    ShowWindow(g_a11y[i], a11y_on(i) && text[0] ? SW_SHOWNA : SW_HIDE);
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

/*
 * Accessible descriptions (Site kontrolü, U3e): the result card's technical
 * verdict ("Teknik ayrıntı: dns_poison") and the field's error text are an
 * element's description, not its name. A STATIC / EDIT has no description of
 * its own, so it is set through Dynamic Annotation (IAccPropServices,
 * oleacc's CLSID_AccPropServices): the MSAA description that UI Automation
 * reads through its MSAA proxy. Like the announcements: nothing is created
 * unless an assistive technology is around (uia_ready). The service object is
 * NOT made by CoCreateInstance (U3g, V3-SPEC 16.27): that resolves the class
 * through the registry, whose per-user part (HKCU\Software\Classes) any
 * unprivileged process of the same user can write; how far COM honours it in
 * an elevated process is version-dependent and not ours to rely on - a
 * planted entry would load its DLL into us. oleacc.dll is loaded
 * from System32 (load_system_dll) and its own DllGetClassObject gives the
 * class factory (oleacc exports it on Windows 7 and later; only Windows 10/11
 * were checked here). COM itself (CoInitializeEx; ole32 is a KnownDLL on the
 * import allowlist) is still entered, on the UI thread only, for the
 * apartment the object lives in. oleacc stays loaded until the process ends.
 * Any failure: no descriptions, nothing else changes. A value that could not
 * be set is tried again on the next view update. When the window is destroyed
 * the annotations are cleared and the service released (acc_props_release).
 * The interface is declared here (older MinGW headers lack it); only the
 * methods used are typed.
 */
typedef struct acc_props acc_props;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(acc_props *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(acc_props *);
    ULONG (STDMETHODCALLTYPE *Release)(acc_props *);
    void *SetPropValue, *SetPropServer, *ClearProps;
    HRESULT (STDMETHODCALLTYPE *SetHwndProp)(acc_props *, HWND, DWORD, DWORD, GUID, VARIANT);
    HRESULT (STDMETHODCALLTYPE *SetHwndPropStr)(acc_props *, HWND, DWORD, DWORD, GUID, LPCWSTR);
    void *SetHwndPropServer;
    HRESULT (STDMETHODCALLTYPE *ClearHwndProps)(acc_props *, HWND, DWORD, DWORD, const GUID *, int);
} acc_props_vtbl;               /* IAccPropServices (oleacc.h), in its order */
struct acc_props { const acc_props_vtbl *lpVtbl; };

static const GUID g_propid_desc = { 0x4d48dfe4, 0xbd3f, 0x491f, { 0xa6, 0x48, 0x49, 0x2d, 0x6f, 0x20, 0xc5, 0x88 } };
static acc_props *g_accp;
static int g_accp_state;              /* 0 not tried, 1 usable, -1 not available */
/* --ui-preview: the descriptions asked for (shown by --sim-keys) */
static wchar_t g_pv_desc_card[US_TEXT], g_pv_desc_field[US_TEXT];

static int g_accp_com;                /* CoInitializeEx succeeded: CoUninitialize on release */

static acc_props *acc_props_get(void) {
    static const GUID clsid = { 0xb5f8350b, 0x0548, 0x48b1, { 0xa6, 0xee, 0x88, 0xbd, 0x00, 0xb4, 0xa5, 0xe7 } };
    static const GUID iid = { 0x6e26e776, 0x04f0, 0x495d, { 0x80, 0xe4, 0x33, 0x30, 0x35, 0x2e, 0x31, 0x69 } };
    /* IID_IClassFactory, spelled out so no uuid library is needed */
    static const GUID iid_cf = { 0x00000001, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
    typedef HRESULT (STDAPICALLTYPE *get_class_fn)(REFCLSID, REFIID, void **);
    HRESULT hr;
    HMODULE oleacc;
    get_class_fn get_class;
    IClassFactory *cf = NULL;
    void *p = NULL;
    if (g_accp_state) return g_accp_state > 0 ? g_accp : NULL;
    if (!uia_ready()) return NULL;    /* no assistive technology yet: ask again next time */
    g_accp_state = -1;
    oleacc = load_system_dll(L"oleacc.dll");
    get_class = oleacc ? (get_class_fn)(void *)GetProcAddress(oleacc, "DllGetClassObject") : NULL;
    if (!get_class) return NULL;
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return NULL;
    g_accp_com = SUCCEEDED(hr);
    if (SUCCEEDED(get_class(&clsid, &iid_cf, (void **)&cf)) && cf) {
        if (FAILED(cf->lpVtbl->CreateInstance(cf, NULL, &iid, &p))) p = NULL;
        cf->lpVtbl->Release(cf);
    }
    if (!p) {
        if (g_accp_com) CoUninitialize();
        g_accp_com = 0;
        return NULL;
    }
    g_accp = (acc_props *)p;
    g_accp_state = 1;
    return g_accp;
}

/* the window goes: every annotation we set is removed, the service released */
static void acc_props_release(void) {
    if (g_accp) {
        HWND hw[2];
        hw[0] = g_a11y[A_SITE_RESULT];
        hw[1] = g_edit;
        for (int i = 0; i < 2; i++)
            if (hw[i]) g_accp->lpVtbl->ClearHwndProps(g_accp, hw[i], (DWORD)OBJID_CLIENT, CHILDID_SELF, &g_propid_desc, 1);
        g_accp->lpVtbl->Release(g_accp);
        g_accp = NULL;
    }
    if (g_accp_com) CoUninitialize();
    g_accp_com = 0;
    g_accp_state = 0;
}

/* h's description becomes s ("" none); last: what was set on h (n chars) */
static void acc_desc(HWND h, const wchar_t *s, wchar_t *last, int n, wchar_t *pv) {
    acc_props *p;
    HRESULT hr;
    if (g_ui_preview && pv) {
        _snwprintf(pv, US_TEXT - 1, L"%ls", s);
        pv[US_TEXT - 1] = 0;
    }
    if (!h || !wcscmp(last, s)) return;
    p = acc_props_get();
    if (!p) return;                   /* not set: tried again on the next update */
    hr = s[0] ? p->lpVtbl->SetHwndPropStr(p, h, (DWORD)OBJID_CLIENT, CHILDID_SELF, g_propid_desc, s)
              : p->lpVtbl->ClearHwndProps(p, h, (DWORD)OBJID_CLIENT, CHILDID_SELF, &g_propid_desc, 1);
    if (FAILED(hr)) return;
    _snwprintf(last, n - 1, L"%ls", s);
    last[n - 1] = 0;
}

static const wchar_t *page_title(int p) {
    return p == PG_DETAILS ? L"Ayrıntılar" : p == PG_SETTINGS ? L"Ayarlar" : p == PG_SITE ? L"Site kontrolü"
         : p == PG_MYSITES ? US_T_MYSITES : p == PG_UNINSTALL ? US_UN_TITLE : L"TurkishDPI";
}

/* home's mirror: "{headline}. {sub-line}" (V3-SPEC 6.1) */
static void home_sentence(const uh_out_t *uo, wchar_t *b, int n) {
    _snwprintf(b, n - 1, L"%ls%ls%ls%ls", uo->head, stop(uo->head), uo->sub[0] ? L" " : L"", uo->sub);
    b[n - 1] = 0;
}

/* the DNS server's address and mode (the "DNS" row's tooltip and mirror) */
static void dns_detail(const ui_state_t *st, wchar_t *out, int n) {
    wchar_t ip[32];
    out[0] = 0;
    if (st->preset < 0 || st->dns < 0 || st->dns >= DNS_SERVER_COUNT) return;
    MultiByteToWideChar(CP_ACP, 0, DNS_SERVERS[st->dns].v4, -1, ip, 32);
    ip[31] = 0;
    _snwprintf(out, n - 1, L"Adres %ls, port %u. %ls", ip, (unsigned)DNS_SERVERS[st->dns].port,
               st->hybrid ? L"Hibrit: her soru sistemin DNS'ine de sorulur, ilk güvenilir yanıt kullanılır."
                          : L"Düz: sorular yalnızca bu sunucuya gider.");
    out[n - 1] = 0;
}

/* why the method was chosen (the "Yöntem" row's tooltip and mirror; "" none) */
static void method_detail(const ui_state_t *st, wchar_t *out, int n) {
    out[0] = 0;
    if (st->preset < 0 || st->preset >= PRESET_COUNT) return;
    if (st->reason[0])
        _snwprintf(out, n - 1, L"%ls: %ls", g_dt_auto ? L"Otomatik seçildi" : L"Elle seçildi", st->reason);
    else if (!g_dt_auto) _snwprintf(out, n - 1, L"%ls", L"Elle seçildi");
    out[n - 1] = 0;
}

/* Ayrıntılar' mirrors (b: a scratch buffer of n) */
static void details_mirrors(const ui_state_t *st, wchar_t *b, int n) {
    wchar_t v[200], d[200];
    int nt = st->ntargets < 0 ? 0 : st->ntargets > PROBE_MAX_HOSTS ? PROBE_MAX_HOSTS : st->ntargets;
    _snwprintf(b, n - 1, L"Ağ: %ls.", ud_network_known(st->network) ? st->network : L"bilinmiyor");
    b[n - 1] = 0;
    a11y_set(A_D_NET, b);
    method_detail(st, d, 200);
    _snwprintf(b, n - 1, L"Yöntem: %ls.%ls%ls%ls",
               st->preset >= 0 && st->preset < PRESET_COUNT ? PRESETS[st->preset].name : L"bilinmiyor",
               d[0] ? L" " : L"", d, d[0] ? L"." : L"");
    b[n - 1] = 0;
    a11y_set(A_D_METHOD, b);
    if (ud_speed(st->avg_ms) == UD_SPEED_NONE) {
        _snwprintf(b, n - 1, L"%ls", L"Hız: bilinmiyor.");
    } else {
        _snwprintf(b, n - 1, L"Hız: %d ms, %ls; test sitelerine TCP ve TLS kurulumunun ortalaması.", st->avg_ms,
                   ud_speed_word(ud_speed(st->avg_ms)));
    }
    b[n - 1] = 0;
    a11y_set(A_D_SPEED, b);
    dns_detail(st, d, 200);
    if (d[0]) {
        if (st->dns_ms > 0)
            _snwprintf(b, n - 1, L"DNS: %ls, %d ms. %ls", DNS_SERVERS[st->dns].name, st->dns_ms, d);
        else
            _snwprintf(b, n - 1, L"DNS: %ls. %ls", DNS_SERVERS[st->dns].name, d);
    } else {
        _snwprintf(b, n - 1, L"%ls", L"DNS: bilinmiyor.");
    }
    b[n - 1] = 0;
    a11y_set(A_D_DNS, b);
    ud_learned_text(st->learned, PRESET_COUNT, v, 200);
    _snwprintf(b, n - 1, L"Öğrenilen: %ls.", v);
    b[n - 1] = 0;
    a11y_set(A_D_LEARNED, b);
    a11y_set(A_D_HEAD, L"Test siteleri");
    for (int i = 0; i < PROBE_MAX_HOSTS; i++) {
        if (i < nt) ud_site_mirror(st->target[i], st->target_ok[i], st->target_ms[i], b, n);
        else wcscpy(b, i == 0 ? L"Test sitesi yok" : L"");
        a11y_set(A_D_SITE0 + i, b);
    }
}

/* The same words the paint_* functions draw, as sentences. */
static void a11y_update(const ui_state_t *st, const uh_out_t *uo) {
    wchar_t b[600];

    CNT(g_cnt_a11y);
    a11y_set(A_TITLE, page_title(g_page));
    home_sentence(uo, b, 600);
    a11y_set(A_HOME, b);
    a11y_set(A_NOTICE, uo->nnotice ? uo->notice[0].text : L"");
    for (int k = 0; k < UH_MAX_NOTICES; k++)   /* Ayrıntılar: every notice, each before its button */
        a11y_set(A_DN0 + k, k < uo->nnotice ? uo->notice[k].text : L"");

    /* details: each row as "label: value" (the full values: what the
     * painted rows shorten, the tooltips add, is here), then the sites */
    details_mirrors(st, b, 600);

    /* Site kontrolü: the prompt; the label right before the field is the
     * field's accessible name; its error line; the card as "title.
     * sentence" (or the empty hint); the next hint under a blocked card */
    a11y_set(A_SITE_PROMPT, US_PROMPT);
    a11y_set(A_SITE_LABEL, US_FIELD_NAME);
    a11y_set(A_SITE_ERR, site_err_text());
    if (g_card.kind != US_K_NONE) {
        _snwprintf(b, 599, L"%ls%ls %ls", g_card.title, stop(g_card.title), g_card.text);
        b[599] = 0;
        a11y_set(A_SITE_RESULT, b);
    } else {
        a11y_set(A_SITE_RESULT, US_HINT);
    }
    a11y_set(A_SITE_NEXT, g_card.kind != US_K_NONE && g_card.next ? US_NEXT : L"");
    {
        static wchar_t set_card[US_TEXT], set_field[US_TEXT];
        acc_desc(g_a11y[A_SITE_RESULT], g_card.desc, set_card, US_TEXT, g_pv_desc_card);
        acc_desc(g_edit, site_err_text(), set_field, US_TEXT, g_pv_desc_field);
    }

    {
        /* Ayarlar' version row: what it shows (and why an update failed),
         * then when GitHub was last asked and the licence line of 2.x */
        wchar_t upd[160];
        update_line(st, upd, 160);
        _snwprintf(b, 599, L"%ls%ls %ls. TurkishDPI " TURKISHDPI_VERSION_W
                   L", Apache-2.0, kendi motoru, Shroudly çekirdeğinden.", g_us.ver_mirror, stop(g_us.ver_mirror), upd);
        b[599] = 0;
        a11y_set(A_SETTINGS, b);
    }
    for (int k = 0; k < US_SW_COUNT; k++) a11y_set(A_S_CAP0 + k, us_sw_caption(k));
    {
        /* Sitelerim: the intro (or the empty text), then each row */
        int idx[US_MS_MAX], n = ms_rows(st, idx);
        a11y_set(A_MS_INTRO, n ? US_MS_INTRO : US_MS_EMPTY);
        for (int k = 0; k < US_MS_MAX; k++) {
            if (k < n) {
                const wchar_t *h = st->target[idx[k]];
                us_ms_mirror(h, st->target_ok[idx[k]], st->target_ms[idx[k]], ms_removing(st, h), b, 600);
            } else {
                b[0] = 0;
            }
            a11y_set(A_MS0 + k, b);
        }
    }
    us_un_sentence(b, 600);
    a11y_set(A_UN_TEXT, b);
}

/* ---------- Ayarlar (U3d): the row model from uisettings.c ---------- */
/* the update notice's step, as home maps it (home_input) */
static int upd_step(const ui_state_t *st) {
    if (!st->update_tag[0]) return UH_UPD_NONE;
    switch (st->update_state) {
    case UPD_UI_BUSY:   return shown_tag(st)[0] ? UH_UPD_BUSY : UH_UPD_CHECKING;
    case UPD_UI_FAILED: return UH_UPD_FAILED;
    case UPD_UI_STAGED: return UH_UPD_STAGED;
    default:            return UH_UPD_OFFER;
    }
}

static void settings_map(const ui_state_t *st) {
    us_in_t in;
    int idx[US_MS_MAX];
    memset(&in, 0, sizeof(in));
    in.nsites = ms_rows(st, idx);
    in.payment_on = g_payment_shown != 0;
    in.autostart = ui_autostart();
    in.autoupd = ui_autoupd();
    in.upd = upd_step(st);
    in.current = st->update_current != 0;   /* the last completed check said "up to date" */
    in.version = TURKISHDPI_VERSION_W;
    in.tag = shown_tag(st);
    in.why = st->update_why;
    us_map(&in, &g_us);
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

static void details_place(void);

static void layout(void) {
    for (int i = 0; i < NCTL; i++) {
        RECT r = ctl_rect(&g_ctl[i]);
        if (g_ctl[i].hwnd)
            MoveWindow(g_ctl[i].hwnd, r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE);
    }
    for (int i = 0; i < A_COUNT; i++) {
        RECT r = a11y_rect(i);
        if (g_a11y[i]) MoveWindow(g_a11y[i], r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE);
    }
    if (g_edit) {   /* inside the field's frame (24, 92, 352, 40; paint_site_live), 12 px in */
        RECT r = rc(36, 92, 328, 40);
        int fh = S(20);
        MoveWindow(g_edit, r.left, r.top + (r.bottom - r.top - fh) / 2, r.right - r.left, fh, FALSE);
        /* margins from the font, now that the box has its size: an edit
         * shrinks font margins that do not fit, and it was 10x10 px when the
         * font was set (and keeps the old scale's margins after a DPI change) */
        SendMessageW(g_edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(EC_USEFONTINFO, EC_USEFONTINFO));
    }
    details_place();                   /* the content's regions in device px, the tooltips */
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
    int page, mode_auto, autostart_shown, pay_shown, upd_shown;
    int home[5];                   /* what only the window knows (home_input) */
    int site[4];                   /* ... and Site kontrolü (site_pend_check): pending test, cancel, error */
    int ms_removing;               /* U3d: Sitelerim rows whose removal waits (bit k = row k) */
    int un_armed;                  /* U3g: "Kaldır" is armed (its name loses ", bekleyin") */
    unsigned long cnt[5];         /* engine counters, compared apart (last member) */
} view_t;
#define VIEW_CORE ((int)offsetof(view_t, cnt))
static view_t g_shown;
static int g_shown_valid;
static int un_ok_armed(void);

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
    v->autostart_shown = ui_autostart();
    {
        int idx[US_MS_MAX], n = ms_rows(&v->st, idx);
        ms_pend_expire(&v->st);    /* U3g: here, not in paint */
        for (int k = 0; k < n; k++)
            if (ms_removing(&v->st, v->st.target[idx[k]])) v->ms_removing |= 1 << k;
    }
    v->pay_shown = g_payment_shown != 0;
    v->upd_shown = ui_autoupd();
    v->home[0] = g_still_trying;
    v->home[1] = g_fr_scan_seen;
    v->home[2] = g_fr_dismissed;
    v->home[3] = g_updated_dismissed;
    v->home[4] = conflict_box_open();   /* the question's box appeared / went: "Soruyu göster" */
    site_pend_check(&v->st);
    v->site[0] = g_site_pend.on;
    v->site[1] = g_site_cancel.on;
    v->site[2] = g_site_err;
    v->site[3] = (int)g_inv_hidden;
    v->un_armed = un_ok_armed();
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
 * animation invalidates only its own rectangle; the live layer (paint_live)
 * draws every frame over the cached static layer.
 *
 * Wired: the switch knob (switch 150, out); on home the status glyph
 * (protection turns on: ring-complete 300 out, status 200 in-out busy -> ok,
 * check-in 150 out; busy -> warn / error: status-settle 240 in-out; any other
 * change: status 200 in-out; a determinate step: progress 300 out; the
 * indeterminate arc: spin-turn 1200 per turn, linear, at most fps.spin-cap,
 * still 3/4 arc after spin-max), the headline / sub-line swap (text-out 100
 * + text-in 150, out, colour toward the background, no movement; numbers in
 * place), the notice (notice-in 200, notice-out 150, reflow: swap-out 150 then
 * swap-in 200; the one-time note: note-hold 6000 or the first click, then
 * note-fade 150), and the page crossfade (page 200, out). UI thread only. */
#define TIMER_MOTION 5
static int g_motion_timer;            /* TIMER_MOTION is set */
static int g_reduced;                 /* reduced motion */
static int g_spin_on;                 /* the indeterminate arc is shown */
static motion_ms_t g_spin_start;      /* ... since */
static long long g_spin_frame = -1;   /* the last frame number painted (fps cap) */
static int g_spin_still;              /* the still arc after spin-max is drawn */
#define NKNOB 3                       /* ID_T_START .. ID_T_UPD */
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
    return id >= ID_T_START && id <= ID_T_UPD ? id - ID_T_START : -1;
}

/* the switch track (and its knob) inside the switch control's own rectangle;
 * draw_item draws it there, the motion clock invalidates it (+4) */
static RECT knob_track(RECT r) {
    /* V3-SPEC 6.2 (U3d): size.switch 40 x 20 at x 336 of the window, 18 below
     * the row's top (US_SW_X / US_SW_Y in the row) */
    RECT t = { S(US_SW_X), S(US_SW_Y), S(US_SW_X + TOK_SIZE_SWITCH_WIDTH), S(US_SW_Y + TOK_SIZE_SWITCH_HEIGHT) };
    (void)r;
    return t;
}

/* home's live places (V3-SPEC 2.1) */
static RECT glyph_rect(void) { return rc(152, 92, TOK_SIZE_GLYPH_RING, TOK_SIZE_GLYPH_RING); }
/* line 34 (type.display), but the Display cut is 35 px from ascent to descent:
 * 36 keeps the descenders (ç, ş) unclipped; the sub-line starts at 254 */
static RECT head_rect(void) { return rc(24, 212, 352, 36); }
static RECT sub_rect(void) { return rc(24, 254, 352, 60); }
static RECT notice_rect(void) { return rc(24, 375, 352, TOK_SIZE_NOTICE_HEIGHT); }

static int spin_moving(motion_ms_t now) {
    return g_spin_on && !g_reduced && now - g_spin_start < TOK_MOTION_DURATION_SPIN_MAX;
}

/* What home shows: the target of every home animation. */
static uh_out_t g_hout;
static int g_hout_valid;
/* The notice (UH_N_* id, -1 none) each notice button was laid out for
 * (apply_view): a click acts on that notice, wherever the list has moved
 * it since - never on whatever now holds the button's index. */
enum { NS_HOME_ACT, NS_HOME_CLOSE, NS_DN_ACT0, NS_COUNT = NS_DN_ACT0 + UH_MAX_NOTICES };
static int g_laid_notice[NS_COUNT] = { -1, -1, -1, -1, -1, -1, -1, -1 };
/* ... and its action (UH_NA_*) then: a click runs only while the notice still has it */
static int g_laid_action[NS_COUNT];
_Static_assert(NS_COUNT == 8, "g_laid_notice's initialiser has one -1 per slot");

/* -- status glyph -- */
enum { GA_NONE, GA_SIGNATURE, GA_STATUS, GA_SETTLE, GA_PROGRESS };
typedef struct {
    int kind;                         /* GA_* */
    motion_ms_t t0;
    int from_v, from_tone;            /* the glyph it comes from */
    double from_arc;
} glyph_anim_t;
static glyph_anim_t g_ga;
static int g_gl_v = -1, g_gl_tone;    /* the glyph shown (at rest: exactly this) */
static double g_gl_arc;               /* UH_GL_BUSY: its arc, a fraction of a turn */

static int ga_duration(int kind) {
    switch (kind) {
    case GA_SIGNATURE: return TOK_MOTION_DURATION_RING_COMPLETE + TOK_MOTION_DURATION_STATUS +
                              TOK_MOTION_DURATION_CHECK_IN;
    case GA_SETTLE:    return TOK_MOTION_DURATION_STATUS_SETTLE;
    case GA_PROGRESS:  return TOK_MOTION_DURATION_PROGRESS;
    case GA_STATUS:    return TOK_MOTION_DURATION_STATUS;
    default:           return 0;
    }
}

static COLORREF lerp_c(COLORREF a, COLORREF b, double t) {
    return (COLORREF)motion_lerp_rgb(a, b, t);
}

static double ease(motion_curve_t c, double num, double den) {
    return motion_ease(c, den > 0 ? num / den : 1.0);
}

/* the arc a glyph stands on: busy its fraction, the indeterminate wait a
 * quarter (where a transition starts from), anything else the full ring */
static double glyph_arc_of(int v, double busy_arc) {
    return v == UH_GL_BUSY ? busy_arc : v == UH_GL_BUSY_IND ? 0.25 : 1.0;
}

/* The glyph at now: the look at rest, or the frame of the running animation. */
static void glyph_look(motion_ms_t now, glyph_look_t *l) {
    int v = g_gl_v, bold;
    COLORREF ring = tone_color(g_gl_tone), disc = tone_tint(g_gl_tone), fr, fd;
    motion_ms_t t;
    int d;
    memset(l, 0, sizeof(*l));
    l->mark = -1;
    l->spin = -1;
    l->ring = ring;
    l->disc = disc;
    if (glyph_busy(v)) {
        l->track = 1;
        if (v == UH_GL_BUSY) {
            l->arc = g_gl_arc;
        } else if (g_preview_shot) {
            if (g_reduced) l->still = 1;
            else l->spin = 310.0;    /* a fixed angle: reproducible pictures */
        } else if (spin_moving(now)) {
            l->spin = fmod(270.0 + 360.0 * motion_cycle(g_spin_start, now, TOK_MOTION_DURATION_SPIN_TURN), 360.0);
        } else {
            l->still = 1;
        }
    } else {
        l->full = 1;
        l->mark = glyph_mark(v, &l->mark_bold);
        l->mark_col = ring;
    }
    if (g_ga.kind == GA_NONE) return;
    t = now - g_ga.t0;
    d = ga_duration(g_ga.kind);
    if (t < 0) t = 0;
    if (t >= d) return;               /* the last frame is the rest look */
    fr = tone_color(g_ga.from_tone);
    fd = tone_tint(g_ga.from_tone);
    switch (g_ga.kind) {
    case GA_PROGRESS:
        l->arc = g_ga.from_arc + (g_gl_arc - g_ga.from_arc) * ease(MOTION_OUT, (double)t, d);
        break;
    case GA_SIGNATURE: {
        const int R = TOK_MOTION_DURATION_RING_COMPLETE, C = TOK_MOTION_DURATION_STATUS;
        l->spin = -1;
        l->still = 0;
        if (t < R) {                  /* the arc completes the ring, still busy */
            l->full = 0;
            l->track = 1;
            l->arc = g_ga.from_arc + (1.0 - g_ga.from_arc) * ease(MOTION_OUT, (double)t, R);
            l->ring = fr;
            l->disc = fd;
            l->mark = -1;
        } else if (t < R + C) {       /* the closed ring turns to ok */
            double q = ease(MOTION_IN_OUT, (double)(t - R), C);
            l->full = 1;
            l->ring = lerp_c(fr, ring, q);
            l->disc = lerp_c(fd, disc, q);
            l->mark = -1;
        } else {                      /* the check fades in from the disc */
            l->mark_col = lerp_c(disc, ring, ease(MOTION_OUT, (double)(t - R - C), TOK_MOTION_DURATION_CHECK_IN));
        }
        break;
    }
    case GA_SETTLE: {
        int a = d * 2 / 3;
        if (t < a) {                  /* the arc fills while the colour turns */
            double p = ease(MOTION_IN_OUT, (double)t, a);
            l->full = 0;
            l->track = 1;
            l->spin = -1;
            l->still = 0;
            l->arc = g_ga.from_arc + (1.0 - g_ga.from_arc) * p;
            l->ring = lerp_c(fr, ring, p);
            l->disc = lerp_c(fd, disc, p);
            l->mark = -1;
        } else {                      /* then the mark fades in from the tint */
            l->mark_col = lerp_c(disc, ring, ease(MOTION_IN_OUT, (double)(t - a), d - a));
        }
        break;
    }
    case GA_STATUS: {
        double q = ease(MOTION_IN_OUT, (double)t, d);
        l->ring = lerp_c(fr, ring, q);
        l->disc = lerp_c(fd, disc, q);
        if (glyph_busy(g_ga.from_v) || glyph_busy(v)) {
            double a0 = g_ga.from_arc, a1 = glyph_arc_of(v, g_gl_arc);
            l->arc = a0 + (a1 - a0) * q;
            l->full = l->arc >= 0.9995;
            l->track = 1;
            l->spin = -1;
            l->still = 0;
        }
        if (q < 0.5) {                /* the old mark sinks into the disc ... */
            l->mark = glyph_mark(g_ga.from_v, &bold);
            l->mark_bold = bold;
            l->mark_col = lerp_c(fr, l->disc, q * 2);
        } else {                      /* ... and the new one rises from it */
            l->mark = glyph_mark(v, &bold);
            l->mark_bold = bold;
            l->mark_col = lerp_c(l->disc, ring, (q - 0.5) * 2);
        }
        break;
    }
    }
}

/* -- headline / sub-line -- */
typedef struct {
    int on;
    motion_ms_t t0;
    int head, sub;                    /* which of the two swaps */
    const wchar_t *old_head;          /* a literal of uihome.c */
    wchar_t old_sub[UH_TEXT];
} text_anim_t;
static text_anim_t g_ta;

/* the text and its colour at now; which: 0 headline, 1 sub-line */
static const wchar_t *text_look(int which, motion_ms_t now, COLORREF base, COLORREF *col) {
    const wchar_t *cur = which ? g_hout.sub : g_hout.head;
    motion_ms_t t;
    *col = base;
    if (!g_ta.on || !(which ? g_ta.sub : g_ta.head)) return cur;
    t = now - g_ta.t0;
    if (t < 0) t = 0;
    if (t < TOK_MOTION_DURATION_TEXT_OUT) {
        *col = lerp_c(base, P->bg, ease(MOTION_OUT, (double)t, TOK_MOTION_DURATION_TEXT_OUT));
        return which ? g_ta.old_sub : g_ta.old_head;
    }
    t -= TOK_MOTION_DURATION_TEXT_OUT;
    if (t < TOK_MOTION_DURATION_TEXT_IN)
        *col = lerp_c(P->bg, base, ease(MOTION_OUT, (double)t, TOK_MOTION_DURATION_TEXT_IN));
    return cur;
}

/* -- notice -- */
enum { NA_NONE, NA_IN, NA_OUT, NA_SWAP };
typedef struct {
    int phase;                        /* NA_* */
    motion_ms_t t0;
    int out_ms;                       /* NA_OUT: notice-out, or note-fade for the one-time note */
    uh_notice_t old;                  /* NA_OUT / NA_SWAP: the notice leaving */
} notice_anim_t;
static notice_anim_t g_na;

static int na_duration(void) {
    switch (g_na.phase) {
    case NA_IN:   return TOK_MOTION_DURATION_NOTICE_IN;
    case NA_OUT:  return g_na.out_ms;
    case NA_SWAP: return TOK_MOTION_DURATION_NOTICE_SWAP_OUT + TOK_MOTION_DURATION_NOTICE_SWAP_IN;
    default:      return 0;
    }
}

/* The notice drawn at now (NULL none) and how far it is in: 0 the
 * background, 1 fully there. *target: the same for the notice home shows
 * now (its buttons): 0 while another one is leaving. */
static const uh_notice_t *notice_look(motion_ms_t now, double *a, double *target) {
    const uh_notice_t *cur = g_hout_valid && g_hout.nnotice ? &g_hout.notice[0] : NULL;
    motion_ms_t t = now - g_na.t0;
    if (t < 0) t = 0;
    *a = *target = 1.0;
    if (g_na.phase == NA_NONE || t >= na_duration()) return cur;
    switch (g_na.phase) {
    case NA_IN:
        *a = *target = ease(MOTION_OUT, (double)t, TOK_MOTION_DURATION_NOTICE_IN);
        return cur;
    case NA_OUT:
        *a = 1.0 - ease(MOTION_OUT, (double)t, g_na.out_ms);
        *target = 0;
        return &g_na.old;
    default:
        if (t < TOK_MOTION_DURATION_NOTICE_SWAP_OUT) {
            *a = 1.0 - ease(MOTION_OUT, (double)t, TOK_MOTION_DURATION_NOTICE_SWAP_OUT);
            *target = 0;
            return &g_na.old;
        }
        *a = *target = ease(MOTION_OUT, (double)(t - TOK_MOTION_DURATION_NOTICE_SWAP_OUT),
                            TOK_MOTION_DURATION_NOTICE_SWAP_IN);
        return cur;
    }
}

static COLORREF notice_tint(int tone) {
    return tone == UH_NT_ERROR ? P->tint_error : tone == UH_NT_WARN ? P->tint_warn : P->tint_busy;
}

static COLORREF notice_color(int tone) {
    return tone == UH_NT_ERROR ? P->error : tone == UH_NT_WARN ? P->warn : P->busy;
}

/* the notice's fill at now where its buttons are (their "under" colour) */
static COLORREF notice_fill_now(void) {
    double a, ta;
    const uh_notice_t *n = notice_look(now_ms(), &a, &ta);
    return n ? lerp_c(P->bg, notice_tint(n->tone), a) : P->bg;
}

/* -- page crossfade -- */
typedef struct {
    int on;
    motion_ms_t t0;
    HWND ov;                          /* the overlay child that shows the blend */
    HBITMAP bmp[3];                   /* the old page, the new page, the blend */
    unsigned int *bits[3];
    int w, h;
} xfade_t;
static xfade_t g_xf;

static unsigned long long g_page_at, g_xf_done_at;   /* page switched / crossfade ended (GetTickCount64) */

/* U3g: the overlay is a picture, not content. As the top child it would be
 * the first element UI Automation lists (an empty "pane") for the 200 ms it
 * exists; while an assistive technology is around (acc_props_get) its MSAA
 * state says invisible + off-screen, so UIA reports IsOffscreen (measured with
 * a UIA client on the preview: 11 of 12 overlays; INVISIBLE alone was not
 * enough) and screen readers skip it in their reading order. It stays in the
 * raw tree - removing it would need an own UIA provider. Cleared before the
 * window goes (on 0: only if the service is there). */
static void xf_annotate(int on) {
    static const GUID propid_state = { 0xa8d4d5b0, 0x0a21, 0x42d0, { 0xa5, 0xc0, 0x51, 0x4e, 0x98, 0x4f, 0x45, 0x7b } };
    acc_props *p = on ? acc_props_get() : g_accp;
    if (!p || !g_xf.ov) return;
    if (on) {
        VARIANT v;
        memset(&v, 0, sizeof v);       /* VariantInit is oleaut32's: not imported */
        v.vt = VT_I4;
        v.lVal = STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN;
        p->lpVtbl->SetHwndProp(p, g_xf.ov, (DWORD)OBJID_CLIENT, CHILDID_SELF, propid_state, v);
    } else {
        p->lpVtbl->ClearHwndProps(p, g_xf.ov, (DWORD)OBJID_CLIENT, CHILDID_SELF, &propid_state, 1);
    }
}

static void xf_free(void) {
    if (g_xf.on) g_xf_done_at = GetTickCount64();
    if (g_xf.ov) xf_annotate(0);
    if (g_xf.ov) DestroyWindow(g_xf.ov);
    g_xf.ov = NULL;
    for (int i = 0; i < 3; i++) {
        if (g_xf.bmp[i]) DeleteObject(g_xf.bmp[i]);
        g_xf.bmp[i] = NULL;
        g_xf.bits[i] = NULL;
    }
    g_xf.on = 0;
}

/* The crossfade's pictures were taken in the old theme / scale / size: a
 * theme, high-contrast, DPI or size change during it ends it at once (the
 * overlay freed, the page underneath painted in the new look). */
static void xf_end(void) {
    if (!g_xf.on && !g_xf.ov) return;
    xf_free();
    if (g_wnd) InvalidateRect(g_wnd, NULL, FALSE);
}

/* -- Site kontrolü's result card (V3-SPEC sections 5, 8) --
 * One card at a time: it fades in from the page (result, 200 out); another
 * card replaces it with the old one fading out (result-out 100) and the new
 * one in (result-in 150); a card that is removed (cancel, a new test of the
 * same kind) goes at once. A new step of the same search keeps the card and
 * moves its progress bar (progress 300 out). Fading = the colours lerp from
 * bg.base, no movement. */
#define SC_TEXT_X 76                  /* the text column: after the 24 px glyph at 40 and a 12 px gap */
#define SC_TEXT_W 284                 /* ... to the card's padding (360) */
#define SC_TEXT_W_CANCEL 225          /* ... beside "İptal" (section 5) */
typedef struct {
    usite_out_t o;                       /* what it says (usite_map) */
    int h;                            /* its height (logical px) */
    int tw;                           /* the text column's width */
    int lines;                        /* the sentence's lines, 1..3 */
    int brk[2];                       /* where lines 2 and 3 begin (uh_wrap) */
    wchar_t text[US_TEXT];            /* the sentence as drawn (uh_fit_words) */
} card_t;
static card_t g_cd;                   /* the card shown (o.kind US_K_NONE: none) */
enum { CA_NONE, CA_IN, CA_SWAP };
static struct { int phase; motion_ms_t t0; card_t old; } g_ca;
static motion_t g_bar;                /* the card's progress bar, 0..1 */

static int ca_duration(void) {
    return g_ca.phase == CA_IN ? TOK_MOTION_DURATION_RESULT
         : g_ca.phase == CA_SWAP ? TOK_MOTION_DURATION_RESULT_OUT + TOK_MOTION_DURATION_RESULT_IN : 0;
}

/* The card drawn at now (NULL: none, the empty hint shows) and how far it
 * is in: 0 the page, 1 fully there. */
static const card_t *card_look(motion_ms_t now, double *a) {
    const card_t *cur = g_cd.o.kind != US_K_NONE ? &g_cd : NULL;
    motion_ms_t t = now - g_ca.t0;
    if (t < 0) t = 0;
    *a = 1.0;
    if (g_ca.phase == CA_IN && t < TOK_MOTION_DURATION_RESULT) {
        *a = ease(MOTION_OUT, (double)t, TOK_MOTION_DURATION_RESULT);
    } else if (g_ca.phase == CA_SWAP && t < TOK_MOTION_DURATION_RESULT_OUT) {
        *a = 1.0 - ease(MOTION_OUT, (double)t, TOK_MOTION_DURATION_RESULT_OUT);
        return &g_ca.old;
    } else if (g_ca.phase == CA_SWAP && t < TOK_MOTION_DURATION_RESULT_OUT + TOK_MOTION_DURATION_RESULT_IN) {
        *a = ease(MOTION_OUT, (double)(t - TOK_MOTION_DURATION_RESULT_OUT), TOK_MOTION_DURATION_RESULT_IN);
    }
    return cur;
}

/* the card's fill at now where "İptal" sits (its "under" colour) */
static COLORREF card_fill_now(void) {
    double a;
    const card_t *c = card_look(now_ms(), &a);
    return c ? lerp_c(P->bg, P->surface, a) : P->bg;
}

/* the card, the next hint under it and "İptal" changed */
static void card_invalidate(void) {
    RECT r = rc(24, SC_CARD_Y, 352, 463 - SC_CARD_Y);
    if (g_wnd) InvalidateRect(g_wnd, &r, FALSE);
    if (ctl(ID_SITE_CANCEL)->hwnd) InvalidateRect(ctl(ID_SITE_CANCEL)->hwnd, NULL, FALSE);
}

static void motion_kick(void) {
    int need = g_spin_on && spin_moving(now_ms());
    for (int i = 0; i < NKNOB; i++) need = need || g_knob[i].running;
    need = need || g_ga.kind != GA_NONE || g_ta.on || g_na.phase != NA_NONE || g_xf.on;
    need = need || g_ca.phase != CA_NONE || g_bar.running;
    if (need && !g_motion_timer && motion_allowed() && SetTimer(g_wnd, TIMER_MOTION, TOK_MOTION_DURATION_TICK, NULL))
        g_motion_timer = 1;
}

/* the live layer changed in r (the static layer did not) */
static void live_invalidate(RECT r) {
    if (g_wnd) InvalidateRect(g_wnd, &r, FALSE);
}

static void notice_invalidate(void) {
    live_invalidate(notice_rect());
    if (ctl(ID_N_ACT)->hwnd) InvalidateRect(ctl(ID_N_ACT)->hwnd, NULL, FALSE);
    if (ctl(ID_N_CLOSE)->hwnd) InvalidateRect(ctl(ID_N_CLOSE)->hwnd, NULL, FALSE);
}

/* hidden, minimised or reduced motion: everything at its end, no timer, the
 * spinner off */
static void motion_stop_all(void) {
    for (int i = 0; i < NKNOB; i++) {
        if (g_knob[i].running) {
            ctl_t *c = ctl(ID_T_START + i);
            motion_finish(&g_knob[i]);
            if (c->hwnd) InvalidateRect(c->hwnd, NULL, FALSE);
        }
    }
    if (g_ga.kind != GA_NONE) { g_ga.kind = GA_NONE; live_invalidate(glyph_rect()); }
    if (g_ta.on) { g_ta.on = 0; live_invalidate(head_rect()); live_invalidate(sub_rect()); }
    if (g_na.phase != NA_NONE) { g_na.phase = NA_NONE; notice_invalidate(); }
    if (g_ca.phase != CA_NONE) { g_ca.phase = CA_NONE; card_invalidate(); }
    if (g_bar.running) { motion_finish(&g_bar); card_invalidate(); }
    if (g_xf.on) xf_free();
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
        ctl_t *c = ctl(ID_T_START + i);
        RECT cr, t;
        if (!g_knob[i].running) continue;
        GetClientRect(c->hwnd, &cr);
        t = knob_track(cr);
        InflateRect(&t, S(4), S(4));
        InvalidateRect(c->hwnd, &t, FALSE);    /* the last frame too: it snaps to the end */
        if (motion_settle(&g_knob[i], now)) any = 1;
    }
    if (g_ga.kind != GA_NONE) {
        live_invalidate(glyph_rect());         /* the last frame too: the rest look */
        if (now - g_ga.t0 >= ga_duration(g_ga.kind)) g_ga.kind = GA_NONE;
        else any = 1;
    }
    if (g_ta.on) {
        if (g_ta.head) live_invalidate(head_rect());
        if (g_ta.sub) live_invalidate(sub_rect());
        if (now - g_ta.t0 >= TOK_MOTION_DURATION_TEXT_OUT + TOK_MOTION_DURATION_TEXT_IN) g_ta.on = 0;
        else any = 1;
    }
    if (g_na.phase != NA_NONE) {
        notice_invalidate();
        if (now - g_na.t0 >= na_duration()) g_na.phase = NA_NONE;
        else any = 1;
    }
    if (g_ca.phase != CA_NONE) {
        card_invalidate();                     /* the last frame too: the card at rest */
        if (now - g_ca.t0 >= ca_duration()) g_ca.phase = CA_NONE;
        else any = 1;
    }
    if (g_bar.running) {
        card_invalidate();
        if (motion_settle(&g_bar, now)) any = 1;
    }
    if (g_xf.on) {
        if (now - g_xf.t0 >= TOK_MOTION_DURATION_PAGE) xf_free();   /* the page underneath is the end */
        else { InvalidateRect(g_xf.ov, NULL, FALSE); any = 1; }
    }
    if (g_spin_on && g_ga.kind == GA_NONE) {
        RECT sr = glyph_rect();
        if (spin_moving(now)) {
            long long fr = motion_frame(g_spin_start, now, TOK_MOTION_FPS_SPIN_CAP);
            if (fr != g_spin_frame) {
                g_spin_frame = fr;
                live_invalidate(sr);
            }
            any = 1;
        } else if (!g_spin_still) {
            g_spin_still = 1;                  /* spin-max reached: the still arc, once */
            live_invalidate(sr);
        }
    } else if (g_spin_on && spin_moving(now)) {
        any = 1;                               /* a transition runs over the spinner: keep ticking */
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
        if (spun) live_invalidate(glyph_rect());   /* the still arc */
    } else if (!g_reduced && was) {
        spinner_update();              /* the arc may be up: it turns again */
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

/* Home's glyph becomes v (tone, busy arc): animated when animate, else at
 * once. Which transition: busy -> ok is the signature moment, busy -> warn /
 * error settles, a new busy step moves the arc, anything else crossfades. */
static void glyph_set(int v, int tone, double arc, int animate) {
    motion_ms_t now = now_ms();
    glyph_look_t cur;
    if (g_gl_v < 0 || !animate) {
        g_ga.kind = GA_NONE;
        g_gl_v = v;
        g_gl_tone = tone;
        g_gl_arc = arc;
        return;
    }
    if (v == g_gl_v && tone == g_gl_tone) {
        if (v == UH_GL_BUSY && arc != g_gl_arc) {
            glyph_look(now, &cur);
            g_ga.kind = GA_PROGRESS;
            g_ga.t0 = now;
            g_ga.from_v = v;
            g_ga.from_tone = tone;
            g_ga.from_arc = cur.full ? 1.0 : cur.arc;
            g_gl_arc = arc;
            live_invalidate(glyph_rect());
            motion_kick();
        } else {
            g_gl_arc = arc;
        }
        return;
    }
    g_ga.kind = glyph_busy(g_gl_v) && v == UH_GL_OK ? GA_SIGNATURE
              : glyph_busy(g_gl_v) && (v == UH_GL_WARN || v == UH_GL_ERROR) ? GA_SETTLE : GA_STATUS;
    g_ga.t0 = now;
    g_ga.from_v = g_gl_v;
    g_ga.from_tone = g_gl_tone;
    g_ga.from_arc = glyph_arc_of(g_gl_v, g_gl_arc);
    g_gl_v = v;
    g_gl_tone = tone;
    g_gl_arc = arc;
    live_invalidate(glyph_rect());
    motion_kick();
}

/* The headline and / or the sub-line got another text (not merely other
 * numbers or another network name: those are replaced in place). */
static void text_set(const uh_out_t *was, const uh_out_t *now_out, int animate) {
    int h = was->head_id != now_out->head_id, s = was->sub_id != now_out->sub_id;
    if (!animate || (!h && !s)) {
        if (!animate) g_ta.on = 0;
        return;
    }
    g_ta.on = 1;
    g_ta.t0 = now_ms();
    g_ta.head = h;
    g_ta.sub = s;
    g_ta.old_head = was->head;
    memcpy(g_ta.old_sub, was->sub, sizeof(g_ta.old_sub));
    if (h) live_invalidate(head_rect());
    if (s) live_invalidate(sub_rect());
    motion_kick();
}

/* The top notice appeared, left or was replaced by another one. */
static void notice_set(const uh_out_t *was, const uh_out_t *now_out, int animate) {
    int had = was->nnotice > 0, has = now_out->nnotice > 0;
    if (!animate) {
        g_na.phase = NA_NONE;
        return;
    }
    if (had && has && was->notice[0].id == now_out->notice[0].id) return;   /* in place */
    if (!had && !has) return;
    g_na.t0 = now_ms();
    if (had) g_na.old = was->notice[0];
    g_na.phase = !had ? NA_IN : !has ? NA_OUT : NA_SWAP;
    g_na.out_ms = had && was->notice[0].id == UH_N_UPDATED ? TOK_MOTION_DURATION_NOTE_FADE
                                                           : TOK_MOTION_DURATION_NOTICE_OUT;
    notice_invalidate();
    motion_kick();
}

/* Site kontrolü shows card nw: in place (a new step moves the bar), in,
 * replacing the one shown, or (no card) at once. */
static void card_set(const card_t *nw, int animate) {
    int had = g_cd.o.kind != US_K_NONE, has = nw->o.kind != US_K_NONE;
    motion_ms_t now = now_ms();
    double to = nw->o.progress && nw->o.total > 0 ? (double)nw->o.pos / nw->o.total : 0.0;
    if (has && had && nw->o.id == g_cd.o.id) {
        if (to != g_bar.to) {
            motion_start(&g_bar, now, TOK_MOTION_DURATION_PROGRESS, MOTION_OUT, motion_value(&g_bar, now), to,
                         !animate);
            if (g_bar.running) motion_kick();
        }
    } else {
        motion_set(&g_bar, to);
        if (!animate || !has) {
            g_ca.phase = CA_NONE;
        } else {
            if (had) g_ca.old = g_cd;
            g_ca.phase = had ? CA_SWAP : CA_IN;
            g_ca.t0 = now;
            motion_kick();
        }
    }
    g_cd = *nw;
    card_invalidate();
}

/* ---------- the page's static layer ----------
 * The page (everything the parent window paints that is not animated: the
 * app bar, rows, dividers, cards) is painted once into g_cache and blitted
 * from there; the live layer (paint_live: home's glyph, texts and notice, the
 * focus ring) is drawn over it on every paint. The controls are child
 * windows (WS_CLIPCHILDREN) and an animation frame repaints only its own
 * rectangle, so the page is not painted again for it. The cache is dropped
 * on anything that changes the page: a view change (apply_view), the page,
 * the layout (scale, DPI), Ayrıntılar' scroll offset, the theme, the size,
 * the site box's focus border. --no-cache paints directly every time (to
 * compare). */
static HBITMAP g_cache;
static int g_cache_w, g_cache_h, g_cache_ok;
/* the state the layer was painted from: paint() reads the live g_ui, which
 * the controller may change between two WM_STATUS; a layer painted from
 * another state than the current one is painted again (page_blit) */
static ui_state_t g_cache_st;
static int g_cache_page, g_cache_scroll;

static void cache_state(ui_state_t *st) {
    memset(st, 0, sizeof(*st));
    snapshot(st);
    st->started_tick = 0;              /* shown nowhere */
    st->cmd_done = 0;
    st->st_packets = st->st_https = st->st_http = st->st_excluded = st->st_dns = 0;   /* not painted (16.11) */
}

static void cache_drop(void) {
    g_cache_ok = 0;
}

/* the page changed in r (NULL: everywhere) */
static void page_invalidate(const RECT *r) {
    cache_drop();
    if (g_wnd) InvalidateRect(g_wnd, r, FALSE);
}

/* the static layer with the live layer over it (page_blit) */
static HBITMAP g_comp;
static int g_comp_w, g_comp_h;

static void cache_free(void) {
    if (g_cache) DeleteObject(g_cache);
    if (g_comp) DeleteObject(g_comp);
    g_cache = NULL;
    g_comp = NULL;
    g_cache_ok = 0;
}

/* ---------- home: geometry that follows the texts ---------- */
/* the width of s in f, in logical px (rounded up) */
static int text_w(HFONT f, const wchar_t *s) {
    HDC dc = GetDC(g_wnd);
    SIZE sz = { 0, 0 };
    HGDIOBJ o;
    if (!dc) return 0;
    o = SelectObject(dc, f);
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    SelectObject(dc, o);
    ReleaseDC(g_wnd, dc);
    return (int)((float)sz.cx / g_scale + 0.999f);
}

/* a control's logical rectangle changes (moved at once, painted again) */
static void ctl_geom(ctl_t *c, int x, int y, int w, int h) {
    RECT r;
    if (c->x == x && c->y == y && c->w == w && c->h == h) return;
    c->x = x;
    c->y = y;
    c->w = w;
    c->h = h;
    if (!c->hwnd) return;
    r = ctl_rect(c);
    MoveWindow(c->hwnd, r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE);
    InvalidateRect(c->hwnd, NULL, FALSE);
}

/* ---------- Site kontrolü: the card from the controller's codes (uisite.c) ---------- */
static int measure_dc(void *ctx, const wchar_t *s, int len);

/* What the card says now: the controller's last outcome, a test just posted
 * (the checking card until it begins) or a cancel just posted (no card).
 * {site} in a title is shortened in the middle until the title fits its
 * column on one line (US_SITE_MAX characters at most). */
static void site_card(const ui_state_t *st, usite_out_t *o) {
    usite_in_t in;
    int max = US_SITE_MAX;
    memset(&in, 0, sizeof(in));
    in.code = st->site_code;
    in.verdict = st->site_verdict;
    in.pos = st->site_pos;
    in.total = st->site_total;
    in.site = st->site_host;
    if (g_site_cancel.on) {
        in.code = SR_CANCELLED;
    } else if (g_site_pend.on) {
        in.code = SR_CHECKING;
        in.verdict = in.pos = in.total = 0;
        in.site = g_site_pend_host;
    }
    for (;;) {
        in.site_max = max;
        usite_map(&in, o);
        if (max <= 4 || !g_wnd || text_w(f_button, o->title) <= (o->cancel ? SC_TEXT_W_CANCEL : SC_TEXT_W) - 2) break;
        max--;
    }
    if (o->field_error && g_inv_hidden == st->site_seq + 1) o->field_error = 0;   /* edited since */
}

/* The card's layout: the sentence broken into at most three lines of its
 * column (uh_wrap; a longer one ends at a word with "…"), the height. */
static void card_measure(const usite_out_t *o, card_t *c) {
    HDC dc;
    int maxw;
    memset(c, 0, sizeof(*c));
    c->o = *o;
    if (o->kind == US_K_NONE) return;
    c->tw = o->cancel ? SC_TEXT_W_CANCEL : SC_TEXT_W;
    maxw = S(c->tw) - 2;               /* the rectangle's own rounding never clips the line */
    dc = g_wnd ? GetDC(g_wnd) : NULL;
    if (dc) {
        HGDIOBJ old = SelectObject(dc, f_body);
        uh_fit_words(o->text, maxw, measure_dc, dc, 2, c->text, US_TEXT);
        c->lines = uh_wrap(c->text, maxw, measure_dc, dc, c->brk, 2);
        SelectObject(dc, old);
        ReleaseDC(g_wnd, dc);
    } else {
        _snwprintf(c->text, US_TEXT - 1, L"%ls", o->text);
        c->text[US_TEXT - 1] = 0;
    }
    if (c->lines < 1) c->lines = 1;
    if (c->lines > 3) c->lines = 3;
    /* padding 16, the title line, 4, the sentence, 12, the bar, padding 16 */
    c->h = 16 + TOK_TYPE_BODY_LINE + (c->text[0] ? 4 + TOK_TYPE_BODY_LINE * c->lines : 0) +
           (o->progress ? 12 + TOK_SIZE_PROGRESS_HEIGHT : 0) + 16;
    if (c->h < 16 + TOK_SIZE_ICON_LG + 16) c->h = 16 + TOK_SIZE_ICON_LG + 16;
}

/* The notice's inner layout (logical): its action button at *act_x (width
 * *act_w, 0 none) and the right edge of its text. The close button sits at
 * 336..368 (uictl.h). */
static void notice_geom(const uh_notice_t *n, int *act_x, int *act_w, int *text_right) {
    int right = n->closable ? 332 : 364;
    *act_w = 0;
    *act_x = right;
    if (n->action_label && n->action_label[0]) {
        *act_w = text_w(f_button, n->action_label) + 24;
        if (*act_w < 56) *act_w = 56;
        *act_x = right - *act_w;
        *text_right = *act_x - 8;
    } else {
        *text_right = right;
    }
}

/* a notice row's action button on Ayrıntılar (logical): x and width; 0 wide
 * without an action. The row is 24..376; the button stays clear of its
 * rounded corners (radius.control). */
static void dn_geom(const uh_notice_t *n, int *act_x, int *act_w) {
    *act_w = 0;
    *act_x = 376 - TOK_RADIUS_CONTROL;
    if (n->action_label && n->action_label[0]) {
        *act_w = text_w(f_button, n->action_label) + 24;
        if (*act_w < 56) *act_w = 56;
        *act_x = 376 - TOK_RADIUS_CONTROL - *act_w;
    }
}

/* a notice's text column (logical): home's notice from 66 to its action (or
 * close button), an Ayrıntılar row from 56 to its action (or the row's end) */
static void notice_col(const uh_notice_t *n, int home, int *x, int *w) {
    int ax, aw, tr;
    if (home) {
        notice_geom(n, &ax, &aw, &tr);
        *x = 66;
        *w = tr - 66;
    } else {
        dn_geom(n, &ax, &aw);
        *x = 56;
        *w = (aw ? ax - 8 : 368) - 56;
    }
}

/* The notice's text fitted to its column with f_body on dc (decision 16.26:
 * one line, else two, else ended at a word with "…"; uh_notice_fit), the
 * width counted in device px as DrawText draws it. Returns 1 or 2 lines. */
static int notice_fit(HDC dc, const uh_notice_t *n, int home, wchar_t *out, int cap, int *brk) {
    int x, w, lines;
    HGDIOBJ o;
    notice_col(n, home, &x, &w);
    o = SelectObject(dc, f_body);
    lines = uh_notice_fit(n->text, uh_notice_maxw(x, w, g_scale), measure_dc, dc, out, cap, brk);
    SelectObject(dc, o);
    return lines;
}

/* draws a fitted notice text s (lines, brk: notice_fit) in the notice's
 * column, y..y+h (logical), centred: one line, or two lines of type.body.line */
static void notice_draw(HDC dc, const uh_notice_t *n, int home, int y, int h, COLORREF col, const wchar_t *fitted,
                        int lines, int brk) {
    wchar_t s[UH_TEXT];
    int x, w;
    _snwprintf(s, UH_TEXT - 1, L"%ls", fitted);
    s[UH_TEXT - 1] = 0;
    notice_col(n, home, &x, &w);
    if (lines < 2 || brk <= 0 || brk >= (int)wcslen(s)) {
        text(dc, f_body, col, rc(x, y, w, h), s, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else {
        int top = y + (h - 2 * TOK_TYPE_BODY_LINE) / 2;
        s[brk] = 0;
        text(dc, f_body, col, rc(x, top, w, TOK_TYPE_BODY_LINE), s,
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        text(dc, f_body, col, rc(x, top + TOK_TYPE_BODY_LINE, w, TOK_TYPE_BODY_LINE), s + brk + 1,
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
}

/* fits the notice's text on dc, then draws it (notice_draw) */
static void notice_text(HDC dc, const uh_notice_t *n, int home, int y, int h, COLORREF col) {
    wchar_t s[UH_TEXT];
    int brk = 0, lines = notice_fit(dc, n, home, s, UH_TEXT, &brk);
    notice_draw(dc, n, home, y, h, col, s, lines, brk);
}

/* U3g (N4): Ayrıntılar' notice rows. details_measure decides one line or two
 * (the row's height, 32 or 48) and keeps the fitted text here; paint_dn_row
 * draws exactly that decision while the notice and the scale are the ones
 * measured - a paint dc can never measure a row into two lines that was laid
 * out for one (or the other way round). */
typedef struct {
    int valid, id, action, lines, brk;
    const wchar_t *action_label;
    float scale;
    wchar_t src[UH_TEXT], s[UH_TEXT];
} dn_fit_t;
static dn_fit_t g_dn_fit[UH_MAX_NOTICES];

static int dn_fit_same(const dn_fit_t *c, const uh_notice_t *n) {
    return c->valid && c->id == n->id && c->action == n->action && c->action_label == n->action_label &&
           c->scale == g_scale && !wcscmp(c->src, n->text);
}

/* details_measure: the row k's decision, with the window's dc; 1 or 2 lines */
static int dn_fit_measure(int k, const uh_notice_t *n) {
    dn_fit_t *c = &g_dn_fit[k];
    HDC dc = g_wnd ? GetDC(g_wnd) : NULL;
    c->valid = 0;
    if (!dc) return 1;
    c->brk = 0;
    c->lines = notice_fit(dc, n, 0, c->s, UH_TEXT, &c->brk);
    ReleaseDC(g_wnd, dc);
    c->id = n->id;
    c->action = n->action;
    c->action_label = n->action_label;
    c->scale = g_scale;
    _snwprintf(c->src, UH_TEXT - 1, L"%ls", n->text);
    c->src[UH_TEXT - 1] = 0;
    c->valid = 1;
    return c->lines;
}

/* the one-time "Sürüm x yüklendi" note: held note-hold while the window is
 * on screen, then it fades out (or at the first click into the window).
 * Hidden or minimised, the hold stops (note_pause) and starts again from the
 * beginning when the window is shown: nobody saw the note meanwhile. */
/* U3g (decision 16.27): leaving home for another page (Ayrıntılar lists the
 * same note as a row) pauses the hold with the time it had left; back on
 * home it runs on for that rest. Hidden / minimised it still starts again
 * from the beginning. */
static int g_note_timer;
static unsigned long long g_note_set_at;   /* when the running hold was set ... */
static unsigned g_note_dur;                /* ... for how long */
static unsigned g_note_left;               /* paused by a page change: the rest (0: the whole hold) */

static void note_pause(void) {
    g_note_left = 0;                   /* nobody saw it meanwhile: the whole hold again */
    if (!g_note_timer) return;
    KillTimer(g_wnd, TIMER_NOTE);
    g_note_timer = 0;
}

static void note_hold(void) {
    int has = 0;
    for (int i = 0; g_hout_valid && i < g_hout.nnotice && i < UH_MAX_NOTICES; i++)
        if (g_hout.notice[i].id == UH_N_UPDATED) has = 1;
    if (g_note_timer && !view_visible()) {
        note_pause();
        return;
    }
    if (g_note_timer && g_page != PG_HOME) {   /* another page: the rest is kept */
        unsigned long long ran = GetTickCount64() - g_note_set_at;
        KillTimer(g_wnd, TIMER_NOTE);
        g_note_timer = 0;
        g_note_left = ran < g_note_dur ? (unsigned)(g_note_dur - ran) : 1;
        return;
    }
    if (has && !g_note_timer && view_visible() && g_page == PG_HOME && !g_preview_shot) {
        unsigned dur = g_note_left ? g_note_left : TOK_MOTION_DURATION_NOTE_HOLD;
        if (SetTimer(g_wnd, TIMER_NOTE, dur, NULL)) {
            g_note_timer = 1;
            g_note_set_at = GetTickCount64();
            g_note_dur = dur;
            g_note_left = 0;
        }
    } else if (!has) {
        g_note_left = 0;
        if (g_note_timer) {
            KillTimer(g_wnd, TIMER_NOTE);
            g_note_timer = 0;
        }
    }
}

static void update_controls(void);

static void note_end(void) {
    if (!g_note_timer) return;
    KillTimer(g_wnd, TIMER_NOTE);
    g_note_timer = 0;
    g_updated_dismissed = 1;
    update_controls();
}

/* the control's window is shown and enabled */
static int ctl_up(HWND w) {
    return w && (GetWindowLongPtrW(w, GWL_STYLE) & WS_VISIBLE) && IsWindowEnabled(w);
}

/* The first control of a page (V3-SPEC section 7): home the action slot,
 * else the pause toggle, else Ayrıntılar; Site kontrolü the field; every
 * other pushed page back. */
static HWND page_first(int p) {
    if (p == PG_HOME) {
        if (ctl_up(ctl(ID_ACTION)->hwnd)) return ctl(ID_ACTION)->hwnd;
        if (ctl_up(ctl(ID_PAUSE)->hwnd)) return ctl(ID_PAUSE)->hwnd;
        return ctl(ID_DETAILS)->hwnd;
    }
    if (p == PG_SITE) return g_edit;
    if (p == PG_UNINSTALL) return ctl(ID_UN_CANCEL)->hwnd;   /* U3d: "Vazgeç", never "Kaldır" */
    return ctl(ID_BACK)->hwnd;
}

/* Where the focus goes when the window is shown or activated without a
 * remembered control: a control whose activation is harmless (traypolicy.h:
 * a forged WM_TRAY can show the window) - home's "Ayrıntılar", a pushed
 * page's back button, the site field. */
static HWND page_safe(int p) {
    if (p == PG_HOME) return ctl(ID_DETAILS)->hwnd;
    if (p == PG_SITE) return g_edit;
    if (p == PG_UNINSTALL) return ctl(ID_UN_CANCEL)->hwnd;
    return ctl(ID_BACK)->hwnd;
}

/* ---------- the wanted focus (U3f, decision 16.26) ----------
 * Every focus move the app makes by itself (a page opened, a control that
 * went away, a site that moved on Sitelerim, the field after a blocked
 * result, Ayrıntılar' hand-on) names the control it wants: focus_want().
 * It is applied at once while the window is the active one; otherwise it is
 * kept and applied when the window is activated again (WM_ACTIVATE), so a
 * move made while another program is in front is neither lost nor done by
 * activating the window: nothing here calls SetForegroundWindow, and
 * SetFocus only runs while the window is active. It also waits while a
 * control or the window itself holds the mouse (capture - also the move /
 * size loop and a menu's loop -, pushed, or a press giving the focus): a
 * click is never cancelled; the button-up / capture change / end of the
 * loop runs it (btn_proc_inner, edit_proc, the window's WM_CAPTURECHANGED,
 * WM_EXITSIZEMOVE, WM_EXITMENULOOP). When it runs, a control that is no
 * longer shown and enabled is not focused: the focus stays where it is if
 * that is a control that is up, else the page's safe control gets it.
 * A want expires when its page is left, and is dropped when the user moves
 * the focus himself meanwhile (a control's WM_SETFOCUS the app did not
 * cause, while the window is active).
 * H5: before the content exists (a quiet start, !g_realized) no want is
 * made and none runs - every entry point returns; the first show replays
 * the page switch (page_first) and ui_show_as wants page_safe(), the end
 * state of a normal start.
 * --ui-preview --sim-keys: the activation is the one the sim driver
 * simulates (DEACT / ACT run the same activation code as WM_ACTIVATE), never
 * the real one, so the sims do not depend on which window is in the
 * foreground. */
static HWND g_want;                    /* the control the focus should go to; NULL: nothing pending */
static int g_want_sel;                 /* ... the site field, with its text selected (a blocked result) */
static int g_want_quiet;               /* ... without scrolling Ayrıntılar' content (g_focus_noscroll) */
static int g_want_page;                /* ... on this page (another page: expired) */
static int g_focus_self;               /* the app itself is moving the focus (not the user) */
static int g_pv_sim;                   /* --sim-keys runs: g_pv_active is the window's activation */
static int g_pv_active = 1;            /* the activation the sim driver simulates */
static HWND g_pv_seen;                 /* --sim-keys: the control that got the focus last */
static int g_pv_hold;                  /* --sim-keys: between DRAG / MENU and DROP / UNMENU (the window's capture) */
static int g_pv_hidden;                /* --sim-keys: between HIDE / HIDEF / MIN and SHOW / RESTORE */
static int g_in_bmclick;               /* inside a BM_CLICK: its button-down / -up are not the mouse */
static int g_mouse_click;              /* inside a mouse button-up on a control (not BM_CLICK) */
static int g_was_away;                 /* U3g: hidden or minimized since the last activation */
enum { CUE_NONE, CUE_SHOW, CUE_HIDE };
static int g_cue_req;                  /* what a page switch does to the focus cues: what caused it */

/* GetFocus(). --sim-keys: while the window the sim simulates is active, a real
 * deactivation (another program's window in front) has no say - the focus
 * it took is given back to the control that had it (the sim driver delivers
 * the focus to our own controls itself; the preview only) */
static HWND focus_now(void) {
    HWND f = GetFocus();
    /* (a real re-activation leaves the focus on the bare window instead);
     * never into a hidden or minimized window (U3g: it holds no control focus) */
    if ((!f || f == g_wnd) && g_realized && g_pv_sim && g_pv_active && g_pv_seen && ctl_up(g_pv_seen) &&
        view_visible()) {
        g_focus_noscroll++;
        g_focus_self++;
        SetFocus(g_pv_seen);
        g_focus_self--;
        g_focus_noscroll--;
        f = GetFocus();
    }
    return f;
}

/* A page opened from the keyboard shows the focus cues (the ring on its first
 * control, V3-SPEC section 1), one opened by a mouse click hides them - unless
 * the user has the cues always shown (SPI_GETKEYBOARDCUES). WM_CHANGEUISTATE
 * to the top-level window: it updates itself and every control. */
static void nav_cues(int hide) {
    BOOL always = FALSE;
    if (!g_wnd) return;
    if (hide) {
        if (SystemParametersInfoW(SPI_GETKEYBOARDCUES, 0, &always, 0) && always) return;
        SendMessageW(g_wnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);
    } else {
        SendMessageW(g_wnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0);
    }
}

/* the window is this thread's active window (not the foreground test: a
 * SetFocus then changes only our own thread's focus and never takes the
 * foreground; a UI Automation Invoke on a window behind others - BM_CLICK
 * makes it the thread's active window - applies its want at once). A
 * window hidden to the tray or minimized is not active; neither is it while
 * the report window or a message box of ours is the active one. */
static int focus_window_active(void) {
    if (!g_wnd) return 0;
    if (g_preview_shot) return g_pv_active;   /* the off-screen shot: the simulated activation */
    /* the preview: the simulated activation, of a window that is shown (U3g:
     * a hidden or minimized window is never the active one for the focus) */
    if (g_ui_preview) return g_pv_active && IsWindowVisible(g_wnd) && !IsIconic(g_wnd);
    return GetActiveWindow() == g_wnd && IsWindowVisible(g_wnd) && !IsIconic(g_wnd);
}

static void focus_drop(void) {
    g_want = NULL;
    g_want_sel = g_want_quiet = 0;
}

/* a want that can still run as made: its control shown and enabled, on its page */
static int focus_want_live(void) {
    return g_realized && g_want && g_want_page == g_page && ctl_up(g_want) && GetParent(g_want) == g_wnd;
}

/* a control got the focus (its WM_SETFOCUS): not by the app's own move and
 * while the window is active - the user moved it (mouse, Tab, a screen
 * reader's SetFocus); a pending want no longer applies */
static void focus_got(HWND h) {
    if (g_pv_sim) g_pv_seen = h;       /* --sim-keys (focus_now) */
    if (!g_focus_self && g_want && focus_window_active()) focus_drop();
}

/* a control of ours holds the mouse: a press is giving the focus, or a
 * control has the capture or is pushed (a click is under way) */
static int focus_mouse_busy(void) {
    HWND cap = GetCapture(), f = GetFocus();
    if (g_focus_by_mouse) return 1;
    /* --sim-keys: the simulated drag / menu holds it, even if a real
     * activation change took the capture meanwhile (as a real deactivation's
     * focus, focus_now) */
    if (g_pv_sim && g_pv_hold) return 1;
    if (cap && (cap == g_wnd || GetParent(cap) == g_wnd)) return 1;
    return f && f != g_edit && GetParent(f) == g_wnd && (SendMessageW(f, BM_GETSTATE, 0, 0) & BST_PUSHED);
}

/* runs the wanted focus move when it may run now; activating: called from
 * the activation (focus_activate: the window is being activated) */
static void focus_apply(int activating) {
    HWND to = g_want, f;
    int sel = g_want_sel, quiet = g_want_quiet;
    if (!to) return;
    if (!g_realized) {                 /* H5: nothing to focus (never made before: defensive) */
        focus_drop();
        return;
    }
    f = focus_now();
    if (g_want_page != g_page) {       /* its page was left: expired */
        focus_drop();
        return;
    }
    if ((!activating && !focus_window_active()) || focus_mouse_busy()) return;
    focus_drop();
    /* the U3e rule: the field is not selected (nor focused for it) once its
     * text was edited after the check was posted - the user is typing */
    if (to == g_edit && sel && g_field_edited) return;
    if (!ctl_up(to) || GetParent(to) != g_wnd) {
        if (f && GetParent(f) == g_wnd && ctl_up(f)) return;   /* gone: the focus stays where it is */
        to = page_safe(g_page);
        sel = 0;
        if (!ctl_up(to)) return;
    }
    if (to != f) {
        if (quiet) g_focus_noscroll++;
        g_focus_self++;
        SetFocus(to);
        g_focus_self--;
        if (quiet) g_focus_noscroll--;
    }
    if (sel && to == g_edit) SendMessageW(g_edit, EM_SETSEL, 0, -1);
}

/* the focus should go to control to (sel: the field, its text selected;
 * quiet: without scrolling); a later want replaces an earlier one; NULL
 * (a control not created yet) is no move */
static void focus_want_ex(HWND to, int sel, int quiet) {
    if (!to || !g_realized) return;
    g_want = to;
    g_want_sel = sel;
    g_want_quiet = quiet;
    g_want_page = g_page;
    focus_apply(0);
}

static void focus_want(HWND to) {
    focus_want_ex(to, 0, 0);
}

/* ---------- Ayrıntılar: the scrolling content (uidetails.c) ---------- */
static int measure_dc(void *ctx, const wchar_t *s, int len);

/* The part of a content control inside the viewport becomes its window
 * region: out of view it takes no click and paints nothing (it stays
 * WS_VISIBLE, so Tab still reaches it and brings it into view). */
static void ctl_clip(ctl_t *c) {
    RECT r = ctl_rect(c), v = view_rect(), x;
    int full;
    if (!ctl_scrolls(c)) return;
    if (!IntersectRect(&x, &r, &v)) SetRectEmpty(&x);
    full = EqualRect(&x, &r);
    if (IsRectEmpty(&x)) SetRectEmpty(&x);
    else OffsetRect(&x, -r.left, -r.top);
    if (c->clip_known && c->clip_full == full && EqualRect(&x, &c->clip)) return;
    c->clip = x;
    c->clip_full = full;
    c->clip_known = 1;
    if (IsRectEmpty(&x) && g_hot == c->id) g_hot = 0;
    if (!c->hwnd) return;
    if (full) {
        SetWindowRgn(c->hwnd, NULL, FALSE);
    } else {
        HRGN g = CreateRectRgnIndirect(&x);
        if (g && !SetWindowRgn(c->hwnd, g, FALSE)) DeleteObject(g);   /* the system owns it once set */
    }
}

/* a content control at content y cy */
static void dt_geom(ctl_t *c, int x, int cy, int w, int h) {
    c->cy = cy;
    ctl_geom(c, x, vy(cy), w, h);
    ctl_clip(c);
}

/* The rows' value texts, fitted to their width with the font of the dc
 * (f_body): "Ağ" two lines, then shortened in the middle; "Yöntem" two
 * lines, then ended at a word with "…" (the mirror has the whole name). */
typedef struct {
    wchar_t net[128], method[128];
    int net_lines, net_brk, method_lines, method_brk;
    int net_known, method_known, speed_known, dns_known;
    wchar_t speed[48], dns[96], learned[64];
} dt_text_t;

static void details_texts(const ui_state_t *st, HDC dc, dt_text_t *t) {
    HGDIOBJ o = SelectObject(dc, f_body);
    t->net_known = ud_network_known(st->network);
    t->net_lines = t->method_lines = 1;
    t->net_brk = t->method_brk = 0;
    if (t->net_known)
        t->net_lines = ud_fit_two(st->network, S(DTL_VALUE_W), measure_dc, dc, 1, t->net, 128, &t->net_brk);
    else
        wcscpy(t->net, UD_UNKNOWN);
    t->method_known = st->preset >= 0 && st->preset < PRESET_COUNT;
    if (t->method_known)
        t->method_lines = ud_fit_two(PRESETS[st->preset].name, S(dt_method_w()), measure_dc, dc, 0, t->method, 128,
                                     &t->method_brk);
    else
        wcscpy(t->method, UD_UNKNOWN);
    ud_speed_text(st->avg_ms, t->speed, 48);
    t->speed_known = ud_speed(st->avg_ms) != UD_SPEED_NONE;
    t->dns_known = st->preset >= 0 && st->dns >= 0 && st->dns < DNS_SERVER_COUNT;
    ud_dns_text(t->dns_known ? DNS_SERVERS[st->dns].name : NULL, st->dns_ms, t->dns, 96);
    ud_learned_text(st->learned, PRESET_COUNT, t->learned, 64);
    SelectObject(dc, o);
}

static int dt_nsites(const ui_state_t *st) {
    return st->ntargets < 0 ? 0 : st->ntargets > PROBE_MAX_HOSTS ? PROBE_MAX_HOSTS : st->ntargets;
}

/* the content's geometry for this state (apply_view); the offset is kept,
 * clamped when the content shrank */
static void details_measure(const ui_state_t *st, const uh_out_t *uo) {
    dt_text_t t;
    ud_in_t in;
    HDC dc;
    g_dt_mode_w = 8 + text_w(f_body, ud_mode_label(g_dt_auto)) + 4 + TOK_SIZE_ICON_SM + 8;
    memset(&in, 0, sizeof(in));
    dc = g_wnd ? GetDC(g_wnd) : NULL;
    if (dc) {
        details_texts(st, dc, &t);
        ReleaseDC(g_wnd, dc);
        in.net_two = t.net_lines > 1;
        in.method_two = t.method_lines > 1;
    }
    in.nnotice = uo->nnotice;
    for (int k = 0; k < uo->nnotice && k < UH_MAX_NOTICES; k++)
        in.notice_two[k] = dn_fit_measure(k, &uo->notice[k]) > 1;   /* decision 16.26; U3g: kept for paint */
    in.nsites = dt_nsites(st);
    ud_layout(&in, &g_dl);
    g_scroll = ud_clamp(g_scroll, g_dl.height, UD_VIEW_H);
}

/* Tooltips: the "Yöntem" value (why it was chosen) and the "DNS" value (the
 * server's address and mode); their rectangles follow the scroll, empty off
 * Ayrıntılar or out of view. */
enum { TIP_METHOD = 1, TIP_DNS = 2 };
static HWND g_tip;
static wchar_t g_tip_text[2][200];

static void tip_set(UINT id, RECT r, const wchar_t *text) {
    TTTOOLINFOW ti;
    if (!g_tip || id < TIP_METHOD || id > TIP_DNS) return;
    ZeroMemory(&ti, sizeof(ti));
    ti.cbSize = sizeof(ti);
    ti.hwnd = g_wnd;
    ti.uId = id;
    ti.rect = r;
    if (text) {
        if (!wcscmp(g_tip_text[id - 1], text)) return;
        _snwprintf(g_tip_text[id - 1], 199, L"%ls", text);
        g_tip_text[id - 1][199] = 0;
        ti.hinst = g_inst;
        ti.lpszText = g_tip_text[id - 1];
        SendMessageW(g_tip, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
    } else {
        SendMessageW(g_tip, TTM_NEWTOOLRECTW, 0, (LPARAM)&ti);
    }
}

static void tips_place(void) {
    RECT v = view_rect(), r, x;
    int on = g_page == PG_DETAILS;
    r = rc(DTL_VALUE_X, vy(g_dl.row_y[UD_ROW_METHOD]), dt_method_w(), g_dl.row_h[UD_ROW_METHOD]);
    if (!on || !IntersectRect(&x, &r, &v)) SetRectEmpty(&x);
    tip_set(TIP_METHOD, x, NULL);
    r = rc(DTL_VALUE_X, vy(g_dl.row_y[UD_ROW_DNS]), DTL_VALUE_W, g_dl.row_h[UD_ROW_DNS]);
    if (!on || !IntersectRect(&x, &r, &v)) SetRectEmpty(&x);
    tip_set(TIP_DNS, x, NULL);
}

/* The focus does not stay on a content control that a scroll left not fully
 * in view (a wheel step, a page key, the content shrinking or growing) or that
 * an activation gave back out of view: it goes to the first control fully in
 * view when the old one went out at the top, to the last one when it went out
 * at the bottom, else to "Site kontrolü" (top) or back (bottom). The offset is
 * not touched: what the user scrolled to stays.
 * Without force it acts only when the offset or the content's geometry changed
 * since its last call: a view refresh that moves nothing leaves alone a partly
 * visible control the mouse gave the focus to. It never moves the focus from a
 * control that is being pressed (mouse capture or pushed): that would cancel
 * the click. */
static void details_focus_fix(int force) {
    static ud_layout_t last_dl;
    static int last_scroll = -1;
    HWND fh = GetFocus();
    ctl_t *c, *to = NULL;
    int above, moved = last_scroll != g_scroll || memcmp(&last_dl, &g_dl, sizeof(g_dl)) != 0;
    if (!moved && !force) return;
    /* while pressed the change stays pending (not recorded): the call after
     * the button-up (btn_proc_inner) still sees it */
    if (fh && g_wnd && GetParent(fh) == g_wnd &&
        (GetCapture() == fh || (SendMessageW(fh, BM_GETSTATE, 0, 0) & BST_PUSHED))) return;
    last_scroll = g_scroll;
    last_dl = g_dl;
    if (!g_wnd || g_page != PG_DETAILS || !fh || GetParent(fh) != g_wnd) return;
    c = ctl(GetDlgCtrlID(fh));
    if (!c || c->hwnd != fh || !ctl_scrolls(c) || (c->clip_known && c->clip_full)) return;
    above = vy(c->cy) < UD_VIEW_TOP;
    for (int i = 0; i < NCTL; i++) {
        ctl_t *k = &g_ctl[i];
        if (!ctl_scrolls(k) || !k->clip_known || !k->clip_full || !ctl_up(k->hwnd)) continue;
        to = k;
        if (above) break;              /* the first one; otherwise the last */
    }
    if (!to) to = ctl(above ? ID_SITE_ROW : ID_BACK);
    if (to && to->hwnd && ctl_up(to->hwnd))
        focus_want_ex(to->hwnd, 0, 1);  /* quiet: not even the 4 px of its focus ring scroll */
}

/* A mirror's rectangle inside the viewport: a row scrolled out of view keeps
 * its mirror (screen readers read every row) as a 1 px band at the edge it
 * left by, so a reader's highlight never lands on the app bar or the footer. */
static RECT a11y_view_rect(int i) {
    RECT r = a11y_rect(i), v = view_rect(), x;
    if (IntersectRect(&x, &r, &v)) return x;
    if (r.bottom <= v.top) { r.top = v.top; r.bottom = v.top + 1; }
    else { r.top = v.bottom - 1; r.bottom = v.bottom; }
    return r;
}

/* every content control and mirror at the current offset; then the focus
 * rule above (the one place every offset change passes) */
static void details_place(void) {
    for (int i = 0; i < NCTL; i++) {
        ctl_t *c = &g_ctl[i];
        if (!ctl_scrolls(c)) continue;
        ctl_geom(c, c->x, vy(c->cy), c->w, c->h);
        ctl_clip(c);
    }
    for (int i = 0; i < A_COUNT; i++) {
        RECT r;
        if (!g_a11y[i] || !((i >= A_D_NET && i <= A_D_SITE7) || (i >= A_DN0 && i <= A_DN5))) continue;
        r = a11y_view_rect(i);
        MoveWindow(g_a11y[i], r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE);
    }
    tips_place();
    details_focus_fix(0);
}

/* the content scrolled to off (clamped): at once, no animation (nothing to
 * reduce for reduced motion) */
static void details_scroll(int off) {
    off = ud_clamp(off, g_dl.height, UD_VIEW_H);
    if (off == g_scroll) return;
    g_scroll = off;
    if (!g_wnd || g_page != PG_DETAILS) return;
    details_place();
    cache_drop();
    RedrawWindow(g_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

/* a content control that takes the focus comes fully into view, with its
 * focus ring (4 px around it) */
static void details_reveal(const ctl_t *c) {
    details_scroll(ud_reveal(g_scroll, c->cy - 4, c->cy + c->h + 4, g_dl.height, UD_VIEW_H));
}

/* the mouse wheel on Ayrıntılar: the system's lines per notch, a line is
 * type.body.line; WHEEL_PAGESCROLL a page. The preview never reads the
 * machine's setting: 3 lines, or what --wheel-lines asks for. */
static void details_wheel(int delta) {
    UINT lines = 3;
    int l, px;
    if (g_xf.on) return;               /* the crossfade shows pictures of the page: nothing moves under it */
    if (g_ui_preview) {
        l = g_pv_wheel_lines;
    } else {
        if (!SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0)) lines = 3;
        l = lines == WHEEL_PAGESCROLL ? -1 : lines > 100 ? 100 : (int)lines;
    }
    px = ud_wheel(&g_wheel_acc, delta, l, TOK_TYPE_BODY_LINE, UD_VIEW_H - 32);
    if (px) details_scroll(g_scroll - px);
}

/* Page Up / Page Down / Home / End while a content control has the focus;
 * 1 = handled. A control the scroll took out of view hands the focus on
 * (details_focus_fix, run by details_place). */
static int details_key(HWND h, WPARAM vk) {
    ctl_t *c = ctl(GetDlgCtrlID(h));
    int key;
    if (g_page != PG_DETAILS || !c || c->hwnd != h || !ctl_scrolls(c)) return 0;
    switch (vk) {
    case VK_PRIOR: key = UD_KEY_PAGE_UP; break;
    case VK_NEXT:  key = UD_KEY_PAGE_DOWN; break;
    case VK_HOME:  key = UD_KEY_HOME; break;
    case VK_END:   key = UD_KEY_END; break;
    default:       return 0;
    }
    if (g_xf.on) return 1;             /* swallowed while the crossfade runs */
    details_scroll(ud_key(key, g_scroll, g_dl.height, UD_VIEW_H, UD_VIEW_H - 32));
    return 1;
}

/* Texts, visibility and positions that depend on the state. Does nothing
 * while the window is not visible (unless hidden_ok) or when the view is the
 * same as the last one applied. */
static void apply_view(int hidden_ok) {
    view_t cur;
    ui_state_t st;
    uh_out_t uo, was;
    wchar_t buf[200], cur_txt[200], ms_focus[UI_HOST_CAP];
    int vis, anim, ms_idx[US_MS_MAX], ms_n, ms_focus_k = -1;
    HWND focus;

    if (!g_wnd || !g_realized || (!hidden_ok && !view_visible())) return;   /* H5: no content yet */
    vis = view_visible();
    snapshot(&st);
    home_track(&st);                   /* the first scan, the wait's clock */
    view_make(&cur);
    if (g_shown_valid && !memcmp(&cur, &g_shown, VIEW_CORE)) {
        if (!memcmp(cur.cnt, g_shown.cnt, sizeof(cur.cnt))) return;   /* nothing new */
        memcpy(g_shown.cnt, cur.cnt, sizeof(cur.cnt));
        return;                        /* only the engine counters: shown nowhere (decision 16.11) */
    }
    CNT(g_cnt_ctl);
    g_shown = cur;
    g_shown_valid = 1;
    g_dt_auto = cur.mode_auto;         /* one reading of g_auto for this pass (label, width, tooltip) */
    focus = focus_now();
    /* U3d: Ayarlar' rows; Sitelerim's rows bound to their sites (a row whose
     * site changes while the page is shown remembers when: us_click_armed),
     * and the site the focused trash button was for (U3f: the one the focus
     * is wanted on, or - the window not active - the one it comes back to) */
    settings_map(&st);
    ms_n = ms_rows(&st, ms_idx);
    ms_focus[0] = 0;
    for (int k = 0; k < US_MS_MAX; k++) {
        const wchar_t *h = k < ms_n ? st.target[ms_idx[k]] : L"";
        HWND mf = g_want && g_want_page == g_page ? g_want : focus ? focus : g_last_focus;
        if (mf && mf == ctl(ID_MS_DEL0 + k)->hwnd) {
            ms_focus_k = k;
            wcscpy(ms_focus, g_ms_laid[k]);
        }
        if (wcscmp(g_ms_laid[k], h)) {
            g_ms_laid_at[k] = g_page == PG_MYSITES && vis && g_ms_laid[k][0] && h[0] ? GetTickCount64() : 0;
            _snwprintf(g_ms_laid[k], UI_HOST_CAP - 1, L"%ls", h);
            g_ms_laid[k][UI_HOST_CAP - 1] = 0;
        }
    }
    g_ms_n = ms_n;
    /* home: what it shows now, and how it gets there from what it showed */
    home_map(&st, &uo);
    details_measure(&st, &uo);  /* Ayrıntılar' content: its rows, its height, the offset clamped */
    anim = vis && g_page == PG_HOME && g_hout_valid && motion_allowed();
    was = g_hout;
    glyph_set(uo.glyph, uo.tone,
              uo.glyph == UH_GL_BUSY && uo.progress_den > 0 ? (double)uo.progress_num / uo.progress_den : 0.0,
              anim);
    if (g_hout_valid) {
        text_set(&was, &uo, anim);
        notice_set(&was, &uo, anim);
    }
    g_hout = uo;
    g_hout_valid = 1;
    {
        /* Site kontrolü: the card (laid out for this scale), its motion */
        card_t nc;
        site_card(&st, &g_card);
        card_measure(&g_card, &nc);
        card_set(&nc, vis && g_page == PG_SITE && motion_allowed());
        g_card_h = g_card.kind != US_K_NONE ? nc.h : 0;
    }

    for (int i = 0; i < NCTL; i++) {
        ctl_t *c = &g_ctl[i];
        int show = uictl_on_page(c->page, g_page), enable = 1;
        WPARAM check = BST_UNCHECKED;   /* switches: their check state */
        buf[0] = 0;
        switch (c->id) {
        case ID_BACK:      wcscpy(buf, L"Geri"); break;
        case ID_GEAR:      wcscpy(buf, L"Ayarlar"); break;
        case ID_ACTION:
        case ID_ACTION2: {
            int k = c->id - ID_ACTION;
            show = show && k < uo.nact;
            if (k < uo.nact) {
                _snwprintf(buf, 199, L"%ls", uo.act_label[k]);
                c->kind = uo.act_kind[k] == UH_BTN_PRIMARY ? K_PRIMARY : K_SECONDARY;
                if (k == 0) ctl_geom(c, 24, 326, uo.nact == 2 ? 236 : 352, 40);
            }
            break;
        }
        case ID_N_ACT: {
            const uh_notice_t *n = uo.nnotice ? &uo.notice[0] : NULL;
            show = show && n && n->action_label && n->action_label[0];
            g_laid_notice[NS_HOME_ACT] = show ? (int)n->id : -1;
            g_laid_action[NS_HOME_ACT] = show ? n->action : UH_NA_NONE;
            if (show) {
                int ax, aw, tr;
                size_t len;
                notice_geom(n, &ax, &aw, &tr);
                ctl_geom(c, ax, 383, aw, 32);
                /* "{notice}: {action}" - the button says what it acts on */
                _snwprintf(buf, 199, L"%ls", n->text);
                buf[199] = 0;
                len = wcslen(buf);
                if (len && buf[len - 1] == L'.') buf[--len] = 0;
                _snwprintf(buf + len, 199 - len, L": %ls", n->action_label);
            }
            break;
        }
        case ID_N_CLOSE:
            show = show && uo.nnotice && uo.notice[0].closable;
            g_laid_notice[NS_HOME_CLOSE] = show ? (int)uo.notice[0].id : -1;
            g_laid_action[NS_HOME_CLOSE] = show ? uo.notice[0].action : UH_NA_NONE;
            wcscpy(buf, L"Kapat");
            break;
        case ID_MORE:
            show = show && uo.more[0];
            if (show) {
                _snwprintf(buf, 199, L"%ls", uo.more_name);
                ctl_geom(c, 24, 423, text_w(f_body, uo.more) + 8, 40);
            }
            break;
        case ID_PAUSE:
            show = show && uo.footer != UH_FOOT_NONE;
            wcscpy(buf, uo.footer == UH_FOOT_RESUME ? L"Devam et" : L"Duraklat");
            if (show) ctl_geom(c, 16, 476, 8 + 16 + 8 + text_w(f_body, buf) + 8, 32);
            break;
        case ID_DETAILS: {
            int w;
            wcscpy(buf, L"Ayrıntılar");
            w = text_w(f_body, buf) + 16;
            ctl_geom(c, 384 - w, 476, w, 32);
            break;
        }
        case ID_DN_ACT0: case ID_DN_ACT1: case ID_DN_ACT2:
        case ID_DN_ACT3: case ID_DN_ACT4: case ID_DN_ACT5: {
            /* Ayrıntılar' notice row k: its own action (the same command as home's) */
            int k = c->id - ID_DN_ACT0;
            const uh_notice_t *n = k < uo.nnotice ? &uo.notice[k] : NULL;
            show = show && n && n->action_label && n->action_label[0];
            g_laid_notice[NS_DN_ACT0 + k] = show ? (int)n->id : -1;
            g_laid_action[NS_DN_ACT0 + k] = show ? n->action : UH_NA_NONE;
            if (show) {
                int ax, aw;
                size_t len;
                dn_geom(n, &ax, &aw);
                dt_geom(c, ax, g_dl.notice_y[k], aw, g_dl.notice_h[k]);   /* the row's height (K_ROW_ACT) */
                _snwprintf(buf, 199, L"%ls", n->text);   /* "{notice}: {action}", as on home */
                buf[199] = 0;
                len = wcslen(buf);
                if (len && buf[len - 1] == L'.') buf[--len] = 0;
                _snwprintf(buf + len, 199 - len, L": %ls", n->action_label);
            }
            break;
        }
        /* Ayrıntılar: the method control in the "Yöntem" row (it shows
         * "Otomatik" / "Elle", paint_label; the name says what it is),
         * "Yeniden tara" beside the heading, "Günlüğü aç" in the footer */
        case ID_CHANGE:
            ud_mode_name(g_dt_auto, buf, 200);
            dt_geom(c, DTL_EDGE - g_dt_mode_w, g_dl.row_y[UD_ROW_METHOD] + 4, g_dt_mode_w, 32);
            break;
        case ID_RESCAN: {
            int w;
            wcscpy(buf, L"Yeniden tara");
            w = 8 + TOK_SIZE_ICON_SM + 8 + text_w(f_body, buf) + 8;
            dt_geom(c, DTL_EDGE - w, g_dl.rescan_y, w, 32);
            break;
        }
        case ID_DT_LOG:
            wcscpy(buf, L"Günlüğü aç");
            ctl_geom(c, 16, 476, 8 + TOK_SIZE_ICON_SM + 8 + text_w(f_body, buf) + 8, 32);
            break;
        case ID_SITE_ROW:  wcscpy(buf, L"Site kontrolü"); break;
        case ID_TEST:
            /* while a test runs: inert but enabled (do_site_test returns),
             * drawn as disabled (draw_item) - a disabled focused button would
             * hand the focus to back and the next Enter would leave the page
             * (as U3d's version button); its name then says to wait (U3f:
             * "Kontrol et, bekleyin"), the label stays (paint_label) */
            wcscpy(buf, us_check_name(g_card.busy));
            {
                static int drawn_busy = -1;
                if (drawn_busy != g_card.busy && c->hwnd) InvalidateRect(c->hwnd, NULL, FALSE);
                drawn_busy = g_card.busy;
            }
            break;
        case ID_SITE_CANCEL:           /* the searching card's last column, top-aligned with its title */
            wcscpy(buf, US_CANCEL);
            show = show && g_card.cancel;
            /* the search ended while "İptal" had the focus: the field takes it */
            if (!show && g_page == PG_SITE && c->hwnd && GetFocus() == c->hwnd && g_edit) focus_want(g_edit);
            if (show) {
                int w = text_w(f_body, US_CANCEL) + 16;
                ctl_geom(c, 360 - w, SC_CARD_Y + 10, w, 32);
            }
            break;
        /* U3d: Ayarlar' switches - the name is the setting (", denetleniyor"
         * while not known), on/off the check state, indeterminate and
         * disabled while not known */
        case ID_T_PAY:
        case ID_T_START:
        case ID_T_UPD: {
            int k = sw_index(c->id), state = g_us.sw_state[k];
            wcscpy(buf, g_us.sw_name[k]);
            check = state == US_CHECKING ? BST_INDETERMINATE : state == US_ON ? BST_CHECKED : BST_UNCHECKED;
            enable = g_us.sw_enabled[k];
            knob_set(c->id, state == US_CHECKING ? -1 : state == US_ON, show && vis);
            break;
        }
        /* nav rows: "{label}, {value}" (the value is drawn on the right) */
        case ID_MYSITES:   wcscpy(buf, g_us.sites_name); break;
        case ID_REPORT:    wcscpy(buf, US_T_REPORT_NAME); break;
        case ID_L_AV:      wcscpy(buf, US_T_AV); break;
        case ID_UNINSTALL: wcscpy(buf, US_T_UNINSTALL); break;
        case ID_VER_CHECK: {
            /* the version row's text button, right-aligned to 384; its name
             * says what it acts on ("Sürüm 3.0.0 · güncel: Denetle") */
            int w = text_w(f_body, g_us.ver_btn) + 16;
            _snwprintf(buf, 199, L"%ls", g_us.ver_name);
            /* busy: inert but enabled, so the focus stays on it (a disabled
             * focused button would hand the focus to back, and the next
             * Enter would leave the page); drawn as disabled */
            g_ver_laid_act = g_us.ver_act;
            ctl_geom(c, US_EDGE - w, US_Y_VER + 4, w, 32);
            break;
        }
        case ID_EXIT: {
            int w;
            wcscpy(buf, US_T_EXIT);
            w = text_w(f_body, buf) + 16;
            ctl_geom(c, US_EDGE - w, US_Y_EXIT, w, 32);
            break;
        }
        /* Sitelerim: a trash button per row, named for the site it was laid
         * out for; disabled while that site's removal waits */
        case ID_MS_DEL0: case ID_MS_DEL1: case ID_MS_DEL2: case ID_MS_DEL3:
        case ID_MS_DEL4: case ID_MS_DEL5: case ID_MS_DEL6: case ID_MS_DEL7: {
            int k = c->id - ID_MS_DEL0;
            show = show && k < ms_n;
            if (k < ms_n) {
                us_ms_remove_name(g_ms_laid[k], buf, 200);
                enable = !((cur.ms_removing >> k) & 1);
            }
            break;
        }
        case ID_MS_ADD:
            wcscpy(buf, US_MS_ADD);
            ctl_geom(c, 24, us_ms_add_y(ms_n), 352, US_MS_ADD_H);
            break;
        case ID_UN_CANCEL: wcscpy(buf, US_UN_CANCEL); break;
        /* U3g: until armed, every Invoke is refused - the name says to wait
         * (as the busy "Kontrol et"); the label stays "Kaldır" (paint_label) */
        case ID_UN_OK:     wcscpy(buf, us_un_ok_name(cur.un_armed)); break;
        }
        buf[199] = 0;
        GetWindowTextW(c->hwnd, cur_txt, 200);
        if (wcscmp(cur_txt, buf)) SetWindowTextW(c->hwnd, buf);   /* also tells screen readers */
        if (ctl_custom(c) && (WPARAM)SendMessageW(c->hwnd, BM_GETCHECK, 0, 0) != check)
            SendMessageW(c->hwnd, BM_SETCHECK, check, 0);   /* raises the state-change event itself */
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
    ShowWindow(g_edit, g_page == PG_SITE ? SW_SHOWNA : SW_HIDE);
    if (g_page != PG_SITE && focus == g_edit) focus = NULL;
    if (g_page == PG_MYSITES && ms_focus_k >= 0) {
        /* U3d: the focus stays with its site when the rows move; when that
         * site is being removed (its button disabled) or gone, it goes to the
         * next trash button, else the one before, else "Site ekle…" */
        HWND to = NULL;
        for (int j = 0; j < ms_n && !to; j++)
            if (!_wcsicmp(g_ms_laid[j], ms_focus) && ctl_up(ctl(ID_MS_DEL0 + j)->hwnd)) to = ctl(ID_MS_DEL0 + j)->hwnd;
        for (int j = ms_focus_k; j < ms_n && !to; j++)
            if (ctl_up(ctl(ID_MS_DEL0 + j)->hwnd)) to = ctl(ID_MS_DEL0 + j)->hwnd;
        for (int j = ms_focus_k - 1; j >= 0 && !to; j--)
            if (j < ms_n && ctl_up(ctl(ID_MS_DEL0 + j)->hwnd)) to = ctl(ID_MS_DEL0 + j)->hwnd;
        if (!to) to = ctl(ID_MS_ADD)->hwnd;
        /* handed on to another site's button: it ignores presses for one
         * double-click time, as a row that moved under the pointer does, so
         * a second quick Enter / Space never removes a second site */
        for (int j = 0; j < ms_n; j++)
            if (to == ctl(ID_MS_DEL0 + j)->hwnd && _wcsicmp(g_ms_laid[j], ms_focus)) g_ms_laid_at[j] = GetTickCount64();
        if (to != GetFocus()) focus_want(to);   /* at once, or on the next activation */
        focus = to;
    }
    {
        /* the card's mirror and the next hint's follow the card's height */
        const int moved[2] = { A_SITE_RESULT, A_SITE_NEXT };
        for (int k = 0; k < 2; k++) {
            RECT r = a11y_rect(moved[k]);
            if (g_a11y[moved[k]]) MoveWindow(g_a11y[moved[k]], r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE);
        }
    }
    {
        /* after a "Bu engel aşılamıyor" (or certificate) result the field
         * gets the focus with its text selected (section 7), once per result
         * and only while the user is on the page - never while they are
         * typing: not when the field's text changed after the check was
         * posted (g_field_edited, checked again when the move runs). With
         * the window not active the move waits for its next activation
         * (focus_want, U3f). */
        static unsigned next_seq;
        static int next_code = -1;
        if (g_card.kind != US_K_NONE && g_card.next && (st.site_seq != next_seq || st.site_code != next_code)) {
            next_seq = st.site_seq;
            next_code = st.site_code;
            if (vis && g_page == PG_SITE && !g_field_edited) {
                focus_want_ex(g_edit, 1, 0);
                focus = g_edit;
            }
        }
    }
    {
        wchar_t tip[200];
        method_detail(&st, tip, 200);
        tip_set(TIP_METHOD, rc(0, 0, 0, 0), tip);
        dns_detail(&st, tip, 200);
        tip_set(TIP_DNS, rc(0, 0, 0, 0), tip);
    }
    details_place();                   /* the content at the (clamped) offset, the mirrors, the tooltips */
    a11y_update(&st, &uo);
    {
        /* said once when it appears or changes while the window is open:
         * home's headline / sub-line when they become another text (not
         * when only a number in them moves), the top notice, the site
         * check's card when it becomes another card or another title (not
         * on every step of a search: its mirror has the step) */
        static int said_head = -1, said_sub = -1;
        static wchar_t said_notice[UH_TEXT], said_site[US_TEXT + 16];
        static int known_notice, known_site;
        if (said_head >= 0 && vis && g_page == PG_HOME && (uo.head_id != said_head || uo.sub_id != said_sub)) {
            wchar_t b[600];
            home_sentence(&uo, b, 600);
            announce(b);
        }
        said_head = uo.head_id;
        said_sub = uo.sub_id;
        announce_change(said_notice, UH_TEXT, &known_notice, uo.nnotice ? uo.notice[0].text : L"",
                        vis && g_page == PG_HOME);
        {
            wchar_t key[US_TEXT + 16];
            _snwprintf(key, US_TEXT + 15, L"%d|%ls", g_card.kind != US_K_NONE ? g_card.id : -1, g_card.title);
            key[US_TEXT + 15] = 0;
            if (known_site && vis && g_page == PG_SITE && g_card.kind != US_K_NONE && wcscmp(said_site, key)) {
                wchar_t b[600];
                _snwprintf(b, 599, L"%ls%ls %ls", g_card.title, stop(g_card.title), g_card.text);
                b[599] = 0;
                announce(b);
            }
            wcscpy(said_site, key);
            known_site = 1;
        }
    }
    /* the focused control went (hidden, disabled) while the window is active:
     * the page's safe control, unless a move that can still run is wanted. (Not active:
     * WM_ACTIVATE gives the focus back and checks the control is still up.) */
    if (!focus && focus_window_active() && !focus_want_live()) focus_want(page_safe(g_page));
    note_hold();
    spinner_update();
    cache_drop();
    RedrawWindow(g_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

static void update_controls(void) {
    apply_view(0);
}

/* The indeterminate arc is on screen (home, window visible): its spinner runs
 * from when it appeared - after spin-max it stands still as a 3/4 arc; it
 * starts again only when the arc disappears and comes back (another state,
 * page, hidden). Reduced motion: still at once. */
static void spinner_update(void) {
    int want = view_visible() && !g_preview_shot && g_page == PG_HOME && g_gl_v == UH_GL_BUSY_IND;
    if (want && !g_spin_on) {
        g_spin_on = 1;
        g_spin_start = now_ms();
        g_spin_frame = -1;
        g_spin_still = 0;
        motion_kick();
    }
    if (!want) g_spin_on = 0;   /* the timer stops itself when nothing else moves */
}

/* ---------- navigation (V3-SPEC sections 2, 7) ----------
 * Home is the root; Ayrıntılar, Ayarlar and Site kontrolü are pushed on it
 * and left with back (the app bar's button, Esc, Alt+Left), which gives the
 * focus back to the control that opened the page. A page change crossfades
 * the two pages (motion.duration.page, out) over a child window that shows
 * the blend of their pictures; with reduced motion, hidden, or in a
 * --ui-preview shot it is instant. */
static void do_click(int id);

/* tab (z-) order of the back button: first on every pushed page, last on
 * Site kontrolü (field, Kontrol et, İptal, back); the page title before it */
static void nav_zorder(void) {
    const UINT fl = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOREDRAW;
    HWND back = ctl(ID_BACK)->hwnd;
    if (!back || !g_a11y[A_TITLE]) return;
    if (g_page == PG_SITE) {
        SetWindowPos(back, g_a11y[A_SITE_NEXT], 0, 0, 0, 0, fl);
        SetWindowPos(g_a11y[A_TITLE], HWND_TOP, 0, 0, 0, 0, fl);
    } else {
        SetWindowPos(back, HWND_TOP, 0, 0, 0, 0, fl);
        SetWindowPos(g_a11y[A_TITLE], back, 0, 0, 0, 0, fl);   /* the title right after back */
    }
}

/* the client area as it is on screen now, into slot i of the crossfade */
static int xf_capture(int i, int w, int h) {
    BITMAPINFO bi;
    HDC sdc = GetDC(NULL), mem;
    HBITMAP old;
    int ok;
    void *bits = NULL;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    g_xf.bmp[i] = sdc ? CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    g_xf.bits[i] = (unsigned int *)bits;
    mem = sdc ? CreateCompatibleDC(sdc) : NULL;
    if (sdc) ReleaseDC(NULL, sdc);
    if (!g_xf.bmp[i] || !mem) {
        if (mem) DeleteDC(mem);
        return 0;
    }
    if (i == 2) {                      /* the blend: filled by xf_paint */
        DeleteDC(mem);
        return 1;
    }
    old = (HBITMAP)SelectObject(mem, g_xf.bmp[i]);
    ok = PrintWindow(g_wnd, mem, 1 /* PW_CLIENTONLY */) != 0;
    SelectObject(mem, old);
    DeleteDC(mem);
    GdiFlush();
    return ok;
}

static void xf_paint(HDC dc) {
    unsigned int wb, wa, n;
    motion_ms_t t;
    HDC mem;
    HBITMAP old;
    if (!g_xf.on || !g_xf.bits[0] || !g_xf.bits[1] || !g_xf.bits[2]) return;
    t = now_ms() - g_xf.t0;
    if (t < 0) t = 0;
    wb = (unsigned int)(ease(MOTION_OUT, (double)t, TOK_MOTION_DURATION_PAGE) * 256.0 + 0.5);
    if (wb > 256) wb = 256;
    wa = 256 - wb;
    n = (unsigned int)g_xf.w * (unsigned int)g_xf.h;
    GdiFlush();
    for (unsigned int i = 0; i < n; i++) {
        unsigned int a = g_xf.bits[0][i], b = g_xf.bits[1][i];
        unsigned int rb = (((a & 0xff00ffu) * wa + (b & 0xff00ffu) * wb) >> 8) & 0xff00ffu;
        unsigned int gg = (((a & 0x00ff00u) * wa + (b & 0x00ff00u) * wb) >> 8) & 0x00ff00u;
        g_xf.bits[2][i] = rb | gg;
    }
    mem = CreateCompatibleDC(dc);
    if (!mem) return;
    old = (HBITMAP)SelectObject(mem, g_xf.bmp[2]);
    BitBlt(dc, 0, 0, g_xf.w, g_xf.h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
}

/* the overlay: shows the blend, takes no clicks, is never printed */
static LRESULT CALLBACK xf_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCHITTEST:   return HTTRANSPARENT;
    case WM_ERASEBKGND:  return 1;
    case WM_PRINT:
    case WM_PRINTCLIENT: return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        xf_paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void un_ok_timer(void);
static int g_pv_un_armed;              /* --ui-preview uninstall-armed: "Kaldır" armed at once (shots) */
static int g_un_ok_painted = -1;       /* the look "Kaldır" was last painted with: 0 disabled, 1 armed */

static void page_switch(int p, HWND focus_to, int fade) {
    RECT cr;
    int can, moved = p != g_page;
    if (g_xf.on) xf_free();
    GetClientRect(g_wnd, &cr);
    can = fade && p != g_page && motion_allowed() && cr.right > 0 && cr.bottom > 0;
    if (can) {
        g_xf.w = cr.right;
        g_xf.h = cr.bottom;
        can = xf_capture(0, cr.right, cr.bottom);
        if (!can) xf_free();
    }
    if (p == PG_DETAILS && g_page != PG_DETAILS) {   /* a visit to Ayrıntılar starts at its top */
        g_scroll = 0;
        g_wheel_acc = 0;
    }
    if (p == PG_MYSITES && g_page != PG_MYSITES)     /* U3d: rows that were there before it opened */
        for (int k = 0; k < US_MS_MAX; k++) g_ms_laid_at[k] = 0;
    if (p != g_page) g_page_at = GetTickCount64();
    g_page = p;
    g_hot = 0;
    if (!g_realized) { g_page_deferred = 1; return; }   /* H5: recorded; ui_realize switches to it */
    nav_zorder();
    update_controls();
    spinner_update();
    note_hold();                       /* U3g: the note's hold pauses off home, runs on back on it */
    if (g_cue_req && moved) nav_cues(g_cue_req == CUE_HIDE);
    /* the page's first control (or the one named): at once while the window
     * is active, else on its next activation (focus_want, U3f); a remembered
     * control only where uictl_focus_returns allows it ("Vazgeç" on every
     * arrival at the uninstall confirmation, never a destructive control) */
    focus_want(focus_to && ctl_up(focus_to) && uictl_focus_returns(p, GetDlgCtrlID(focus_to)) ? focus_to
                                                                                              : page_first(p));
    un_ok_timer();                     /* U3d: "Kaldır" armed later; or the timer goes with the page */
    if (!can) return;
    if (!xf_capture(1, cr.right, cr.bottom) || !xf_capture(2, cr.right, cr.bottom)) {
        xf_free();
        return;
    }
    g_xf.ov = CreateWindowExW(0, L"TurkishDPI_xf", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, cr.right,
                              cr.bottom, g_wnd, NULL, g_inst, NULL);
    if (!g_xf.ov) {
        xf_free();
        return;
    }
    SetWindowPos(g_xf.ov, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    xf_annotate(1);
    g_xf.t0 = now_ms();
    g_xf.on = 1;
    InvalidateRect(g_xf.ov, NULL, FALSE);
    motion_kick();
}

/* U3d review: the uninstall confirmation's "Kaldır" runs only once the page
 * has been fully shown (its crossfade over) for one double-click time: the
 * double click that opened "Kaldır…", or an Enter meant for the page below,
 * cannot confirm it */
static int un_ok_armed(void) {
    unsigned long long now = GetTickCount64(), at = g_page_at > g_xf_done_at ? g_page_at : g_xf_done_at;
    if (g_pv_un_armed) return g_page == PG_UNINSTALL;
    return g_page == PG_UNINSTALL && !g_xf.on && at && now >= at && now - at >= GetDoubleClickTime();
}

/* "Kaldır" looks disabled until un_ok_armed(); this one-shot timer repaints
 * it once at the arming moment (re-set while a crossfade still runs) and is
 * killed when the page is left */
#define TIMER_UNARM 8
static void un_ok_timer(void) {
    unsigned long long now = GetTickCount64(), at = g_page_at > g_xf_done_at ? g_page_at : g_xf_done_at;
    unsigned long long due = at + GetDoubleClickTime();
    if (!g_wnd) return;
    if (g_page != PG_UNINSTALL) { KillTimer(g_wnd, TIMER_UNARM); return; }
    if (un_ok_armed()) {
        const ctl_t *c = ctl(ID_UN_OK);
        KillTimer(g_wnd, TIMER_UNARM);
        if (c && c->hwnd) InvalidateRect(c->hwnd, NULL, FALSE);   /* its armed look */
        if (g_shown_valid && !g_shown.un_armed) update_controls();   /* U3g: its name loses ", bekleyin" */
        return;
    }
    SetTimer(g_wnd, TIMER_UNARM, g_xf.on || due <= now ? GetDoubleClickTime() : (UINT)(due - now) + 1, NULL);
}

/* the control on the page below that opened this one */
static int nav_opener_default(int p) {
    return p == PG_SETTINGS ? ID_GEAR : p == PG_DETAILS ? ID_DETAILS : p == PG_MYSITES ? ID_MYSITES
         : p == PG_UNINSTALL ? ID_UNINSTALL : ID_ACTION;
}

/* p opened from the current page. U3g (decision 16.27), p already below on
 * the stack: a shortcut (Ctrl+K, Ctrl+, - and the tray's "Bir siteyi kontrol
 * et…") goes back down to it, as before; a control of the current page
 * (from_control: "Site ekle…" on Sitelerim) opens it on top, so back returns
 * to the page the control is on - p's older entry leaves the stack. Every
 * page is on the stack at most once and the current page never, so a push
 * that takes one entry out never makes the stack longer; the exhaustive walk
 * of every control and shortcut (decision 16.27) reaches at most 4 pages
 * below the current one (home > Ayrıntılar > Ayarlar > Kaldır > Site
 * kontrolü): g_nav[4] is never full when a push needs it. */
static void nav_push_ex(int p, int from_control) {
    HWND f = GetFocus();
    int opener = f && GetParent(f) == g_wnd && uictl_known(GetDlgCtrlID(f)) ? GetDlgCtrlID(f)
                                                                              : nav_opener_default(p);
    if (p == g_page) return;
    for (int i = 0; i < g_nav_n; i++) {
        if (g_nav[i].page != p) continue;
        if (from_control && p != PG_HOME) {   /* its older entry goes; pushed on top below */
            for (int j = i; j + 1 < g_nav_n; j++) g_nav[j] = g_nav[j + 1];
            g_nav_n--;
            break;
        }
        {                              /* already below: go back down to it */
            HWND o = ctl(g_nav[i].opener) ? ctl(g_nav[i].opener)->hwnd : NULL;
            g_nav_n = i;
            page_switch(p, o, 1);
            return;
        }
    }
    if (p == PG_HOME) {
        g_nav_n = 0;
        page_switch(p, NULL, 1);
        return;
    }
    if (g_nav_n >= (int)(sizeof(g_nav) / sizeof(g_nav[0]))) return;
    g_nav[g_nav_n].page = g_page;
    g_nav[g_nav_n].opener = opener;
    g_nav_n++;
    page_switch(p, page_first(p), 1);
}

static void nav_push(int p) {          /* a shortcut / the tray (see nav_push_ex) */
    nav_push_ex(p, 0);
}

static void nav_open(int p) {          /* a control of the current page (see nav_push_ex) */
    nav_push_ex(p, 1);
}

static void site_cancel(void);

/* Leaving Site kontrolü back (the back button, Alt+Left, a second Esc)
 * cancels the search that runs there (section 5). */
static void nav_back(void) {
    nav_t e;
    ctl_t *o;
    if (g_nav_n <= 0) return;
    if (g_page == PG_SITE && g_card.busy) site_cancel();
    e = g_nav[--g_nav_n];
    o = ctl(e.opener);
    page_switch(e.page, o ? o->hwnd : NULL, 1);
}

/* --ui-preview --page and the like: the page at once, as if opened from home */
static void show_page(int p) {
    g_nav_n = 0;
    if (p == PG_MYSITES || p == PG_UNINSTALL) {   /* U3d: opened from Ayarlar */
        g_nav[0].page = PG_HOME;
        g_nav[0].opener = ID_GEAR;
        g_nav[1].page = PG_SETTINGS;
        g_nav[1].opener = nav_opener_default(p);
        g_nav_n = 2;
    } else if (p != PG_HOME) {
        g_nav[0].page = PG_HOME;
        g_nav[0].opener = nav_opener_default(p);
        g_nav_n = 1;
    }
    page_switch(p, NULL, 0);
}

/* U3g (decision 16.27): the window shown again (ui_show) or restored from
 * minimized on the uninstall confirmation: "Kaldır" is armed one double-click
 * time after that, not after the page's first show - the click or Enter that
 * brought the window back cannot confirm it */
static void un_rearm(void) {
    const ctl_t *c;
    if (g_page != PG_UNINSTALL || !g_realized) return;
    g_page_at = GetTickCount64();
    un_ok_timer();
    update_controls();                 /* its name says ", bekleyin" again */
    c = ctl(ID_UN_OK);
    if (c && c->hwnd) InvalidateRect(c->hwnd, NULL, FALSE);   /* its disabled look */
}

/* The window goes to the tray (the caption's close button, WM_CLOSE). U3g
 * (decision 16.27): the uninstall confirmation does not survive it - the page
 * below it (Ayarlar) is shown instead, so no later show opens on "Kaldır". */
static void ui_hide(void) {
    ShowWindow(g_wnd, SW_HIDE);
    g_last_focus = NULL;    /* shown again: starts on page_safe() */
    g_was_away = 1;
    spinner_update();
    motion_stop_all();
    note_pause();
    if (g_realized && g_page == PG_UNINSTALL && g_nav_n > 0) {
        nav_t e = g_nav[--g_nav_n];
        ctl_t *o = ctl(e.opener);
        page_switch(e.page, o ? o->hwnd : NULL, 0);
        apply_view(1);      /* its controls now (Tab or a screen reader never meets the old page's) */
    }
    cache_free();           /* the hidden window keeps no page bitmap */
}

/* Alt+Left back, Ctrl+K Site kontrolü, Ctrl+, Ayarlar, F5 on Ayrıntılar
 * "Yeniden tara" (V3-SPEC section 7); 1 = handled. Esc arrives as IDCANCEL.
 * U3d: Backspace is back too on a pushed page, except in the site field
 * (where it deletes a character). */
static int nav_key_run(UINT msg, WPARAM wp, LPARAM lp);
static int nav_key(UINT msg, WPARAM wp, LPARAM lp) {
    int was = g_cue_req, r;
    g_cue_req = CUE_SHOW;              /* a page opened by a key shows the focus cues (U3f) */
    r = nav_key_run(msg, wp, lp);
    g_cue_req = was;
    return r;
}

static int nav_key_run(UINT msg, WPARAM wp, LPARAM lp) {
    int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0, alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    if (!g_realized) return 0;         /* H5: a hidden window without content (active after the tray menu) */
    /* U3g (decision 16.27): a window hidden to the tray (still the foreground
     * window after its tray menu) or minimized takes no shortcut */
    if (!view_visible()) return 0;
    if (msg == WM_SYSKEYDOWN && wp == VK_LEFT && alt && !ctrl) {
        if (!(lp & 0x40000000)) nav_back();   /* B5: held, it goes back once (as Backspace) */
        return 1;
    }
    if (msg != WM_KEYDOWN || alt) return 0;
    if (!ctrl && wp == VK_BACK && g_page != PG_HOME && (!g_edit || GetFocus() != g_edit)) {
        /* a held key repeats: only the first press goes back, never page
         * after page (lParam bit 30: the key was already down, as the Enter /
         * Space code checks it) */
        if (!(lp & 0x40000000)) nav_back();
        return 1;
    }
    if (ctrl && wp == 'K') {
        nav_push(PG_SITE);
        return 1;
    }
    if (ctrl && MapVirtualKeyW((UINT)wp, 2 /* MAPVK_VK_TO_CHAR */) == L',') {
        nav_push(PG_SETTINGS);
        return 1;
    }
    if (!ctrl && wp == VK_F5 && g_page == PG_DETAILS) {
        g_click_shortcut = 1;          /* runs also while "Yeniden tara" is scrolled away */
        do_click(ID_RESCAN);
        g_click_shortcut = 0;
        return 1;
    }
    return 0;
}

/* ---------- painting: the page's static layer ---------- */
static void paint_appbar(HDC dc) {
    if (g_page == PG_HOME) {
        brand_mark(dc, 24, 14);
        text(dc, f_title, P->text, rc(52, 13, 200, 22), L"TurkishDPI", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    } else {
        text(dc, f_title, P->text, rc(52, 13, 300, 22), page_title(g_page),
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
}

/* Ayrıntılar' notice row (decision 16.18) at window y, h high: the notice's
 * tint, its 16 px icon centred at x 40, its text from 56 on one line or two
 * (decision 16.26: the row is then 48 high; past two lines it ends at a word
 * with "…", the screen-reader mirror has all of it) and room for its button
 * (ID_DN_ACTk) */
static void paint_dn_row(HDC dc, const uh_notice_t *n, int k, int y, int h) {
    int kind = n->tone == UH_NT_ERROR ? GL_CIRCLE_CROSS : n->tone == UH_NT_WARN ? GL_CIRCLE_BANG : GL_INFO;
    COLORREF fill = notice_tint(n->tone);
    fill_round(dc, rc(24, y, 352, h), TOK_RADIUS_CONTROL, fill, g_hc ? (long)P->border : -1, SF(1));
    glyph(dc, kind, SF(40), SF(y + h / 2.0f), SF(16), SF(1.5f), notice_color(n->tone));
    /* U3g (N4): the decision details_measure made for this row (its height) */
    if (k >= 0 && k < UH_MAX_NOTICES && dn_fit_same(&g_dn_fit[k], n))
        notice_draw(dc, n, 0, y, h, P->text, g_dn_fit[k].s, g_dn_fit[k].lines, g_dn_fit[k].brk);
    else
        notice_text(dc, n, 0, y, h, P->text);
}

/* one info row at content y: the label at 24, the value at 136 on one or two
 * lines (brk: the space where line 2 begins; "—" in text.secondary) */
static void dt_row(HDC dc, int cy, const wchar_t *label, const wchar_t *value, int lines, int brk, int known, int w) {
    int y = vy(cy) + UD_ROW_TEXT_DY;
    COLORREF col = known ? P->text : P->text2;
    text(dc, f_body, P->text2, rc(24, y, DTL_VALUE_X - 8 - 24, UD_LINE_H), label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (lines > 1 && brk > 0 && brk < (int)wcslen(value)) {
        wchar_t first[128];
        int k = brk < 127 ? brk : 127;
        memcpy(first, value, (size_t)k * sizeof(wchar_t));
        first[k] = 0;
        text(dc, f_body, col, rc(DTL_VALUE_X, y, w, UD_LINE_H), first, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        text(dc, f_body, col, rc(DTL_VALUE_X, y + UD_LINE_H, w, UD_LINE_H), value + brk + 1,
             DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    } else {
        text(dc, f_body, col, rc(DTL_VALUE_X, y, w, UD_LINE_H), value, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
}

/* Ayrıntılar (decision 16.23): the scrolling content between 52 and 421,
 * clipped to it - every notice, the info rows, a divider, the "Test siteleri"
 * heading (its "Yeniden tara" is a control), every test site - then the
 * position indicator when the content overflows, the footer divider. */
static void paint_details(HDC dc, const ui_state_t *st) {
    RECT v = view_rect();
    dt_text_t t;
    int sv = SaveDC(dc), nt = dt_nsites(st), ty, th;

    IntersectClipRect(dc, v.left, v.top, v.right, v.bottom);
    for (int k = 0; g_hout_valid && k < g_dl.nnotice && k < g_hout.nnotice; k++)
        paint_dn_row(dc, &g_hout.notice[k], k, vy(g_dl.notice_y[k]), g_dl.notice_h[k]);

    details_texts(st, dc, &t);
    dt_row(dc, g_dl.row_y[UD_ROW_NET], L"Ağ", t.net, t.net_lines, t.net_brk, t.net_known, DTL_VALUE_W);
    dt_row(dc, g_dl.row_y[UD_ROW_METHOD], L"Yöntem", t.method, t.method_lines, t.method_brk, t.method_known,
           dt_method_w());
    dt_row(dc, g_dl.row_y[UD_ROW_SPEED], L"Hız", t.speed, 1, 0, t.speed_known, DTL_VALUE_W);
    dt_row(dc, g_dl.row_y[UD_ROW_DNS], L"DNS", t.dns, 1, 0, t.dns_known, DTL_VALUE_W);
    dt_row(dc, g_dl.row_y[UD_ROW_LEARNED], L"Öğrenilen", t.learned, 1, 0, 1, DTL_VALUE_W);

    hline(dc, 24, vy(g_dl.divider_y), 352);
    text(dc, f_button, P->text, rc(24, vy(g_dl.rescan_y), 200, 32), L"Test siteleri",
         DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    for (int i = 0; i < nt; i++) {
        /* icon 16 at x 24, the name from 48 (shortened in the middle), the
         * value right-aligned in 256..376 */
        int y = vy(g_dl.sites_y + UD_SITE_H * i), ok = st->target_ok[i];
        wchar_t name[UI_HOST_CAP], val[32];
        HGDIOBJ o;
        COLORREF gc = ok < 0 ? P->text3 : ok ? P->ok : P->error;
        glyph(dc, ok < 0 ? GL_DASH : ok ? GL_CHECK : GL_CROSS, SF(32), SF(y + UD_SITE_H / 2.0f),
              SF(TOK_SIZE_ICON_SM), SF(1.5f), gc);
        o = SelectObject(dc, f_body);
        ud_fit_middle(st->target[i], S(200), measure_dc, dc, name, UI_HOST_CAP);
        SelectObject(dc, o);
        text(dc, f_body, P->text, rc(48, y + 6, 200, UD_LINE_H), name, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ud_site_value(ok, st->target_ms[i], val, 32);
        text(dc, f_body, ok < 0 ? P->text3 : ok ? P->text2 : P->error, rc(256, y + 6, 120, UD_LINE_H), val,
             DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    if (!nt)
        text(dc, f_body, P->text2, rc(24, vy(g_dl.sites_y) + 6, 352, UD_LINE_H), L"Test sitesi yok",
             DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    RestoreDC(dc, sv);

    /* the position indicator: only when the content overflows; no scroll bar */
    if (ud_thumb(g_scroll, g_dl.height, UD_VIEW_H, UD_VIEW_H - 8, TOK_SIZE_SCROLL_INDICATOR_MIN, &ty, &th))
        fill_round(dc, rc(392, UD_VIEW_TOP + 4 + ty, TOK_SIZE_SCROLL_INDICATOR, th), TOK_SIZE_SCROLL_INDICATOR / 2.0f,
                   P->control, -1, 0);
    hline(dc, 0, 463, 400);
}

/* Ayarlar (U3d, V3-SPEC 4): ListRows. The rows are controls (they draw
 * themselves); the page paints the dividers between the groups, the version
 * row's label (its button "Denetle" is the control on its right) and the
 * footer divider above "Çıkış". */
static void paint_settings(HDC dc, const ui_state_t *st) {
    const ctl_t *vc = ctl(ID_VER_CHECK);
    int lw = (vc ? vc->x : US_EDGE) - 8 - 24;
    (void)st;
    hline(dc, 24, US_DIV1, 352);
    hline(dc, 24, US_DIV2, 352);
    hline(dc, 24, US_DIV3, 352);
    text(dc, f_body, P->text, rc(24, US_Y_VER + 10, lw, 20), g_us.ver_label,
         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    hline(dc, 0, US_FOOT_DIV, 400);
}

/* Sitelerim (U3d, V3-SPEC 4.1): the intro (or the empty text in its place),
 * one row per user site - its last result as on Ayrıntılar (icon 16 at x
 * 24, the name from 48) when any row has one, else the name alone at 24; the
 * value right-aligned before the trash button; a divider under each row.
 * Never scrolls: eight rows and "Site ekle…" fit (uisettings_test). */
static void paint_mysites(HDC dc, const ui_state_t *st) {
    int idx[US_MS_MAX], n = ms_rows(st, idx), icons = 0;
    text(dc, f_body, P->text2, rc(24, US_MS_INTRO_Y, 352, US_MS_INTRO_H), n ? US_MS_INTRO : US_MS_EMPTY,
         DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS);
    for (int k = 0; k < n; k++)
        if (st->target_ok[idx[k]] >= 0) icons = 1;
    for (int k = 0; k < n; k++) {
        int i = idx[k], y = us_ms_row_y(k), ok = st->target_ok[i], rm = ms_removing(st, st->target[i]);
        int nx = icons ? 48 : 24, vx = 236, vw = US_MS_TRASH_X - 8 - vx;
        wchar_t name[UI_HOST_CAP], val[32];
        HGDIOBJ o;
        us_ms_value(ok, st->target_ms[i], rm, val, 32);
        if (icons)
            glyph(dc, ok < 0 ? GL_DASH : ok ? GL_CHECK : GL_CROSS, SF(32), SF(y + US_MS_ROW_H / 2.0f),
                  SF(TOK_SIZE_ICON_SM), SF(1.5f), rm || ok < 0 ? P->text3 : ok ? P->ok : P->error);
        o = SelectObject(dc, f_body);
        ud_fit_middle(st->target[i], S((val[0] ? vx - 8 : US_MS_TRASH_X - 8) - nx), measure_dc, dc, name, UI_HOST_CAP);
        SelectObject(dc, o);
        text(dc, f_body, rm ? P->text3 : P->text, rc(nx, y + 10, (val[0] ? vx - 8 : US_MS_TRASH_X - 8) - nx, 20), name,
             DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        if (val[0])
            text(dc, f_body, rm || ok < 0 ? P->text3 : ok ? P->text2 : P->error, rc(vx, y + 10, vw, 20), val,
                 DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        hline(dc, 24, y + US_MS_ROW_H, 352);
    }
}

/* the uninstall confirmation (U3d, V3-SPEC 4.2, decision 16.24): what goes,
 * as a list, and what stays; "Vazgeç" / "Kaldır" are the controls below */
static void paint_uninstall(HDC dc) {
    text(dc, f_body, P->text, rc(24, US_UN_LEAD_Y, 352, 40), US_UN_LEAD,
         DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS);
    for (int i = 0; i < US_UN_ITEMS; i++) {
        int y = US_UN_ITEM_Y0 + US_UN_ITEM_PITCH * i;
        fill_round(dc, rc(28, y + 8, 4, 4), 2.0f, P->text2, -1, 0);
        text(dc, f_body, P->text2, rc(40, y, 336, 20), us_un_item(i), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    text(dc, f_caption, P->text3, rc(24, US_UN_NOTE_Y, 352, US_UN_NOTE_H), US_UN_NOTE,
         DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS);
}

/* Site kontrolü (section 5): only the prompt is static; the field's frame,
 * its error line, the hint / the card and the next hint change with focus,
 * hover and motion and are live (paint_site_live) */
static void paint_site(HDC dc) {
    text(dc, f_body, P->text2, rc(24, 64, 352, 20), US_PROMPT, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

static void paint(HDC dc, RECT client) {
    ui_state_t st;
    HBRUSH bg = CreateSolidBrush(P->bg);
    snapshot(&st);
    FillRect(dc, &client, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);
    paint_appbar(dc);
    if (g_page == PG_HOME) hline(dc, 0, 463, 400);   /* the footer divider; the rest of home is live */
    else if (g_page == PG_DETAILS) paint_details(dc, &st);
    else if (g_page == PG_SETTINGS) paint_settings(dc, &st);
    else if (g_page == PG_MYSITES) paint_mysites(dc, &st);
    else if (g_page == PG_UNINSTALL) paint_uninstall(dc);
    else paint_site(dc);
}

/* ---------- painting: the live layer ---------- */
static int measure_dc(void *ctx, const wchar_t *s, int len) {
    SIZE sz = { 0, 0 };
    GetTextExtentPoint32W((HDC)ctx, s, len, &sz);
    return sz.cx;
}

/* home's sub-line: centred, broken by uh_wrap (balanced, at most three
 * lines); a text that does not fit three lines (the controller's own detail
 * can be long) ends at a word with "…" (uh_fit_words), never mid-word */
static void paint_sub(HDC dc, const wchar_t *in, COLORREF col) {
    int brk[2], lines, start = 0;
    wchar_t s[UH_TEXT];
    size_t len;
    HGDIOBJ o = SelectObject(dc, f_body);
    uh_fit_words(in, S(352), measure_dc, dc, 2, s, UH_TEXT);
    len = wcslen(s);
    lines = uh_wrap(s, S(352), measure_dc, dc, brk, 2);
    SelectObject(dc, o);
    for (int i = 0; i < lines && i < 3; i++) {
        wchar_t line[UH_TEXT];
        int end = i < lines - 1 ? brk[i] : (int)len, n = end - start;
        if (n < 0) n = 0;
        if (n > UH_TEXT - 1) n = UH_TEXT - 1;
        memcpy(line, s + start, (size_t)n * sizeof(wchar_t));
        while (n > 0 && line[n - 1] == L' ') n--;   /* centred: a run's spaces before the break do not count */
        line[n] = 0;
        text(dc, f_body, col, rc(24, 254 + 20 * i, 352, 20), line, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        start = end + 1;
    }
}

/* the notice n, a of the way in (0 the background, 1 there) */
static void paint_notice(HDC dc, const uh_notice_t *n, double a) {
    RECT r = notice_rect();
    COLORREF fill = lerp_c(P->bg, notice_tint(n->tone), a);
    int kind = n->tone == UH_NT_ERROR ? GL_CIRCLE_CROSS : n->tone == UH_NT_WARN ? GL_CIRCLE_BANG : GL_INFO;
    fill_round(dc, r, TOK_RADIUS_CONTROL, fill, g_hc ? (long)P->border : -1, SF(1));
    glyph(dc, kind, SF(46), SF(399), SF(16), SF(1.5f), lerp_c(fill, notice_color(n->tone), a));
    /* one line, or two beside the action (decision 16.26); past two lines it
     * ends at a word with "…" (the mirror and Ayrıntılar' list have it all) */
    notice_text(dc, n, 1, 375, TOK_SIZE_NOTICE_HEIGHT, lerp_c(fill, P->text, a));
}

/* Site kontrolü's card c, a of the way in (0 the page, 1 there): bg.raised,
 * 1 px border.subtle, r12; the 24 px glyph in its tone at (40, +16); the
 * title (body-strong, text.primary) and the sentence (body, text.secondary)
 * in the text column; the progress bar (h4, r2, status.busy on a
 * border.subtle track) 12 below the sentence */
static void card_paint(HDC dc, const card_t *c, double a, motion_ms_t now) {
    static const int gl[] = { GL_CHECK, GL_REFRESH, GL_CROSS, GL_BANG };   /* US_GL_* */
    int y = SC_CARD_Y, start = 0, len = (int)wcslen(c->text);
    COLORREF fill = lerp_c(P->bg, P->surface, a);
    COLORREF tone = c->o.tone == US_TONE_OK ? P->ok : c->o.tone == US_TONE_BUSY ? P->busy
                  : c->o.tone == US_TONE_ERROR ? P->error : P->warn;
    int g = c->o.glyph >= 0 && c->o.glyph < (int)(sizeof(gl) / sizeof(gl[0])) ? gl[c->o.glyph] : GL_BANG;
    fill_round(dc, rc(24, y, 352, c->h), TOK_RADIUS_CARD, fill, (long)lerp_c(P->bg, P->border, a), SF(1));
    glyph(dc, g, SF(40 + TOK_SIZE_ICON_LG / 2.0f), SF(y + 16 + TOK_SIZE_ICON_LG / 2.0f), SF(TOK_SIZE_ICON_LG), SF(2.0f),
          lerp_c(fill, tone, a));
    text(dc, f_button, lerp_c(fill, P->text, a), rc(SC_TEXT_X, y + 16, c->tw, TOK_TYPE_BODY_LINE), c->o.title,
         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    y += 16 + TOK_TYPE_BODY_LINE + 4;
    for (int i = 0; c->text[0] && i < c->lines; i++) {
        wchar_t line[US_TEXT];
        int end = i < c->lines - 1 && i < 2 ? c->brk[i] : len, n = end - start;
        if (n < 0) n = 0;
        if (n > US_TEXT - 1) n = US_TEXT - 1;
        memcpy(line, c->text + start, (size_t)n * sizeof(wchar_t));
        line[n] = 0;
        text(dc, f_body, lerp_c(fill, P->text2, a), rc(SC_TEXT_X, y, c->tw, TOK_TYPE_BODY_LINE), line,
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        start = end + 1;
        y += TOK_TYPE_BODY_LINE;
    }
    if (c->o.progress && c->o.total > 0) {
        double v = c == &g_cd ? motion_value(&g_bar, now) : (double)c->o.pos / c->o.total;
        RECT t = rc(SC_TEXT_X, y + 12, c->tw, TOK_SIZE_PROGRESS_HEIGHT), f = t;
        if (v < 0) v = 0;
        if (v > 1) v = 1;
        f.right = f.left + (int)((t.right - t.left) * v + 0.5);
        fill_round(dc, t, TOK_SIZE_PROGRESS_HEIGHT / 2.0f, lerp_c(fill, P->border, a), -1, 0);
        if (f.right - f.left >= 2) fill_round(dc, f, TOK_SIZE_PROGRESS_HEIGHT / 2.0f, lerp_c(fill, P->busy, a), -1, 0);
    }
}

/* the pointer is over the site field (edit_proc) */
static int g_edit_hot;

/* Site kontrolü's live part: the field's frame (TextField: bg.raised; 1 px
 * border.control, hover 1 px text.secondary, focus 2 px focus, error 2 px
 * status.error), the error line, the empty hint or the card, the next hint */
static void paint_site_live(HDC dc, motion_ms_t now) {
    const wchar_t *err = site_err_text();
    /* a shot shows the field as it is on entry: focused (unless --focus names a control) */
    int focus = g_preview_shot ? !g_preview_focus : GetFocus() == g_edit;
    COLORREF bc = err[0] ? P->error : focus ? P->focus : g_edit_hot ? P->text2 : P->control;
    double a;
    const card_t *c;
    fill_round(dc, rc(24, 92, 352, TOK_SIZE_FIELD_HEIGHT), TOK_RADIUS_CONTROL, P->surface, (long)bc,
               SF(err[0] || focus ? 2.0f : 1.0f));
    if (err[0])
        text(dc, f_caption, P->error, rc(24, 136, 352, 16), err, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    c = card_look(now, &a);
    if (!c) {
        text(dc, f_caption, P->text3, rc(24, SC_CARD_Y, 352, 32), US_HINT,
             DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS);
        return;
    }
    if (a > 0) card_paint(dc, c, a, now);
    if (c == &g_cd && c->o.next)
        text(dc, f_body, lerp_c(P->bg, P->text2, a), rc(24, SC_CARD_Y + c->h + 12, 352, TOK_TYPE_BODY_LINE), US_NEXT,
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* the site field's frame changed (focus, hover, error) */
static void field_invalidate(void) {
    RECT r = rc(24, 92, 352, 60);    /* the frame and the error line */
    if (g_wnd) InvalidateRect(g_wnd, &r, FALSE);
}

/* buttons whose focus ring lies outside them, drawn by the window (V3-SPEC
 * section 1: 2 px, its outer edge 4 px outside the control) */
static int ring_outside(int kind) {
    return kind == K_PRIMARY || kind == K_SECONDARY || kind == K_DANGER || kind == K_TEXT || kind == K_MENU;
}

static int focus_cues(void) {
    return g_preview_shot || !(SendMessageW(g_wnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS);
}

static RECT ring_rect(const ctl_t *c) {
    RECT r = ctl_rect(c);
    InflateRect(&r, S(4), S(4));
    return r;
}

/* what changes on every frame: home's glyph, texts and notice, and the
 * focus ring of the focused button */
static void paint_live(HDC dc) {
    motion_ms_t now = now_ms();
    SetBkMode(dc, TRANSPARENT);
    if (g_page == PG_HOME && g_hout_valid) {
        glyph_look_t l;
        COLORREF col;
        const wchar_t *s;
        double a, ta;
        const uh_notice_t *n;
        glyph_look(now, &l);
        status_glyph(dc, S(152), S(92), &l);
        s = text_look(0, now, P->text, &col);
        text(dc, f_display, col, head_rect(), s, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        s = text_look(1, now, P->text2, &col);
        paint_sub(dc, s, col);
        n = notice_look(now, &a, &ta);
        if (n && a > 0) paint_notice(dc, n, a);
    }
    if (g_page == PG_SITE) paint_site_live(dc, now);
    if (focus_cues()) {
        HWND f = g_preview_shot ? (g_preview_focus && ctl(g_preview_focus) ? ctl(g_preview_focus)->hwnd : NULL)
                                : GetFocus();
        int id = f && GetParent(f) == g_wnd ? GetDlgCtrlID(f) : 0;
        ctl_t *c = uictl_known(id) ? ctl(id) : NULL;
        if (c && ring_outside(c->kind) && ctl_up(c->hwnd)) {
            int sv = SaveDC(dc);
            if (ctl_scrolls(c)) {      /* Ayrıntılar' content: clipped at the viewport's edge */
                RECT v = view_rect();
                IntersectClipRect(dc, v.left, v.top, v.right, v.bottom);
            }
            focus_ring(dc, ring_rect(c), TOK_RADIUS_CONTROL + 4);
            RestoreDC(dc, sv);
        }
    }
}

/* the focus moved to or from control h: its outside ring */
static void ring_invalidate(HWND h) {
    int id = h ? GetDlgCtrlID(h) : 0;
    ctl_t *c = uictl_known(id) ? ctl(id) : NULL;
    if (c && ring_outside(c->kind)) live_invalidate(ring_rect(c));
}

/* Puts the window's area r on dc: the static layer (from the cache, painted
 * first if it was dropped or the size changed; or painted directly with
 * --no-cache) with the live layer over it, composed off screen. */
static void page_blit(HDC dc, const RECT *r) {
    RECT cr;
    HDC mem, comp;
    HBITMAP old, oldc;
    if (!g_realized) return;           /* H5: no GDI+, fonts or controls yet (the window is hidden) */
    GetClientRect(g_wnd, &cr);
    if (cr.right <= 0 || cr.bottom <= 0) return;
    if (g_comp && (g_comp_w != cr.right || g_comp_h != cr.bottom)) {
        DeleteObject(g_comp);
        g_comp = NULL;
    }
    if (!g_comp) {
        g_comp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        g_comp_w = cr.right;
        g_comp_h = cr.bottom;
    }
    if (g_cache && (g_cache_w != cr.right || g_cache_h != cr.bottom)) {
        DeleteObject(g_cache);
        g_cache = NULL;
        g_cache_ok = 0;
    }
    if (!g_cache && !g_no_cache) {
        g_cache = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        g_cache_w = cr.right;
        g_cache_h = cr.bottom;
        g_cache_ok = 0;
    }
    mem = CreateCompatibleDC(dc);
    comp = CreateCompatibleDC(dc);
    if (!mem || !comp || !g_comp || (!g_cache && !g_no_cache)) {   /* out of GDI memory: directly */
        if (mem) DeleteDC(mem);
        if (comp) DeleteDC(comp);
        paint(dc, cr);
        paint_live(dc);
        return;
    }
    oldc = (HBITMAP)SelectObject(comp, g_comp);
    if (g_no_cache) {
        paint(comp, cr);
    } else {
        ui_state_t st;
        old = (HBITMAP)SelectObject(mem, g_cache);
        cache_state(&st);
        if (g_cache_ok && (g_cache_page != g_page || g_cache_scroll != g_scroll || memcmp(&st, &g_cache_st, sizeof(st)))) {
            g_cache_ok = 0;            /* painted from another state */
            if (r->left > 0 || r->top > 0 || r->right < cr.right || r->bottom < cr.bottom)
                InvalidateRect(g_wnd, NULL, FALSE);   /* the rest of the window shows that state too */
        }
        if (!g_cache_ok) {
            g_cache_st = st;           /* recorded first: a change during paint() only paints again */
            g_cache_page = g_page;
            g_cache_scroll = g_scroll;
            paint(mem, cr);
            g_cache_ok = 1;
        }
        BitBlt(comp, r->left, r->top, r->right - r->left, r->bottom - r->top, mem, r->left, r->top, SRCCOPY);
        SelectObject(mem, old);
    }
    IntersectClipRect(comp, r->left, r->top, r->right, r->bottom);
    paint_live(comp);
    SelectClipRgn(comp, NULL);
    BitBlt(dc, r->left, r->top, r->right - r->left, r->bottom - r->top, comp, r->left, r->top, SRCCOPY);
    SelectObject(comp, oldc);
    DeleteDC(comp);
    DeleteDC(mem);
}

/* ---------- painting: owner-drawn buttons ---------- */
/* U3d: the switch rows' texts come from uisettings.c */
static const wchar_t *toggle_title(int id) {
    return us_sw_label(sw_index(id));
}

/* US_ON / US_OFF / US_CHECKING as apply_view last mapped it */
static int toggle_state(int id) {
    return g_us.sw_state[sw_index(id)];
}

/* What a button shows when that differs from its accessible name (the
 * window text): glyphs a screen reader would read out literally, and the
 * notice's action, whose name also says what it acts on. */
static void paint_label(int id, wchar_t *label, int n) {
    if (id == ID_CHANGE) _snwprintf(label, n - 1, L"%ls", ud_mode_label(g_dt_auto));   /* + chevron (K_MENU) */
    else if (id == ID_MYSITES) _snwprintf(label, n - 1, L"%ls", US_T_MYSITES);   /* + "{n} site" (nav_value) */
    else if (id == ID_REPORT) _snwprintf(label, n - 1, L"%ls", US_T_REPORT);     /* + "Göster" */
    else if (id == ID_VER_CHECK) _snwprintf(label, n - 1, L"%ls", g_us.ver_btn);
    else if (id == ID_TEST) _snwprintf(label, n - 1, L"%ls", US_CHECK);   /* the name may add ", bekleyin" */
    else if (id == ID_UN_OK) _snwprintf(label, n - 1, L"%ls", US_UN_OK);  /* ... as this one's (U3g) */
    else if (id == ID_MORE && g_hout_valid) _snwprintf(label, n - 1, L"%ls", g_hout.more);
    else if (id == ID_N_ACT && g_hout_valid && g_hout.nnotice && g_hout.notice[0].action_label)
        _snwprintf(label, n - 1, L"%ls", g_hout.notice[0].action_label);
    else if (id >= ID_DN_ACT0 && id <= ID_DN_ACT5 && g_hout_valid && id - ID_DN_ACT0 < g_hout.nnotice &&
             g_hout.notice[id - ID_DN_ACT0].action_label)
        _snwprintf(label, n - 1, L"%ls", g_hout.notice[id - ID_DN_ACT0].action_label);
    else return;
    label[n - 1] = 0;
}

/* U3d: the text on the right of a nav row ("3 site", "Göster"); "" none */
static const wchar_t *nav_value(int id) {
    return id == ID_MYSITES ? g_us.sites_value : id == ID_REPORT ? US_T_REPORT_VALUE : L"";
}

/* the fill of a neutral button: pressed, hovered or at rest (hover and
 * pressed switch at once, no animation, no scale - V3-SPEC 2.1) */
static COLORREF btn_fill(int pressed, int hot, COLORREF rest) {
    return pressed ? P->pressed : hot ? P->hover : rest;
}

static void draw_item(const DRAWITEMSTRUCT *d) {
    ctl_t *c = ctl((int)d->CtlID);
    RECT r = { 0, 0, d->rcItem.right - d->rcItem.left, d->rcItem.bottom - d->rcItem.top }, v;
    HDC mem;
    HBITMAP bmp, old;
    HBRUSH under;
    wchar_t label[200];
    int hot, pressed, focus, dis;
    COLORREF under_col = P->bg;
    double na = 1.0;                   /* the notice's buttons: how far in (notice_look) */

    if (!c) return;
    CNT(g_cnt_item);
    if (g_lr_on) {
        g_lr_ctl = c->id;
        g_lr_org.x = g_lr_org.y = 0;
        MapWindowPoints(d->hwndItem, g_wnd, &g_lr_org, 1);
    }
    dis = (d->itemState & ODS_DISABLED) != 0;
    if (c->id == ID_VER_CHECK && g_us.ver_busy) dis = 1;   /* busy: looks disabled, keeps the focus */
    if (c->id == ID_UN_OK) {
        if (!un_ok_armed()) dis = 1;                       /* not armed yet: looks disabled, stays a control */
        g_un_ok_painted = !dis;
    }
    if (c->id == ID_TEST && g_card.busy) dis = 1;           /* U3e: the same while a site test runs */
    hot = g_hot == c->id && !dis;
    pressed = ((d->itemState & ODS_SELECTED) != 0 || c->id == g_preview_press) && !dis;
    focus = ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) ||
            c->id == g_preview_focus;
    GetWindowTextW(d->hwndItem, label, 200);
    paint_label(c->id, label, 200);
    if (c->kind == K_NOTICE_ACT || c->kind == K_CLOSE) {
        double a;
        under_col = notice_fill_now();
        (void)notice_look(now_ms(), &a, &na);
    }
    if (c->kind == K_ROW_ACT && g_hout_valid && c->id - ID_DN_ACT0 < g_hout.nnotice)
        under_col = notice_tint(g_hout.notice[c->id - ID_DN_ACT0].tone);   /* on its row's tint, no motion */
    if (c->id == ID_SITE_CANCEL) under_col = card_fill_now();   /* on the card, coming in with it */

    mem = CreateCompatibleDC(d->hDC);
    bmp = CreateCompatibleBitmap(d->hDC, r.right, r.bottom);
    old = SelectObject(mem, bmp);
    under = CreateSolidBrush(under_col);
    FillRect(mem, &r, under);
    DeleteObject(under);
    SetBkMode(mem, TRANSPARENT);

    /* v = visible shape: small buttons and the icon buttons look smaller than
     * their hit area */
    v = r;
    if (c->kind == K_SMALL) InflateRect(&v, 0, -S(4));
    if (c->kind == K_ICON) InflateRect(&v, -S(4), -S(4));

    switch (c->kind) {
    case K_ICON: {
        int trash = c->id >= ID_MS_DEL0 && c->id <= ID_MS_DEL7;
        int gl = c->id == ID_BACK ? GL_CHEVRON_L : trash ? GL_TRASH : GL_GEAR;
        if (pressed || hot) fill_round(mem, v, TOK_RADIUS_CONTROL, btn_fill(pressed, hot, P->bg), -1, 0);
        /* IconButton (V3-SPEC 6.2): a 20 px icon (size.icon.md) in every icon
         * button - back, gear and Sitelerim's trash alike (U3f; was 16 for the trash) */
        glyph(mem, gl, r.right / 2.0f, r.bottom / 2.0f, SF((float)TOK_SIZE_ICON_MD), SF((float)TOK_SIZE_ICON_STROKE_REGULAR),
              dis ? P->disabled : on_fill(hot || pressed, trash ? P->text2 : P->text));
        if (focus) focus_ring_on(mem, r, TOK_RADIUS_CONTROL + 4, 0);
        break;
    }
    case K_PRIMARY: {
        /* high contrast: a ButtonFace button with a ButtonText border; disabled
         * it looks like a disabled secondary (Window fill, GrayText border and
         * text): GrayText on the Highlight fill is unreadable in some themes */
        COLORREF f = dis ? P->pressed : pressed ? P->accent_pressed : hot ? P->accent_hover : P->accent;
        if (g_hc && dis) {
            fill_round(mem, v, TOK_RADIUS_CONTROL, P->surface, (long)P->disabled, SF(1));
            text(mem, f_button, P->disabled, v, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            break;
        }
        fill_round(mem, v, TOK_RADIUS_CONTROL, f, g_hc ? (long)P->on_accent : -1, g_hc ? SF(1) : 0);
        text(mem, f_button, dis ? P->disabled : on_fill(hot || pressed, P->on_accent), v, label,
             DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        break;
    }
    case K_DANGER: {
        /* U3d: the destructive button (button.danger.*; high contrast: a
         * ButtonFace button with a ButtonText border, like the primary) */
        COLORREF f = dis ? (g_hc ? P->bg : P->pressed) : pressed ? P->danger_pressed : hot ? P->danger_hover : P->danger;
        /* high contrast, disabled: GrayText on the window colour with a GrayText border */
        fill_round(mem, v, TOK_RADIUS_CONTROL, f, g_hc ? (long)(dis ? P->disabled : P->on_danger) : -1, g_hc ? SF(1) : 0);
        text(mem, f_button, dis ? P->disabled : on_fill(hot || pressed, P->on_danger), v, label,
             DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        break;
    }
    case K_SECONDARY:
    case K_SMALL: {
        float rad = c->kind == K_SMALL ? 6.0f : (float)TOK_RADIUS_CONTROL;
        fill_round(mem, v, rad, btn_fill(pressed, hot, P->surface), (long)P->control, SF(1));
        text(mem, c->kind == K_SMALL ? f_caption : f_body,
             dis ? P->disabled : on_fill(hot || pressed, P->text),
             v, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (focus && c->kind == K_SMALL) focus_ring_on(mem, v, rad, hot);
        break;
    }
    case K_TEXT: {
        /* text buttons: "Duraklat" / "Devam et", "Yeniden tara" and "Günlüğü
         * aç" with a leading 16 px icon, "Ayrıntılar" without */
        int resume = c->id == ID_PAUSE && g_hout_valid && g_hout.footer == UH_FOOT_RESUME;
        int icon = c->id == ID_PAUSE ? (resume ? GL_PLAY_O : GL_PAUSE)
                 : c->id == ID_RESCAN ? GL_REFRESH : c->id == ID_DT_LOG ? GL_EXTERNAL : -1;
        COLORREF col = dis ? P->disabled : on_fill(hot || pressed, resume ? P->accent_text : P->text);
        RECT tr = r;
        if (pressed || hot) fill_round(mem, r, TOK_RADIUS_CONTROL, btn_fill(pressed, hot, P->bg), -1, 0);
        if (icon >= 0) {
            glyph(mem, icon, SF(16), r.bottom / 2.0f, SF(TOK_SIZE_ICON_SM), SF(1.5f), col);
            tr.left = S(32);
            text(mem, f_body, col, tr, label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        } else {
            text(mem, f_body, col, tr, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        break;
    }
    case K_MENU: {
        /* an accent text button with a chevron-down (Ayrıntılar' "Otomatik" /
         * "Elle"): the label from 8, the 16 px chevron 4 after it */
        COLORREF col = dis ? P->disabled : on_fill(hot || pressed, P->accent_text);
        RECT tr = r;
        if (pressed || hot) fill_round(mem, r, TOK_RADIUS_CONTROL, btn_fill(pressed, hot, P->bg), -1, 0);
        tr.left = S(8);
        tr.right = r.right - S(28);
        text(mem, f_body, col, tr, label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        glyph(mem, GL_CHEVRON_D, r.right - SF(16), r.bottom / 2.0f, SF(TOK_SIZE_ICON_SM), SF(1.5f), col);
        break;
    }
    case K_MORE: {
        RECT tr = r;
        SIZE sz;
        COLORREF col = on_fill(0, P->accent_text);
        text(mem, f_body, col, tr, label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(mem, f_body);
        GetTextExtentPoint32W(mem, label, (int)wcslen(label), &sz);
        if (hot || pressed) {
            RECT ul = { tr.left, (r.bottom + sz.cy) / 2, tr.left + sz.cx, (r.bottom + sz.cy) / 2 + S(1) };
            HBRUSH b = CreateSolidBrush(col);
            FillRect(mem, &ul, b);
            DeleteObject(b);
        }
        if (focus) focus_ring(mem, r, 6);
        break;
    }
    case K_NOTICE_ACT:
    case K_CLOSE: {
        /* on the notice's fill, coming and going with it (na) */
        COLORREF col = c->kind == K_CLOSE ? P->text2 : P->text;
        if (na > 0) {
            if (pressed || hot)
                fill_round(mem, r, TOK_RADIUS_CONTROL, lerp_c(under_col, btn_fill(pressed, hot, P->bg), na), -1, 0);
            col = lerp_c(under_col, on_fill(hot || pressed, col), na);
            if (c->kind == K_CLOSE)
                glyph(mem, GL_CROSS, r.right / 2.0f, r.bottom / 2.0f, SF(12), SF(1.5f), col);
            else
                text(mem, f_button, col, r, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (focus) focus_ring_on(mem, r, TOK_RADIUS_CONTROL, hot);
        }
        break;
    }
    case K_ROW_ACT: {
        /* a notice row's action on Ayrıntılar: like home's notice action */
        COLORREF col = dis ? P->disabled : on_fill(hot || pressed, P->text);
        RECT hv = r;
        if (g_hc) {
            /* high contrast: the row's outline (paint_dn_row) runs through
             * the button, which has the row's height - draw the row's shape
             * here too, at the same device pixels, so the outline is not cut;
             * the hover fill stays inside it */
            RECT cr = ctl_rect(c), row = rc(24, c->y, 352, c->h);
            OffsetRect(&row, -cr.left, -cr.top);
            fill_round(mem, row, TOK_RADIUS_CONTROL, under_col, (long)P->border, SF(1));
            InflateRect(&hv, 0, -S(2));
        }
        if (pressed || hot) fill_round(mem, hv, TOK_RADIUS_CONTROL, btn_fill(pressed, hot, P->bg), -1, 0);
        text(mem, f_button, col, r, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (focus) focus_ring_on(mem, r, TOK_RADIUS_CONTROL, hot);
        break;
    }
    case K_NAV: {
        /* a list row that opens a page (ListRow): label left, chevron right,
         * the hover fill over the whole row */
        COLORREF col = dis ? P->disabled : on_fill(hot || pressed, P->text);
        RECT tr = r;
        const wchar_t *val = nav_value(c->id);
        if (pressed || hot) fill_round(mem, r, TOK_RADIUS_CONTROL, btn_fill(pressed, hot, P->bg), -1, 0);
        tr.left = S(12);
        tr.right -= S(36);
        if (val[0]) {
            /* U3d: the value right-aligned before the chevron, in
             * text.secondary; the label gets what is left of it */
            RECT vr = tr;
            int vw = text_w(f_body, val);
            vr.left = vr.right - S(vw);
            text(mem, f_body, on_fill(hot || pressed, P->text2), vr, val, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            tr.right = vr.left - S(8);
        }
        text(mem, f_body, col, tr, label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        /* an external row (it leaves the app: Windows Güvenliği) has the
         * external glyph instead of the chevron */
        glyph(mem, c->id == ID_L_AV ? GL_EXTERNAL : GL_CHEVRON_R, r.right - SF(20), r.bottom / 2.0f,
              SF(TOK_SIZE_ICON_SM), SF(1.5f), on_fill(hot || pressed, P->text2));
        if (focus) focus_ring_on(mem, r, TOK_RADIUS_CONTROL, hot);
        break;
    }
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
        /* U3d, V3-SPEC 6.2: the label at (12, 8), the caption at (12, 30) on
         * one line (text.tertiary, ended with "…"), the switch 40 x 20 at
         * (324, 18) with a 14 px knob (off at x 3, on at x 23 of the track);
         * off: a border.control track and knob-off; on: an accent track and
         * the knob colour; not known yet: an empty track with a 14 x 2 dash in
         * text.secondary; disabled: border.subtle. The knob's position 0 (off)
         * .. 1 (on) is the motion slot (knob_set); the colours follow it. */
        int state = toggle_state(c->id);
        int ki = knob_index(c->id);
        double kp = ki >= 0 && g_knob_known[ki] ? motion_value(&g_knob[ki], now_ms())
                  : state == US_CHECKING ? 0.5 : state == US_ON;
        RECT tr = { S(US_SW_TEXT_X), S(US_SW_LABEL_Y), S(US_SW_X - 8), S(US_SW_LABEL_Y + 20) };
        RECT dr = { S(US_SW_TEXT_X), S(US_SW_CAP_Y), S(US_SW_TEXT_X + US_SW_CAP_W), S(US_SW_CAP_Y + 16) };
        RECT track = knob_track(r);
        float th = (float)(track.bottom - track.top), tw = (float)(track.right - track.left);
        float ks = SF(TOK_SIZE_SWITCH_KNOB), pad = (th - ks) / 2.0f;
        float kx, ky = (track.top + track.bottom) / 2.0f;
        COLORREF kc;
        GpGraphics *g;
        GpBrush *b;
        if (hot || pressed) fill_round(mem, r, TOK_RADIUS_CONTROL, btn_fill(pressed, hot, P->bg), -1, 0);
        text(mem, f_body, dis ? P->disabled : on_fill(hot || pressed, P->text), tr, toggle_title(c->id),
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        text(mem, f_caption, on_fill(hot || pressed, P->text3), dr, us_sw_caption(sw_index(c->id)),
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (kp < 0) kp = 0;
        if (kp > 1) kp = 1;
        if (state == US_CHECKING) {
            int mx = (track.left + track.right) / 2, my = (track.top + track.bottom) / 2;
            RECT dash = { mx - S(7), my - S(1), mx - S(7) + S(14), my - S(1) + (S(2) > 0 ? S(2) : 1) };
            fill_round(mem, track, TOK_SIZE_SWITCH_HEIGHT / 2.0f, P->bg, (long)(g_hc ? P->disabled : P->border), SF(1));
            fill_round(mem, dash, 1.0f, g_hc ? P->disabled : P->text2, -1, 0);
        } else {
            if (dis) {
                fill_round(mem, track, TOK_SIZE_SWITCH_HEIGHT / 2.0f, P->bg, (long)P->border, SF(1));
                kc = P->border;
            } else if (kp >= 1.0) {
                fill_round(mem, track, TOK_SIZE_SWITCH_HEIGHT / 2.0f, P->toggle_on, g_hc && (hot || pressed) ? (long)P->on_hover : -1,
                           g_hc && (hot || pressed) ? SF(1.5f) : 0);
                kc = P->knob_on;
            } else if (kp <= 0.0) {
                fill_round(mem, track, TOK_SIZE_SWITCH_HEIGHT / 2.0f, P->bg, (long)P->control, SF(1));
                kc = P->knob_off;
            } else {            /* moving */
                fill_round(mem, track, TOK_SIZE_SWITCH_HEIGHT / 2.0f, (COLORREF)motion_lerp_rgb(P->bg, P->toggle_on, kp),
                           (long)motion_lerp_rgb(P->control, P->toggle_on, kp), SF(1));
                kc = (COLORREF)motion_lerp_rgb(P->knob_off, P->knob_on, kp);
            }
            kx = track.left + pad + (float)kp * (tw - ks - 2 * pad);
            g = gp(mem);
            GdipCreateSolidFill(AR(kc, 255), &b);
            GdipFillEllipse(g, b, kx, ky - ks / 2.0f, ks, ks);
            GdipDeleteBrush(b);
            GdipDeleteGraphics(g);
        }
        if (focus) focus_ring_on(mem, r, TOK_RADIUS_CONTROL, hot || pressed);
        break;
    }
    }

    if (ctl_scrolls(c) && c->clip_known && !c->clip_full) {
        /* Ayrıntılar' content, partly or not in view: only its visible part
         * (the window region does this on screen; PrintWindow needs it here) */
        int sv = SaveDC(d->hDC);
        IntersectClipRect(d->hDC, d->rcItem.left + c->clip.left, d->rcItem.top + c->clip.top,
                          d->rcItem.left + c->clip.right, d->rcItem.top + c->clip.bottom);
        BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        RestoreDC(d->hDC, sv);
    } else {
        BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, r.right, r.bottom, mem, 0, 0, SRCCOPY);
    }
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

/* The tooltip (traypolicy.h tray_tooltip): home's headline (uihome.c, the
 * same words the window shows) and the network, or a timed pause's end. */
static void tray_tip(const ui_state_t *st, wchar_t *tip, int n) {
    uh_out_t uo;
    wchar_t at[16];
    home_map(st, &uo);
    pause_at_text(st->kind == ST_PAUSED ? st->pause_until : 0, at, 16);
    tray_tooltip(uo.head, st->kind != ST_OFFLINE && ud_network_known(st->network) ? st->network : L"", at, tip, n);
}

/* U3h: the tray icon's frame follows the notification area's DPI. The
 * icons were loaded once at SM_CXSMICON - the system DPI of the session,
 * which a per-monitor-aware process keeps after the user changes the scale
 * - so after a change the shell scaled the 16 px frame up (blurry). The
 * size is asked anew on every tray update (cheap: one FindWindow): the
 * taskbar's DPI (GetDpiForWindow works across processes), else the system
 * metric (Windows 7/8.1 and Windows 10 before 1607 have no per-window
 * DPI). --ui-preview: the simulated monitor's DPI (g_sim_dpi). */
static int g_tray_px;                /* the frame size g_tray_icons hold (0: none yet) */

static int tray_icon_px(void) {
    typedef UINT (WINAPI *dpi_fn)(HWND);
    typedef int (WINAPI *met_fn)(int, UINT);
    static dpi_fn dpi_of;
    static met_fn met_for;
    static int looked;
    UINT dpi = g_sim_dpi;
    if (!looked) {
        HMODULE u = GetModuleHandleW(L"user32.dll");
        dpi_of = u ? (dpi_fn)(void *)GetProcAddress(u, "GetDpiForWindow") : NULL;
        met_for = u ? (met_fn)(void *)GetProcAddress(u, "GetSystemMetricsForDpi") : NULL;
        looked = 1;
    }
    if (!dpi && dpi_of) {
        HWND bar = FindWindowW(L"Shell_TrayWnd", NULL);
        if (bar) dpi = dpi_of(bar);
    }
    if (dpi && met_for) {
        int px = met_for(SM_CXSMICON, dpi);
        if (px > 0) return px;
    }
    return GetSystemMetrics(SM_CXSMICON);
}

/* (Re)loads the six tray icons when the wanted frame size changed; 1 = they
 * were replaced and old[] holds the previous handles, which the caller
 * destroys once the shell has the new icon (Shell_NotifyIcon copies it).
 * Loaded without LR_SHARED, so they are ours to destroy; [5] may be [2]. */
static int tray_icons_fit(HICON old[6]) {
    HICON nw[6];
    int px = tray_icon_px();
    if (px == g_tray_px && g_tray_icons[0]) return 0;
    for (int i = 0; i < 6; i++)
        nw[i] = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(i == 0 ? 1 : 10 + i), IMAGE_ICON, px, px, 0);
    if (!nw[5]) nw[5] = nw[2];
    if (g_tray_icons[0] && (!nw[0] || !nw[1] || !nw[2] || !nw[3] || !nw[4])) {   /* keep the set that works */
        for (int i = 0; i < 6; i++)
            if (nw[i] && (i != 5 || nw[5] != nw[2])) DestroyIcon(nw[i]);
        g_tray_px = px;                /* not asked again until the size changes once more */
        return 0;
    }
    memcpy(old, g_tray_icons, sizeof(g_tray_icons));
    memcpy(g_tray_icons, nw, sizeof(g_tray_icons));
    g_tray_px = px;
    return 1;
}

static void tray_icons_free(HICON old[6]) {
    for (int i = 0; i < 6; i++)
        if (old[i] && (i != 5 || old[5] != old[2])) DestroyIcon(old[i]);
}

static void tray_send(void);

static void tray_update(void) {
    HICON old[6];
    int re = tray_icons_fit(old);
    tray_send();
    if (re) tray_icons_free(old);      /* the shell has the new frame (or none of ours) */
}

static void tray_send(void) {
    ui_state_t st;
    HICON icon;
    wchar_t tip[128];
    snapshot(&st);
    /* L2: nothing verifies the method - the warn icon, as home's glyph; the
     * tooltip's headline is home's ("Doğrulanamıyor") through tray_tip */
    icon = g_tray_icons[tray_icon_pick(tray_icon_index(st.kind), st.kind == ST_ACTIVE && st.reach_empty)];
    tray_tip(&st, tip, 128);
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

static void popup(HMENU m, int x, int y, UINT align) {
    SetForegroundWindow(g_wnd);
    TrackPopupMenu(m, align | TPM_TOPALIGN | TPM_RIGHTBUTTON, x, y, 0, g_wnd, NULL);
    PostMessageW(g_wnd, WM_NULL, 0, 0);
    DestroyMenu(m);
}

static void profile_menu(void) {
    HMENU m = CreatePopupMenu();
    RECT r = ctl_rect(ctl(ID_CHANGE));
    POINT p = { r.right, r.bottom + S(4) };
    AppendMenuW(m, MF_STRING | (g_auto ? MF_CHECKED : 0), IDM_AUTO, L"Otomatik (önerilen)");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    for (int i = 0; i < PRESET_COUNT; i++)
        AppendMenuW(m, MF_STRING | ((!g_auto && g_preset == i) ? MF_CHECKED : 0),
                    IDM_PRESET + i, PRESETS[i].name);
    ClientToScreen(g_wnd, &p);
    popup(m, p.x, p.y, TPM_RIGHTALIGN);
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
/* The items: traypolicy.h's model (tray_menu_items, unit tested) from home's
 * footer and a timed pause's end, as menu entries. */
static void tray_menu_fill(HMENU m) {
    ui_state_t st;
    uh_out_t uo;
    wchar_t at[16];
    tray_item_t it[TRAY_MENU_MAX];
    int n;
    snapshot(&st);
    home_map(&st, &uo);
    pause_at_text(st.kind == ST_PAUSED ? st.pause_until : 0, at, 16);
    n = tray_menu_items(uo.footer, at, it, TRAY_MENU_MAX);
    g_menu_resume = 0;
    for (int i = 0; i < n && i < TRAY_MENU_MAX; i++) {
        UINT fl = MF_STRING | ((it[i].flags & TRAY_F_GRAYED) ? MF_GRAYED : 0);
        UINT_PTR id = 0;
        switch (it[i].what) {
        case TRAY_IT_SEP:      AppendMenuW(m, MF_SEPARATOR, 0, NULL); continue;
        case TRAY_IT_OPEN:     id = IDM_SHOW; break;
        case TRAY_IT_PAUSE:    id = IDM_PAUSE; break;
        case TRAY_IT_RESUME:   id = IDM_PAUSE; g_menu_resume = 1; break;   /* the item does what it says */
        case TRAY_IT_PAUSE_1H: id = IDM_PAUSE_1H; break;
        case TRAY_IT_SITE:     id = IDM_SITECHECK; break;
        case TRAY_IT_EXIT:     id = IDM_EXIT; break;
        default:               id = 0; break;                                /* TRAY_IT_INFO: grayed text */
        }
        AppendMenuW(m, fl, id, it[i].label);
        /* bold default item (AppendMenu ignores MF_DEFAULT) */
        if ((it[i].flags & TRAY_F_DEFAULT) && id) SetMenuDefaultItem(m, (UINT)id, FALSE);
    }
}

static int rpt_front(void);           /* U3h: the "Tanı raporu" window, if open, to the front */

static void tray_menu_at(long x, long y) {
    HMENU m = CreatePopupMenu();
    tray_menu_fill(m);
    g_tray_menu_open = 1;
    g_menu_hook = SetWindowsHookExW(WH_MSGFILTER, menu_letter_filter, NULL, GetCurrentThreadId());
    if (g_ui_preview && g_pv_menu_nofilter && g_menu_hook) {   /* --sim-menu control run only */
        UnhookWindowsHookEx(g_menu_hook);
        g_menu_hook = (HHOOK)(INT_PTR)1;
    }
    if (g_menu_hook) {   /* without the filter the menu is not shown at all */
        UINT cmd;
        SetForegroundWindow(g_wnd);
        /* the chosen item is returned and sent below, as the menu would have
         * posted it: so a menu closed without a choice is known */
        cmd = (UINT)TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_RETURNCMD, (int)x, (int)y, 0, g_wnd,
                                   NULL);
        PostMessageW(g_wnd, WM_NULL, 0, 0);
        if (g_menu_hook != (HHOOK)(INT_PTR)1) UnhookWindowsHookEx(g_menu_hook);
        g_menu_hook = NULL;
        g_tray_menu_open = 0;
        if (!cmd && !g_ui_preview && !view_visible() && GetForegroundWindow() == g_wnd) {
            /* U3g (decision 16.27): closed without a choice (Esc) while the
             * window is in the tray or minimized - SetForegroundWindow above
             * made it the foreground one. The foreground goes back to
             * the taskbar the menu was opened from, as a click there leaves
             * it; if the shell refuses (or has no taskbar), the hidden window
             * stays in front, holding no control focus and taking no input
             * (focus_activate, nav_key, do_click) */
            HWND tb = FindWindowW(L"Shell_TrayWnd", NULL);
            if (tb) SetForegroundWindow(tb);
        }
        if (cmd) SendMessageW(g_wnd, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
        /* U3h: the menu made the (disabled) main window the foreground one:
         * an open report gets it back (a choice that showed it already did) */
        if (cmd != IDM_SHOW && cmd != IDM_SITECHECK) (void)rpt_front();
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
/* --ui-preview: the name the mock controller tests (pv_tick) */
static wchar_t g_pv_site[UI_HOST_CAP];

/* "Kontrol et" / Enter in the field (section 5): what was typed is checked
 * the way the controller checks it (us_check_input, then the controller's
 * own probe_normalize_host - IDN names included), so nothing the controller
 * would refuse is sent; a refusal shows on the field's error line and the
 * focus stays in the field. Nothing happens while a test runs. */
static void do_site_test(void) {
    wchar_t buf[US_INPUT_MAX + 2], host[UI_HOST_CAP], norm[DNSW_MAX_NAME + 2];
    ui_state_t st;
    unsigned t;
    int r;
    if (g_card.busy) return;
    if (!view_visible()) return;       /* U3g: Enter in the field of a hidden / minimized window */
    GetWindowTextW(g_edit, buf, US_INPUT_MAX + 2);
    r = us_check_input(buf, host, UI_HOST_CAP);
    if (r == US_IN_OK || r == US_IN_IDN) {
        /* the controller's conversion, into a buffer that holds any name:
         * its ASCII (punycode) form must fit the controller's host[128] */
        int ok = probe_normalize_host(host, norm, DNSW_MAX_NAME + 2);
        r = us_check_normalized(r, ok, ok ? (int)wcslen(norm) : -1, UI_HOST_CAP);
    }
    if (r != US_IN_OK && r != US_IN_IDN) {
        g_site_err = r;
        focus_want(g_edit);
        field_invalidate();
        update_controls();
        return;
    }
    g_site_err = US_IN_OK;
    snapshot(&st);
    if (g_ui_preview) {
        _snwprintf(g_pv_site, UI_HOST_CAP - 1, L"%ls", host);
        g_pv_site[UI_HOST_CAP - 1] = 0;
        t = pv_post(CMD_TESTSITE, 0);
    } else {
        t = post_site_test(host);
    }
    if (t) {                           /* the checking card at once, until the test begins */
        g_field_edited = 0;
        g_site_cancel.on = 0;
        g_site_seq0 = st.site_seq;
        _snwprintf(g_site_pend_host, UI_HOST_CAP - 1, L"%ls", host);
        g_site_pend_host[UI_HOST_CAP - 1] = 0;
        pend_start(&g_site_pend, 1, t);
    }
    field_invalidate();
    update_controls();
}

/* "İptal", Esc and back while a test runs (section 5): the test ends, the
 * controller restores what ran before it (site_test), nothing is recorded;
 * the card goes at once. */
static void site_cancel(void) {
    ui_state_t st;
    unsigned t;
    if (!g_card.busy) return;
    snapshot(&st);
    t = ui_post(CMD_SITE_CANCEL, 0);
    if (!t) return;                    /* dropped: nothing will happen, the card stays */
    g_cancel_seq = g_site_pend.on && st.site_seq == g_site_seq0 ? g_site_seq0 + 1 : st.site_seq;
    g_site_pend.on = 0;
    pend_start(&g_site_cancel, 1, t);
    /* "İptal" goes with the card: the focus it held moves to the field (the
     * next name is typed there), never to nothing */
    if (GetFocus() == ctl(ID_SITE_CANCEL)->hwnd) focus_want(g_edit);
    update_controls();
}

static LRESULT CALLBACK edit_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_GETDLGCODE && lp) {
        /* an auto-repeated Enter / Esc comes here (and is dropped) instead
         * of becoming the dialog manager's IDOK / IDCANCEL (B5: a held Esc
         * goes back one page, not page after page) */
        const MSG *m = (const MSG *)lp;
        if (m->message == WM_KEYDOWN && (m->wParam == VK_RETURN || m->wParam == VK_ESCAPE) &&
            (m->lParam & 0x40000000))
            return CallWindowProcW(g_edit_proc, h, msg, wp, lp) | DLGC_WANTMESSAGE;
    }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE && (lp & 0x40000000)) return 0;
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        if (!(lp & 0x40000000)) do_site_test();   /* not on auto-repeat */
        return 0;
    }
    if (msg == WM_CHAR && (wp == L'\r' || wp == L'\n')) return 0;
    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && nav_key(msg, wp, lp)) return 0;
    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) field_invalidate();   /* the frame shows the focus */
    if (msg == WM_SETFOCUS) focus_got(h);                               /* the user moved it? (U3f) */
    if (msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED) {
        /* a selection drag is over: a focus move it held back runs (U3f) */
        LRESULT r = CallWindowProcW(g_edit_proc, h, msg, wp, lp);
        focus_apply(0);
        return r;
    }
    if (msg == WM_MOUSEMOVE && !g_edit_hot) {   /* the frame's hover border */
        TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, h, 0 };
        g_edit_hot = 1;
        TrackMouseEvent(&t);
        field_invalidate();
    }
    if (msg == WM_MOUSELEAVE && g_edit_hot) {
        g_edit_hot = 0;
        field_invalidate();
    }
    if (msg == WM_PAINT || msg == WM_PRINTCLIENT) {
        /* the cue ("örnek: discord.com") in text.tertiary - EM_SETCUEBANNER
         * draws it in a system grey that ignores the theme - over the empty
         * field, at the edit's own text position, focused or not */
        LRESULT r = CallWindowProcW(g_edit_proc, h, msg, wp, lp);
        if (GetWindowTextLengthW(h) == 0) {
            HDC dc = msg == WM_PRINTCLIENT ? (HDC)wp : GetDC(h);
            RECT fr;
            if (dc) {
                int sv = SaveDC(dc);
                HideCaret(h);
                SendMessageW(h, EM_GETRECT, 0, (LPARAM)&fr);
                fr.right += S(4);
                SelectObject(dc, f_body);
                SetTextColor(dc, P->text3);
                SetBkMode(dc, TRANSPARENT);
                DrawTextW(dc, US_CUE, -1, &fr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                ShowCaret(h);
                RestoreDC(dc, sv);
                if (msg != WM_PRINTCLIENT) ReleaseDC(h, dc);
            }
        }
        return r;
    }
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

/* U3g (decision 16.27): what a press (mouse button-down, Space down) was on,
 * for the controls whose meaning the controller can change while the button
 * is held: home's action slots (a WM_STATUS can re-map "Devam et" to "Bir
 * site açılmıyor mu?") and Sitelerim's trash buttons (another removal's
 * answer can move a site into the row). The click at the release runs only
 * if the control still means what it meant at the press (home_action,
 * ms_remove), as the notice buttons check g_laid_action. A click without a
 * press of its own (Enter) is taken as it is at that moment. */
static int g_press_id;                       /* the control pressed; 0 none */
static int g_press_act;                      /* ID_ACTION / ID_ACTION2: g_hout.act[k] at the press */
static wchar_t g_press_host[UI_HOST_CAP];    /* ID_MS_DELk: the site its row was laid out for */
static int g_press_release;                  /* inside the release (its WM_CAPTURECHANGED is part of it) */
static unsigned g_press_stale;               /* --sim-keys: releases that ran nothing (changed meanwhile) */
static unsigned long long g_mpress_at;       /* B4: the last mouse press on a control (0 none) */
static POINT g_mpress_pt;                    /* B4: where (screen) */
static int g_mpress_last_ignored;            /* B4: that press was ignored (a triple click goes on) */
static unsigned g_mpress_ignored;            /* B4 (--sim-keys DBL): presses ignored after a page change */

static void press_note(int id) {
    g_press_id = id;
    g_press_act = UH_A_NONE;
    g_press_host[0] = 0;
    if (id == ID_ACTION || id == ID_ACTION2) {
        int k = id - ID_ACTION;
        g_press_act = g_hout_valid && k < g_hout.nact ? g_hout.act[k] : UH_A_NONE;
    } else if (id >= ID_MS_DEL0 && id <= ID_MS_DEL7) {
        _snwprintf(g_press_host, UI_HOST_CAP - 1, L"%ls", g_ms_laid[id - ID_MS_DEL0]);
        g_press_host[UI_HOST_CAP - 1] = 0;
    }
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
         * the invisible screen-reader texts, where the focus disappears.
         * They do nothing (below). */
    {
        LRESULT code = CallWindowProcW(g_btn_proc, h, msg, wp, lp) | DLGC_WANTARROWS;
        const MSG *m = (const MSG *)lp;
        /* an auto-repeated Enter (lParam bit 30: the key was already down)
         * comes here instead of the dialog manager's IDOK, and is dropped
         * below: a key held down in another program when our window
         * appeared must not activate a control; B5: an auto-repeated Esc
         * likewise, so a held Esc goes back one page only */
        if (m && m->message == WM_KEYDOWN && (m->wParam == VK_RETURN || m->wParam == VK_ESCAPE) &&
            (m->lParam & 0x40000000))
            code |= DLGC_WANTMESSAGE;
        return code;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        /* the focus this press gives (WM_SETFOCUS, sent from inside the
         * call) comes from the mouse: the button must not move away from
         * the pointer before the button-up */
        /* an owner-drawn button sends BN_DOUBLECLICKED (do_click) from
         * inside its WM_LBUTTONDBLCLK: that click is the mouse's (nav_cues) */
        LRESULT r;
        int mouse = msg == WM_LBUTTONDBLCLK && !g_in_bmclick;
        if (!g_in_bmclick) {
            /* B4: the second press of a double click whose first click
             * changed the page (it lands on the new page's control at that
             * spot, or on the same back button) is ignored - for every
             * control, as the Sitelerim trash buttons ignore a row that just
             * moved (us_click_armed). BM_CLICK's own presses are not the
             * mouse's and do not count. */
            POINT sp = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            unsigned long long now = GetTickCount64(), last = g_mpress_at;
            POINT lp0 = g_mpress_pt;
            ClientToScreen(h, &sp);
            int was_ignored = g_mpress_last_ignored;
            g_mpress_at = now;
            g_mpress_pt = sp;
            /* a triple click: each press within the time and rectangle of an
             * ignored one is ignored too (last_ignored) */
            g_mpress_last_ignored = uictl_press_ignored(now, last, was_ignored, g_page_at, GetDoubleClickTime(),
                                                        msg == WM_LBUTTONDBLCLK, sp.x - lp0.x, sp.y - lp0.y,
                                                        GetSystemMetrics(SM_CXDOUBLECLK),
                                                        GetSystemMetrics(SM_CYDOUBLECLK));
            if (g_mpress_last_ignored) {
                g_mpress_ignored++;
                return 0;              /* no capture, no pushed look: its button-up clicks nothing */
            }
        }
        press_note(id);                /* U3g: what the press is on */
        g_focus_by_mouse++;
        g_mouse_click += mouse;
        r = CallWindowProcW(g_btn_proc, h, msg, wp, lp);
        g_mouse_click -= mouse;
        g_focus_by_mouse--;
        return r;
    }
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED: {
        /* the press is over: a scroll during it that left this control not
         * fully in view (details_focus_fix kept it pending) hands on now */
        /* a button-up that is not part of a BM_CLICK is the mouse's: a page
         * it opens hides the focus cues (nav_cues) */
        LRESULT r;
        const ctl_t *c = ctl(id);
        int mouse = msg == WM_LBUTTONUP && !g_in_bmclick, up = msg == WM_LBUTTONUP;
        g_mouse_click += mouse;
        g_press_release += up;
        r = CallWindowProcW(g_btn_proc, h, msg, wp, lp);
        g_press_release -= up;
        g_mouse_click -= mouse;
        /* U3g: the press is over - released, or its capture lost without a
         * release (a capture change inside the release is part of it) */
        if (g_press_id == id && (up || !g_press_release)) g_press_id = 0;
        if (c && c->hwnd == h && ctl_scrolls(c) && GetFocus() == h) details_focus_fix(0);
        focus_apply(0);                /* a focus move the press held back (U3f) */
        return r;
    }
    case BM_CLICK: {
        /* Invoke (UI Automation) / BM_CLICK on a content control scrolled out
         * of view: into view first, then it runs. Its own button-down then
         * counts as the mouse, which is harmless: it is in view by then. If
         * no reveal is possible (another page, crossfade, not laid out),
         * do_click's guard refuses it. */
        ctl_t *c = ctl(id);
        LRESULT r;
        if (c && c->hwnd == h && g_page == PG_DETAILS && ctl_scrolls(c) && !g_xf.on &&
            c->clip_known && !c->clip_full)
            details_reveal(c);
        g_in_bmclick++;                /* its button-down / -up are not the mouse's (nav_cues) */
        r = CallWindowProcW(g_btn_proc, h, msg, wp, lp);
        g_in_bmclick--;
        focus_apply(0);
        return r;
    }
    case WM_KEYDOWN:
        /* auto-repeat of Enter / Space never activates a button (Space only
         * clicks on its key-up after a key-down the button saw) */
        if ((wp == VK_RETURN || wp == VK_SPACE || wp == VK_ESCAPE) && (lp & 0x40000000)) return 0;
        if (wp == VK_SPACE) press_note(id);   /* U3g: Space clicks on its key-up */
        if (nav_key(msg, wp, lp)) return 0;
        if (details_key(h, wp)) return 0;   /* Page Up / Down, Home, End in Ayrıntılar' content */
        if (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_UP || wp == VK_DOWN) return 0;
        break;
    case WM_KEYUP:
        if (wp == VK_SPACE) {          /* U3g: the Space press's release (its click) */
            LRESULT r;
            g_press_release++;
            r = CallWindowProcW(g_btn_proc, h, msg, wp, lp);
            g_press_release--;
            if (g_press_id == id) g_press_id = 0;
            return r;
        }
        break;
    case WM_SYSKEYDOWN:
        if (nav_key(msg, wp, lp)) return 0;
        break;
    case WM_SETFOCUS: {
        /* A content control that gets the focus by anything but the mouse
         * (Tab / Shift+Tab, a screen reader's SetFocus, BM_CLICK) scrolls
         * fully into view. Focus from a mouse press never scrolls (the
         * button would move away from the pointer before the button-up),
         * and neither does the focus WM_ACTIVATE gives back (details_focus_fix
         * hands that on if it is not fully in view) nor the focus
         * details_focus_fix hands on (g_focus_noscroll). details_focus_fix also
         * runs after every change of the offset or the content geometry and
         * hands on a focused control that is no longer fully in view -
         * except while it holds the mouse capture or is pushed, and never
         * on a refresh that moved nothing. */
        ctl_t *c = ctl(id);
        if (!g_focus_by_mouse && !g_focus_noscroll && c && c->hwnd == h && g_page == PG_DETAILS &&
            ctl_scrolls(c) && !g_xf.on)
            details_reveal(c);         /* fully into view; nothing when it already is */
        focus_got(h);                  /* the user moved it: a pending want is dropped (U3f) */
        ring_invalidate(h);
        break;
    }
    case WM_KILLFOCUS:
    case WM_UPDATEUISTATE:
        ring_invalidate(h);            /* the ring outside the button (paint_live) */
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

/* --sim-keys MOUSEX: a mouse press (down 1) and its release (down 0) on the
 * button hb, without the BUTTON's own SetCapture (U3g review: a preview never
 * captures the desktop's mouse). The press runs what btn_proc_inner's
 * WM_LBUTTONDOWN runs - press_note, the focus by the mouse, the pushed look -
 * and holds the simulated capture (g_pv_hold, read by focus_mouse_busy); the
 * release runs what its WM_LBUTTONUP runs: the pushed look off, the BN_CLICKED
 * the button sends for a release on it, inside the release (g_press_release,
 * a mouse click for the cues), then the press is over and a held-back focus
 * move runs. */
static void sim_mouse_press(HWND hb, int id, int down) {
    if (down) {
        press_note(id);
        g_focus_by_mouse++;
        SetFocus(hb);
        g_focus_by_mouse--;
        SendMessageW(hb, BM_SETSTATE, TRUE, 0);
        g_pv_hold = 1;
        return;
    }
    SendMessageW(hb, BM_SETSTATE, FALSE, 0);
    g_pv_hold = 0;
    g_mouse_click++;
    g_press_release++;
    SendMessageW(g_wnd, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), (LPARAM)hb);
    g_press_release--;
    g_mouse_click--;
    if (g_press_id == id) g_press_id = 0;
    focus_apply(0);
}

static void command(int id);
static RECT work_area_near(const RECT *r);
static UINT window_dpi(HWND h);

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
static const struct { int id; const wchar_t *cls, *txt; DWORD st; int x, y, w, h; } RPT_C[] = {
    { RPT_NOTE, L"STATIC", L"Bu metinde adres, site adı ya da kişisel bilgi yoktur. İsterseniz "
                           L"geliştiriciye gönderebilirsiniz.", SS_LEFT, 16, 12, RPT_W - 32, 36 },
    { RPT_EDIT, L"EDIT", L"", WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
      16, 52, RPT_W - 32, RPT_H - 52 - 60 },
    { RPT_DONE, L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, 16, RPT_H - 46, RPT_W - 32 - 266, 30 },
    { RPT_COPY, L"BUTTON", L"Panoya kopyala", WS_TABSTOP | BS_PUSHBUTTON, RPT_W - 16 - 104 - 146, RPT_H - 46,
      138, 30 },
    { IDCANCEL, L"BUTTON", L"Kapat", WS_TABSTOP | BS_PUSHBUTTON, RPT_W - 16 - 104, RPT_H - 46, 104, 30 },
};
#define RPT_STYLE (WS_POPUP | WS_CAPTION | WS_SYSMENU)
#define RPT_EXSTYLE (WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT)

/* U3h: the window's own scale. It opens at the main window's (S()) and
 * follows its own WM_DPICHANGED (another monitor, the scale changed in
 * Settings): fonts and child positions are made again for the new DPI, as
 * the main window does for its own. */
static float g_rpt_scale = 1.0f, g_rpt_scale0 = 1.0f;
static UINT g_rpt_dpi0 = 96;
static int RS(int v) { return (int)(v * g_rpt_scale + 0.5f); }
static unsigned g_rpt_fronted;       /* --sim-report: times a show request brought the report forward */

/* new fonts at g_rpt_scale, given to the children (if any), old ones freed */
static void rpt_fonts(HWND h) {
    HFONT of = g_rpt_font, om = g_rpt_mono;
    g_rpt_font = CreateFontW(-RS(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_rpt_mono = CreateFontW(-RS(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    for (size_t i = 0; h && i < sizeof(RPT_C) / sizeof(RPT_C[0]); i++) {
        HWND c = GetDlgItem(h, RPT_C[i].id);
        if (c) SendMessageW(c, WM_SETFONT, (WPARAM)(RPT_C[i].id == RPT_EDIT && g_rpt_mono ? g_rpt_mono : g_rpt_font), TRUE);
    }
    if (of) DeleteObject(of);
    if (om) DeleteObject(om);
}

/* the window's outer size for a client area of RPT_W x RPT_H at g_rpt_scale
 * on a monitor of this DPI */
static void rpt_outer(UINT dpi, int *w, int *hh) {
    typedef BOOL (WINAPI *adj_fn)(LPRECT, DWORD, BOOL, DWORD, UINT);
    RECT r = { 0, 0, RS(RPT_W), RS(RPT_H) };
    adj_fn adj = (adj_fn)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi");
    if (!adj || !adj(&r, RPT_STYLE, FALSE, RPT_EXSTYLE, dpi)) AdjustWindowRectEx(&r, RPT_STYLE, FALSE, RPT_EXSTYLE);
    *w = r.right - r.left;
    *hh = r.bottom - r.top;
}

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
    case WM_DPICHANGED: {              /* U3h: its own monitor's DPI changed (moved, or the scale in Settings) */
        const RECT *r = (const RECT *)lp;
        int w, hh;
        if (g_force_scale > 0 || !HIWORD(wp)) return 0;   /* preview pins the scale */
        g_rpt_scale = g_rpt_scale0 * HIWORD(wp) / (float)g_rpt_dpi0;
        rpt_outer(HIWORD(wp), &w, &hh);
        SetWindowPos(h, NULL, r->left, r->top, w, hh, SWP_NOZORDER | SWP_NOACTIVATE);
        for (size_t i = 0; i < sizeof(RPT_C) / sizeof(RPT_C[0]); i++) {
            HWND c = GetDlgItem(h, RPT_C[i].id);
            if (c) MoveWindow(c, RS(RPT_C[i].x), RS(RPT_C[i].y), RS(RPT_C[i].w), RS(RPT_C[i].h), FALSE);
        }
        rpt_fonts(h);
        RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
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
    static ATOM atom;
    RECT o, wa;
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
    g_rpt_scale = g_rpt_scale0 = g_scale;   /* the main window's scale, at its DPI (U3h) */
    g_rpt_dpi0 = g_wnd ? window_dpi(g_wnd) : 96;
    if (!g_rpt_dpi0) g_rpt_dpi0 = 96;
    rpt_fonts(NULL);                    /* no children yet: they get them below */
    rpt_outer(g_rpt_dpi0, &w, &hh);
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
    h = CreateWindowExW(RPT_EXSTYLE | (g_preview_shot ? WS_EX_TOOLWINDOW : 0), (LPCWSTR)(ULONG_PTR)atom,
                        L"Tanı raporu", RPT_STYLE, x, y, w, hh, g_wnd, NULL, g_inst, NULL);
    if (!h) return NULL;
    for (size_t i = 0; i < sizeof(RPT_C) / sizeof(RPT_C[0]); i++) {
        HWND c = CreateWindowExW(RPT_C[i].id == RPT_EDIT ? WS_EX_CLIENTEDGE : 0, RPT_C[i].cls, RPT_C[i].txt,
                                 WS_CHILD | WS_VISIBLE | RPT_C[i].st, RS(RPT_C[i].x), RS(RPT_C[i].y), RS(RPT_C[i].w),
                                 RS(RPT_C[i].h), h, (HMENU)(INT_PTR)RPT_C[i].id, g_inst, NULL);
        if (!c) { DestroyWindow(h); return NULL; }
        SendMessageW(c, WM_SETFONT, (WPARAM)(RPT_C[i].id == RPT_EDIT && g_rpt_mono ? g_rpt_mono : g_rpt_font), 0);
        if (RPT_C[i].id == RPT_EDIT) g_rpt_edit = c;
    }
    g_rpt_edit_proc = (WNDPROC)SetWindowLongPtrW(g_rpt_edit, GWLP_WNDPROC, (LONG_PTR)rpt_edit_proc);
    SetWindowTextW(g_rpt_edit, text);
    g_rpt_wnd = h;
    return h;
}

/* U3h: the report is modal, but its loop dispatches everything, WM_TRAY and
 * the second start's message included. A request that would show or act on
 * the main window (tray click, the tray menu's "Aç" or "Bir siteyi kontrol
 * et…", a second start) brings the report to the front instead: its owner
 * is disabled and would take no keyboard, and no page opens behind it.
 * 1 = the report is open. */
static int rpt_front(void) {
    if (!g_rpt_wnd) return 0;
    g_rpt_fronted++;
    /* hidden for an update hand-over that was rolled back: its loop still
     * runs and the main window is still disabled, so it must come back */
    if (!IsWindowVisible(g_rpt_wnd)) ShowWindow(g_rpt_wnd, SW_SHOW);
    SetForegroundWindow(g_rpt_wnd);
    return 1;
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

/* B2: a report that arrives (WM_REPORT) while the main window is disabled
 * by something else than the report - a confirmation box (MessageBoxW(g_wnd,
 * ...)) whose modal loop dispatched it - waits until that box is closed:
 * opened in the box's loop, the report would enable the main window under
 * the still open box when it closes. Checked every TIMER_RPT_HELD_MS while
 * held; a newer report replaces a held one. */
#define TIMER_RPT_HELD 9
#define TIMER_RPT_HELD_MS 250
static wchar_t *g_rpt_held;
static int g_sr_feed;                /* --sim-report: WM_REPORT in the preview brings the sample report */

/* takes t (HeapAlloc'd; freed here on every path) */
static void report_arrived(wchar_t *t) {
    HWND r;
    if (!t) return;
    if (g_wnd && !g_rpt_wnd && !IsWindowEnabled(g_wnd)) {
        if (g_rpt_held) HeapFree(GetProcessHeap(), 0, g_rpt_held);
        g_rpt_held = t;
        SetTimer(g_wnd, TIMER_RPT_HELD, TIMER_RPT_HELD_MS, NULL);
        return;
    }
    /* U3g review: a report that arrives after the window was hidden or
     * minimized is dropped - no report window without a shown owner;
     * "Rapor" can be clicked again */
    r = view_visible() ? rpt_open(t) : NULL;   /* the box keeps its own copy */
    HeapFree(GetProcessHeap(), 0, t);
    if (r) rpt_run(r);
}

static void report_held_tick(void) {
    wchar_t *t;
    if (g_wnd && !g_rpt_wnd && !IsWindowEnabled(g_wnd) && g_rpt_held) return;   /* the box is still open */
    KillTimer(g_wnd, TIMER_RPT_HELD);
    t = g_rpt_held;
    g_rpt_held = NULL;
    if (g_rpt_wnd) {                   /* a newer report is already open: the held text is older */
        if (t) HeapFree(GetProcessHeap(), 0, t);
        return;
    }
    report_arrived(t);
}

static void preview_report(void);   /* --ui-preview: the sample report */
static wchar_t *preview_report_text(void);

static int g_pv_paygate;             /* --sim-paygate: the preview asks before payment protection goes off */

/* "Windows ile başlasın mı?" was answered (Evet) or closed: not offered
 * again this session, and the controller writes AutostartOffered=1 to the
 * ini so it is not offered again at all (decision 16.8) */
static void firstrun_answered(void) {
    g_fr_dismissed = 1;
    ui_post(CMD_AUTOSTART_OFFERED, 0);
}

/* home's action slot: what button k (0, 1) does */
static void home_action(int k, const ui_state_t *st) {
    int a = g_hout_valid && k < g_hout.nact ? g_hout.act[k] : UH_A_NONE;
    if (g_press_id == ID_ACTION + k && g_press_act != a) {
        /* U3g: the slot was re-mapped while the button was held (a status
         * update): what the user pressed is gone - show what is true now,
         * run nothing */
        g_press_stale++;
        update_controls();
        return;
    }
    switch (a) {
    case UH_A_SITECHECK: nav_open(PG_SITE); return;
    }
    if (g_ui_preview) {
        wchar_t n[200];
        GetWindowTextW(ctl(ID_ACTION + k)->hwnd, n, 200);
        preview_action(n);
        return;
    }
    switch (a) {
    case UH_A_RETRY:       ui_post(CMD_RESCAN, 0); break;
    case UH_A_RESUME:      post_pause_or_resume(1); break;
    case UH_A_CAPTIVE:     app_open_url(L"http://www.msftconnecttest.com/redirect"); break;   /* the network's sign-in page */
    case UH_A_CLOCK:       app_open_url(L"ms-settings:dateandtime"); break;
    case UH_A_AV_HELP:     command(IDM_AVHELP); break;
    case UH_A_NETGATE:
        /* the user's choice for this network, remembered: say what it means */
        /* the verdict cannot tell the network (school, work) from a filtering
         * program on this PC: the text says both, and what running means */
        if (MessageBoxW(g_wnd, L"Bu ağ (okul, iş yeri) ya da bilgisayardaki bir güvenlik/filtre programı "
                               L"bağlantıları denetliyor olabilir.\n\nYine de çalıştırırsanız TurkishDPI bu ağda "
                               L"çalışır; denetleyen okul ya da iş yeri ağıysa bu, ağın kurallarına aykırı "
                               L"olabilir.\n\nÇalıştırılsın mı? Bu seçim bu ağ için hatırlanır.",
                        L"TurkishDPI", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
            ui_post(CMD_NETGATE_RUN, 0);
        break;
    case UH_A_DRIVER_HELP: {
        wchar_t b[700];
        _snwprintf(b, 699, L"%ls%ls\n\nTurkishDPI'ı indirme sayfasından yeniden indirip zip dosyasının tamamını "
                           L"bir klasöre çıkarın. İndirme sayfası açılsın mı?",
                   st->detail[0] ? st->detail : L"TurkishDPI'ın ağ sürücüsü eksik ya da bozuk.", stop(st->detail));
        b[699] = 0;
        if (MessageBoxW(g_wnd, b, L"TurkishDPI", MB_YESNO | MB_ICONINFORMATION) == IDYES)
            command(IDM_DOWNLOAD_PAGE);
        break;
    }
    case UH_A_CONFLICT: {
        /* "Soruyu göster": the controller's question box to the front - the
         * window handle app.c recorded when it created the box (a CBT hook on
         * its thread), never a window found by its title */
        HWND box = app_conflict_box();
        if (box) SetForegroundWindow(box);
        break;
    }
    }
}

/* The notice with id in the current list (NULL: gone since it was laid out) */
static const uh_notice_t *notice_by_id(int id) {
    if (!g_hout_valid || id < 0) return NULL;
    for (int i = 0; i < g_hout.nnotice && i < UH_MAX_NOTICES; i++)
        if ((int)g_hout.notice[i].id == id) return &g_hout.notice[i];
    return NULL;
}

/* A notice button's action (slot NS_*): home's top notice and every row of
 * Ayrıntılar' list run the same command, for the notice the button was laid
 * out for (g_laid_notice) */
static void notice_action(int slot) {
    const uh_notice_t *n = NULL;
    ui_state_t st;
    uh_out_t now;
    if (slot < 0 || slot >= NS_COUNT || g_laid_notice[slot] < 0) return;
    /* The notice is still there now, with the action its button was laid out
     * for (an update notice changes its action - install, retry - in place;
     * the controller may have moved on since the last layout): the notices
     * are mapped again from a fresh snapshot (g_lock only while copying). */
    snapshot(&st);
    home_map(&st, &now);
    for (int i = 0; i < now.nnotice && i < UH_MAX_NOTICES; i++)
        if ((int)now.notice[i].id == g_laid_notice[slot]) { n = &now.notice[i]; break; }
    if (!n || !n->action_label || n->action != g_laid_action[slot]) {
        update_controls();             /* stale button: show what is true now, run nothing */
        return;
    }
    switch (n->action) {
    case UH_NA_AUTOSTART: {
        /* "Windows ile başlasın mı?" - Evet: the same as the switch, then the
         * offer is answered */
        int was = autostart_real();
        unsigned t;
        firstrun_answered();
        if (g_pend_start.on || was != 0) { update_controls(); return; }
        t = ui_post(CMD_AUTOSTART, 1);
        if (t) pend_start(&g_pend_start, 1, t);
        update_controls();
        return;
    }
    case UH_NA_UPD_INSTALL:
    case UH_NA_UPD_RETRY: {
        unsigned t;
        if (st.update_state == UPD_UI_BUSY) return;   /* st: the snapshot taken above */
        t = n->action == UH_NA_UPD_RETRY ? ui_post(CMD_UPDATE_CHECK, UPD_CHECK_RETRY) : ui_post(CMD_UPDATE, UPD_CMD_USER);
        if (t) { pend_start(&g_pend_update, st.update_state, t); update_controls(); }
        return;
    }
    case UH_NA_PAYMENT:
        if (g_ui_preview) { g_payment_shown = 1; update_controls(); return; }
        if (!g_payment_shown) { set_payment_protect(1); update_controls(); }
        return;
    case UH_NA_PROXY:
        command(IDM_PROXY);
        return;
    }
}

/* U3f: a page a control opens shows the focus cues (the focus ring) when the
 * control was run from the keyboard (Enter, Space, BM_CLICK - a screen
 * reader's Invoke) and hides them when it was a mouse click (nav_cues) */
static void do_click_run(int id);
static void do_click(int id) {
    int was = g_cue_req;
    g_cue_req = g_mouse_click ? CUE_HIDE : CUE_SHOW;
    do_click_run(id);
    g_cue_req = was;
}

static void do_click_run(int id) {
    {
        /* A control of Ayrıntılar' scrolling content runs only while some of
         * it is in view. Normally that already holds: its window region stops
         * the mouse, focus from the keyboard or a screen reader and BM_CLICK
         * (UI Automation's Invoke) scroll it into view first (btn_proc_inner).
         * This is the last line, for when no reveal was possible (the page
         * is not shown, the crossfade runs, the control is not laid out).
         * Shortcuts (F5) are not the control and are not stopped. */
        const ctl_t *k = uictl_known(id) ? ctl(id) : NULL;
        const char *why = NULL;
        /* U3g (decision 16.27): nothing runs while the window is hidden to
         * the tray or minimized - whatever reached the control (a key while
         * the hidden window kept the foreground after its tray menu, BM_CLICK
         * / UI Automation's Invoke, a queued WM_UI_CLICK). No click is meant
         * to work hidden: the tray menu's items are commands (command()), a
         * second start shows the window (ui_show); shortcuts are refused
         * before they get here (nav_key). */
        if (!view_visible()) why = "window not shown";
        /* B3: a confirmation box (or the report) is open and disabled the
         * window: a click queued before it opened (a WM_UI_CLICK, a
         * BM_CLICK) that its modal loop dispatches runs nothing */
        else if (g_wnd && !IsWindowEnabled(g_wnd)) why = "a confirmation is open";
        else if (!g_click_shortcut) {
            if (k && ctl_scrolls(k) && (g_page != PG_DETAILS || !k->clip_known || IsRectEmpty(&k->clip)))
                why = "out of view";
            /* U3d review: every control - a control of another page, a hidden
             * or a disabled one runs nothing, whatever reached it (BM_CLICK,
             * UI Automation's Invoke, a queued WM_UI_CLICK, Enter). Shortcuts
             * (F5) are not the control and are not stopped. */
            else if (!k || !uictl_on_page(k->page, g_page) || !ctl_up(k->hwnd))
                why = "not on this page, hidden or disabled";
            else if (id == ID_UN_OK && !un_ok_armed())
                why = "not armed yet";
        }
        if (why) {
            g_clicks_blocked++;
            g_click_last = id;
            g_click_why = why;
            /* a BM_CLICK on a hidden button also gave it the focus: never
             * leave the focus where nothing can be seen */
            if (!view_visible()) {
                HWND f = GetFocus();   /* U3g: a hidden window holds no control focus */
                if (f && g_wnd && GetParent(f) == g_wnd) SetFocus(NULL);
            } else if (k && GetFocus() == k->hwnd && !ctl_up(k->hwnd)) {
                focus_want(page_safe(g_page));
            }
            return;
        }
        g_clicks_run++;
        g_click_last = id;
    }
    note_end();                        /* the first click ends the one-time note's hold */
    /* navigation and menus are UI only; everything else is an action */
    switch (id) {
    case ID_BACK:    nav_back(); return;
    case ID_GEAR:    nav_open(PG_SETTINGS); return;
    case ID_DETAILS:
    case ID_MORE:    nav_open(PG_DETAILS); return;
    case ID_CHANGE:  profile_menu(); return;
    case ID_N_CLOSE: {
        const uh_notice_t *n = notice_by_id(g_laid_notice[NS_HOME_CLOSE]);
        if (n && n->id == UH_N_FIRSTRUN) firstrun_answered();
        if (n && n->id == UH_N_UPDATED) g_updated_dismissed = 1;
        update_controls();
        return;
    }
    case ID_ACTION:
    case ID_ACTION2: {
        ui_state_t st;
        snapshot(&st);
        home_action(id - ID_ACTION, &st);
        return;
    }
    case ID_N_ACT:   notice_action(NS_HOME_ACT); return;
    case ID_DN_ACT0: case ID_DN_ACT1: case ID_DN_ACT2:
    case ID_DN_ACT3: case ID_DN_ACT4: case ID_DN_ACT5:
        notice_action(NS_DN_ACT0 + id - ID_DN_ACT0);
        return;
    case ID_SITE_ROW: nav_open(PG_SITE); return;
    /* the site check posts through ui_post (the preview's mock controller
     * answers): the same in the real app and in the preview */
    case ID_TEST:        do_site_test(); return;
    case ID_SITE_CANCEL: site_cancel(); return;
    /* U3d: Ayarlar' nav rows, Sitelerim's "Site ekle…", the confirmation's
     * "Vazgeç" */
    case ID_MYSITES:   nav_open(PG_MYSITES); return;
    case ID_UNINSTALL: nav_open(PG_UNINSTALL); return;
    case ID_MS_ADD:    nav_open(PG_SITE); return;
    case ID_UN_CANCEL: nav_back(); return;
    }
    /* The clicks that are answered later behave the same in the real app
     * and in the preview (whose mock controller answers): the result is shown
     * at once, with the accessible name, and repeat clicks wait. */
    switch (id) {
    case ID_MS_DEL0: case ID_MS_DEL1: case ID_MS_DEL2: case ID_MS_DEL3:
    case ID_MS_DEL4: case ID_MS_DEL5: case ID_MS_DEL6: case ID_MS_DEL7:
        ms_remove(id - ID_MS_DEL0);
        return;
    case ID_VER_CHECK: {
        /* the version row's button: as home's update notice ("Güncelle",
         * "Şimdi kur", "Yeniden dene"), or "Denetle" (ask GitHub now; the
         * tray's "Güncellemeleri denetle") */
        ui_state_t st;
        unsigned t;
        snapshot(&st);
        settings_map(&st);             /* what is true now */
        if (g_us.ver_act != g_ver_laid_act || g_us.ver_act == US_VA_NONE) {
            /* busy, or the state moved on since the button was laid out
             * ("Denetle" pressed just as an offer arrived must not install):
             * show what is true now, run nothing */
            g_ver_stale++;
            update_controls();
            return;
        }
        if (g_us.ver_act == US_VA_CHECK) {
            t = ui_post(CMD_UPDATE_CHECK, UPD_CHECK_USER);   /* the tray's "Güncellemeleri denetle" */
            if (t) pend_start(&g_pend_check, 0, t);
        } else {
            t = g_us.ver_act == US_VA_RETRY ? ui_post(CMD_UPDATE_CHECK, UPD_CHECK_RETRY) : ui_post(CMD_UPDATE, UPD_CMD_USER);
            if (t) pend_start(&g_pend_update, st.update_state, t);
        }
        update_controls();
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
            int to = !g_payment_shown;  /* B3: what the box asks about, decided before it */
            if (g_pv_paygate && !to &&
                MessageBoxW(g_wnd, L"Önizleme: \"Banka sitelerine dokunma\" kapatılsın mı?", L"TurkishDPI",
                            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
                update_controls();
                return;
            }
            g_payment_shown = to;
        }
        else if (id == ID_EXIT) { PostMessageW(g_wnd, WM_CLOSE, 0, 0); return; }
        else if (id == ID_REPORT) { preview_report(); return; }
        else { wchar_t n[200]; GetWindowTextW(ctl(id)->hwnd, n, 200); preview_action(n); return; }
        update_controls();
        return;
    }
    switch (id) {
    case ID_PAUSE:
        post_pause_or_resume(g_hout_valid && g_hout.footer == UH_FOOT_RESUME);
        break;
    case ID_RESCAN:    ui_post(CMD_RESCAN, 0); break;
    case ID_T_PAY:     command(IDM_PAYMENT); break;
    case ID_DT_LOG:    command(IDM_LOG); break;   /* Ayrıntılar' footer */
    case ID_L_AV:      command(IDM_AVHELP); break;
    case ID_REPORT:    ui_post(CMD_REPORT, 0); break;   /* the controller builds it and answers with WM_REPORT */
    case ID_UN_OK:     command(IDM_UNINSTALL); break;   /* the page itself was the one confirmation */
    case ID_EXIT:      command(IDM_EXIT); break;
    }
}

/* U3d: Sitelerim's trash button k: removes the site the row was laid out
 * for (see the Sitelerim block near the top) */
static void ms_remove(int k) {
    ui_state_t st;
    const wchar_t *host;
    unsigned t;
    int slot = -1;
    if (k < 0 || k >= US_MS_MAX || k >= g_ms_n) return;
    host = g_ms_laid[k];
    if (!host[0]) return;
    if (g_press_id == ID_MS_DEL0 + k && _wcsicmp(g_press_host, host)) {
        /* U3g: another site moved into the row while the button was held
         * (a removal's answer): only the site pressed would be removed, and
         * it is no longer this row's - nothing is removed */
        g_press_stale++;
        g_ms_ignored++;
        update_controls();
        return;
    }
    if (!us_click_armed(GetTickCount64(), g_ms_laid_at[k], GetDoubleClickTime())) {
        g_ms_ignored++;                /* the row moved under the pointer a moment ago */
        return;
    }
    snapshot(&st);
    ms_pend_expire(&st);
    if (!ms_has(&st, host) || ms_removing(&st, host)) return;
    for (int j = 0; j < US_MS_MAX && slot < 0; j++)
        if (!g_ms_pend[j].p.on) slot = j;
    if (slot < 0) return;              /* cannot happen: one slot per row */
    if (g_ui_preview) {
        int q = g_pv_rm_next++ & 15;
        _snwprintf(g_pv_rm[q], UI_HOST_CAP - 1, L"%ls", host);
        g_pv_rm[q][UI_HOST_CAP - 1] = 0;
        t = pv_post(CMD_SITE_REMOVE, q);
    } else {
        t = post_site_remove(host);
    }
    if (!t) return;                    /* dropped: nothing will happen, nothing is shown */
    _snwprintf(g_ms_pend[slot].host, UI_HOST_CAP - 1, L"%ls", host);
    g_ms_pend[slot].host[UI_HOST_CAP - 1] = 0;
    pend_start(&g_ms_pend[slot].p, 0, t);
    update_controls();
}

static void command(int id) {
    /* U3h: the modal report is open (its loop runs the tray menu's choice):
     * "Aç" and "Bir siteyi kontrol et…" bring it forward and open nothing
     * behind it; an exit closes it first, then goes on. In the preview too,
     * so --sim-report sees the same. */
    if (g_rpt_wnd && !g_pv_menu_record) {
        if (id == IDM_SHOW || id == IDM_SITECHECK) {
            ui_show_as(1);
            return;
        }
        if (id == IDM_EXIT) rpt_close(g_rpt_wnd);
    }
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
    case IDM_PAYMENT: {
        /* B3: the setting the user confirms is the one decided before the
         * box, not the opposite of whatever is shown after it */
        int to = !g_payment_shown;
        if (!to &&
            MessageBoxW(g_wnd, L"\"Banka sitelerine dokunma\" kapatılırsa banka ve ödeme sitelerinin "
                               L"trafiği de değiştirilir. Bu, 3D Secure ve ödeme hatalarına yol açabilir.\n\n"
                               L"Yine de kapatılsın mı?", L"TurkishDPI",
                        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            break;
        set_payment_protect(to);   /* shown at once; no pending item, no ticket needed */
        update_controls();
        break;
    }
    case IDM_LOG:       app_open_file(g_log); break;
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
        /* U3d (decision 16.24): only from the confirmation page's "Kaldır";
         * that page said what goes and is the one confirmation - no second box */
        app_uninstall();
        break;
    case IDM_SHOW:      ui_show(); break;
    case IDM_PAUSE:     post_pause_or_resume(g_menu_resume); break;
    case IDM_PAUSE_1H:  ui_post(CMD_PAUSE_FOR, 60); break;   /* tray "1 saat duraklat" */
    case IDM_SITECHECK: if (ui_show_as(2)) nav_push(PG_SITE); break; /* tray "Bir siteyi kontrol et…" */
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
    xf_end();            /* the crossfade's pictures have the old scale */
    g_scale = sc;
    g_shown_valid = 0;   /* the controls are re-laid out below: apply the view again */
    if (!g_realized) return;   /* H5: ui_realize makes the fonts, logo and layout at this scale */
    fonts_create();
    load_logo();
    if (g_tip) SendMessageW(g_tip, TTM_SETMAXTIPWIDTH, 0, S(320));
    layout();
    update_controls();   /* text widths at the new scale: Ayrıntılar' one/two-line rows, the method control */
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
    xf_end();                            /* the crossfade's pictures have the old colours */
    if (g_sunken_brush) DeleteObject(g_sunken_brush);
    g_sunken_brush = g_realized ? CreateSolidBrush(P->sunken) : NULL;   /* H5: else made by ui_realize */
    menu_theme();
    cache_drop();
    if (g_wnd && g_realized) {           /* H5: else the caption and view are set by ui_realize */
        caption_theme(g_wnd);
        g_shown_valid = 0;
        apply_view(1);
        RedrawWindow(g_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
    if (g_rpt_wnd) RedrawWindow(g_rpt_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

/*
 * Button styles. Push buttons are BS_OWNERDRAW. The switches are BS_3STATE,
 * painted through NM_CUSTOMDRAW (the same draw_item): a real check box keeps
 * its check state (BM_SETCHECK), so UI Automation sees a CheckBox with the
 * Toggle pattern (On / Off / Indeterminate), MSAA sees "checked", and the
 * control itself raises the state-change event a screen reader announces. It
 * does not change its state by itself (not AUTO): apply_view sets it from
 * what is shown, a click only posts.
 */
static DWORD ctl_style(const ctl_t *c) {
    if (c->kind == K_TOGGLE) return BS_3STATE;
    return BS_OWNERDRAW;
}

/* --ui-preview: what a scenario typed into the site field and the error line
 * it shows (preview_fill; applied when the field exists and after --from) */
static wchar_t g_pv_field[US_INPUT_MAX + 1];
static int g_pv_err;

static void pv_site_field(void) {
    if (!g_ui_preview || !g_edit) return;
    SetWindowTextW(g_edit, g_pv_field);   /* its EN_CHANGE clears the error line ... */
    g_site_err = g_pv_err;                /* ... which the scenario sets */
    g_field_edited = 0;                   /* the scenario's text is what was checked */
}

static void create_controls(HWND h) {
    const UINT zf = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    /* tab order = creation (z-) order = uictl.h's list: home's action slot,
     * notice, "n bildirim daha", pause, Ayrıntılar, gear (V3-SPEC section 7) */
    for (int i = 0; i < NCTL; i++) {
        RECT r = ctl_rect(&g_ctl[i]);
        g_ctl[i].hwnd = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | ctl_style(&g_ctl[i]),
                                        r.left, r.top, r.right - r.left, r.bottom - r.top,
                                        h, (HMENU)(INT_PTR)g_ctl[i].id, g_inst, NULL);
        g_btn_proc = (WNDPROC)SetWindowLongPtrW(g_ctl[i].hwnd, GWLP_WNDPROC, (LONG_PTR)btn_proc);
    }
    g_edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | ES_AUTOHSCROLL,
                             0, 0, 10, 10, h, (HMENU)100, g_inst, NULL);
    SendMessageW(g_edit, WM_SETFONT, (WPARAM)f_body, FALSE);
    /* no EM_SETCUEBANNER: edit_proc draws the cue in the theme's colour; a
     * pasted address with a long path still fits (us_check_input cuts it) */
    SendMessageW(g_edit, EM_SETLIMITTEXT, US_INPUT_MAX, 0);
    g_edit_proc = (WNDPROC)SetWindowLongPtrW(g_edit, GWLP_WNDPROC, (LONG_PTR)edit_proc);

    /* screen-reader text, inserted into the reading (z-) order after the
     * control that precedes it on screen; the label right before the edit
     * also becomes the edit's accessible name */
    for (int i = 0; i < A_COUNT; i++) {
        g_a11y[i] = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS | SS_LEFT | SS_NOPREFIX,
                                    0, 0, 10, 10, h, NULL, g_inst, NULL);
        SetWindowRgn(g_a11y[i], CreateRectRgn(0, 0, 0, 0), FALSE);
        g_static_proc = (WNDPROC)SetWindowLongPtrW(g_a11y[i], GWLP_WNDPROC, (LONG_PTR)a11y_proc);
    }
    SetWindowPos(g_a11y[A_TITLE], ctl(ID_BACK)->hwnd, 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_HOME], g_a11y[A_TITLE], 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_NOTICE], ctl(ID_ACTION2)->hwnd, 0, 0, 0, 0, zf);
    /* Ayrıntılar: each notice row's text, then its button; then the rows */
    SetWindowPos(g_a11y[A_DN0], ctl(ID_GEAR)->hwnd, 0, 0, 0, 0, zf);
    for (int k = 1; k < UH_MAX_NOTICES; k++)
        SetWindowPos(g_a11y[A_DN0 + k], ctl(ID_DN_ACT0 + k - 1)->hwnd, 0, 0, 0, 0, zf);
    /* then the rows: "Ağ", "Yöntem" (its control follows), "Hız", "DNS",
     * "Öğrenilen", the heading ("Yeniden tara" follows), every site */
    SetWindowPos(g_a11y[A_D_NET], ctl(ID_DN_ACT5)->hwnd, 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_D_METHOD], g_a11y[A_D_NET], 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_D_SPEED], ctl(ID_CHANGE)->hwnd, 0, 0, 0, 0, zf);
    for (int i = A_D_DNS; i <= A_D_HEAD; i++) SetWindowPos(g_a11y[i], g_a11y[i - 1], 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_D_SITE0], ctl(ID_RESCAN)->hwnd, 0, 0, 0, 0, zf);
    for (int i = A_D_SITE1; i <= A_D_SITE7; i++) SetWindowPos(g_a11y[i], g_a11y[i - 1], 0, 0, 0, 0, zf);
    /* U3d: Ayarlar - each switch's caption after it, the version row's text
     * before "Denetle"; Sitelerim - the intro, then each row's text before its
     * trash button; the confirmation's text before "Vazgeç" */
    SetWindowPos(g_a11y[A_S_CAP0], ctl(ID_T_PAY)->hwnd, 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_S_CAP1], ctl(ID_T_START)->hwnd, 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_S_CAP2], ctl(ID_T_UPD)->hwnd, 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_SETTINGS], ctl(ID_L_AV)->hwnd, 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_MS_INTRO], ctl(ID_EXIT)->hwnd, 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_MS0], g_a11y[A_MS_INTRO], 0, 0, 0, 0, zf);
    for (int k = 1; k < US_MS_MAX; k++)
        SetWindowPos(g_a11y[A_MS0 + k], ctl(ID_MS_DEL0 + k - 1)->hwnd, 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_UN_TEXT], ctl(ID_MS_ADD)->hwnd, 0, 0, 0, 0, zf);
    /* Site kontrolü (U3e): prompt, the field's name, the field, its error
     * line, "Kontrol et", the card, "İptal", the next hint (back follows:
     * nav_zorder); after the last U3d control */
    SetWindowPos(g_a11y[A_SITE_PROMPT], ctl(ID_UN_OK)->hwnd, 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_SITE_LABEL], g_a11y[A_SITE_PROMPT], 0, 0, 0, 0, zf);
    SetWindowPos(g_edit, g_a11y[A_SITE_LABEL], 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_SITE_ERR], g_edit, 0, 0, 0, 0, zf);
    SetWindowPos(ctl(ID_TEST)->hwnd, g_a11y[A_SITE_ERR], 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_SITE_RESULT], ctl(ID_TEST)->hwnd, 0, 0, 0, 0, zf);
    SetWindowPos(ctl(ID_SITE_CANCEL)->hwnd, g_a11y[A_SITE_RESULT], 0, 0, 0, 0, zf);
    SetWindowPos(g_a11y[A_SITE_NEXT], ctl(ID_SITE_CANCEL)->hwnd, 0, 0, 0, 0, zf);
    nav_zorder();
    pv_site_field();                   /* --ui-preview: the scenario's typed text and error */

    /* Ayrıntılar' two tooltips (tips_place / tip_set); system colours, also
     * in high contrast */
    g_tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, h, NULL, g_inst, NULL);
    if (g_tip) {
        for (UINT id = TIP_METHOD; id <= TIP_DNS; id++) {
            TTTOOLINFOW ti;
            ZeroMemory(&ti, sizeof(ti));
            ti.cbSize = sizeof(ti);
            ti.uFlags = TTF_SUBCLASS;
            ti.hwnd = h;
            ti.uId = id;
            ti.hinst = g_inst;
            ti.lpszText = g_tip_text[id - 1];
            SendMessageW(g_tip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
        }
        SendMessageW(g_tip, TTM_SETMAXTIPWIDTH, 0, S(320));
    }
}

/* WM_ACTIVATE's work (see there), shared with --sim-keys' DEACT / ACT so the
 * sims run the same code: deactivated, the focused control is remembered;
 * activated, it gets the focus back (or the page's safe control), then a
 * wanted move runs (U3f) and Ayrıntılar' hand-on. */
static void focus_activate(HWND h, int active) {
    if (active) theme_changed();
    if (!active) {
        HWND f = GetFocus();
        if (IsWindowVisible(h) && !IsIconic(h)) {
            if (f && GetParent(f) == h) g_last_focus = f;
        } else {
            g_last_focus = NULL;
        }
    } else if (!g_preview_shot && g_realized && (!IsWindowVisible(h) || IsIconic(h))) {
        /* U3g (decision 16.27): activated while hidden to the tray (the tray
         * menu makes the hidden window the foreground one, and it stays so
         * after Esc) or minimized: it holds no control focus, so the dialog
         * manager has nothing to move or press; the restore (WM_SIZE) or
         * ui_show gives the focus when the window can be seen */
        HWND f = GetFocus();
        if (f && (f == h || GetParent(f) == h)) SetFocus(NULL);
        g_last_focus = NULL;
    } else if (!g_preview_shot && g_realized) {   /* H5: no controls to focus yet */
        HWND f = g_last_focus && IsWindowVisible(g_last_focus) && IsWindowEnabled(g_last_focus)
                     ? g_last_focus : page_safe(g_page);
        /* U3g (N2): back from hidden or minimized it starts on the safe
         * control; a want left from before (a page's first control, say
         * "Duraklat") must not move it on - only the safe control's own want
         * (ui_show's) stays */
        if (g_was_away) {
            g_was_away = 0;
            if (g_want && g_want != page_safe(g_page)) focus_drop();
        }
        g_focus_noscroll++;           /* a restored focus never scrolls the content */
        g_focus_self++;               /* ... and is not the user's move */
        SetFocus(f);
        g_focus_self--;
        g_focus_noscroll--;
        focus_apply(1);              /* U3f: a move wanted while the window was not active */
        details_focus_fix(1);        /* ... and does not stay on a control not fully in view */
        focus_apply(1);
    }
}

/* H5: everything the page needs (GDI+ is started by the caller), once: from
 * WM_CREATE when the window is shown at start, else from ui_realize. The
 * state recorded meanwhile (scale, palette, page) is applied as it is now. */
static void content_create(HWND h) {
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES };   /* + tooltips */
    WNDCLASSEXW wc;
    if (g_realized) return;
    InitCommonControlsEx(&icc);
    /* the page crossfade's overlay (page_switch); without it pages switch at once */
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = xf_proc;
    wc.hInstance = g_inst;
    wc.lpszClassName = L"TurkishDPI_xf";
    RegisterClassExW(&wc);
    g_sunken_brush = CreateSolidBrush(P->sunken);
    fonts_create();
    load_logo();
    create_controls(h);
    g_realized = 1;
    layout();
    update_controls();
    if (g_page_deferred) {             /* a page asked for meanwhile: switched to as it would have been */
        g_page_deferred = 0;
        /* shown from now on: what counts from a page's first show ("Kaldır"
         * armed one double-click time later, un_ok_armed) counts from here,
         * not from the hidden switch, however long the build-up took */
        g_page_at = GetTickCount64();
        page_switch(g_page, NULL, 0);
    }
}

/* --ui-preview --lazy --realize-delay N: ui_realize takes N ms longer (a slow
 * first show, for the smoke job); 0 everywhere else */
static DWORD g_pv_realize_delay;

/* The content on first show; 0 = it cannot be built (gdiplus.dll missing or
 * broken), the app keeps running in the tray. say: an explicit request to
 * show the window (tray click, "Aç", "Bir siteyi kontrol et…", a second
 * start) - each one says so in a box, one box at a time (a click while it is
 * open does not open another); anything else is silent. */
#define UI_FAIL_GDIPLUS_WHY L"çizim kitaplığı (gdiplus.dll) yüklenemedi.\n\n" \
                            L"Windows'u güncelleyip bilgisayarı yeniden başlatın, sonra tekrar deneyin."
/* the first show of a quiet start: the app itself keeps running */
#define UI_FAIL_GDIPLUS L"TurkishDPI penceresi açılamadı: " UI_FAIL_GDIPLUS_WHY
/* a start that shows its window (ui_init): the app exits */
#define UI_FAIL_GDIPLUS_START L"TurkishDPI açılamadı: " UI_FAIL_GDIPLUS_WHY
static int ui_realize(int say) {
    static int box_open, building;
    if (g_realized) return 1;
    if (!g_wnd || building) return 0;  /* (building: never re-entered from what it creates) */
    if (!gdip_start()) {
        if (say && !box_open && !g_ui_preview && !g_unattended) {
            box_open = 1;
            MessageBoxW(NULL, UI_FAIL_GDIPLUS L"\n\nKoruma arka planda çalışmaya devam ediyor.", L"TurkishDPI",
                        MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
            box_open = 0;
        }
        return 0;
    }
    building = 1;
    if (g_pv_realize_delay) Sleep(g_pv_realize_delay);
    content_create(g_wnd);
    caption_theme(g_wnd);
    building = 0;
    return 1;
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
        if (!g_lazy) content_create(h);   /* H5: a quiet start builds it on the first show (ui_realize) */
        return 0;
    case WM_DPICHANGED: {
        RECT *r = (RECT *)lp;
        tray_update();                     /* U3h: the scale changed: the tray's frame may have too */
        if (g_force_scale > 0) return 0;   /* preview pins the scale */
        xf_end();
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
        focus_apply(0);                   /* U3f: a focus move the drag held back */
        return 0;
    case WM_DISPLAYCHANGE:
        tray_update();                    /* U3h: the tray's frame, also while the window is hidden */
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
        if (!wp) { motion_stop_all(); note_pause(); g_was_away = 1; }   /* hidden: every animation at its end, no timer */
        /* H5: shown by any other way than ui_show (which builds first): built
         * now, before the first paint; if it cannot be, hidden again at once */
        else if (!g_realized) {
            if (!ui_realize(0)) ShowWindowAsync(h, SW_HIDE);
            else {
                apply_view(1);         /* texts in the first frame, as ui_show does */
                /* the window is not visible yet inside WM_SHOWWINDOW: what
                 * runs only on a visible view (the busy spinner, the note's
                 * hold) runs once it is (WM_STATUS, as after ui_show) */
                PostMessageW(h, WM_STATUS, 0, 0);
            }
        }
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
    case WM_PRINTCLIENT: {             /* PrintWindow (preview screenshots, the page crossfade) */
        RECT cr;
        GetClientRect(h, &cr);
        page_blit((HDC)wp, &cr);
        return 0;
    }
    case WM_UPDATEUISTATE:             /* focus cues shown or hidden: the outside ring */
        ring_invalidate(GetFocus());
        break;
    case WM_GETDLGCODE:                /* the window itself has the focus (B5) */
        if (lp && ((const MSG *)lp)->message == WM_KEYDOWN && ((const MSG *)lp)->wParam == VK_ESCAPE &&
            (((const MSG *)lp)->lParam & 0x40000000))
            return DLGC_WANTMESSAGE;   /* a repeated Esc: no IDCANCEL (below: DefWindowProc ignores it) */
        break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:                /* no control has the focus */
        if (nav_key(msg, wp, lp)) return 0;
        break;
    case WM_LBUTTONDOWN: {
        RECT fr = rc(24, 92, 352, TOK_SIZE_FIELD_HEIGHT);
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        note_end();                    /* the first click ends the one-time note's hold */
        if (g_page == PG_SITE && g_edit && PtInRect(&fr, pt)) SetFocus(g_edit);   /* the field's frame is the field */
        return 0;
    }
    case WM_MOUSEWHEEL:                /* from a control too (its default procedure passes it up) */
        if (g_page == PG_DETAILS) {
            details_wheel(GET_WHEEL_DELTA_WPARAM(wp));
            return 0;
        }
        break;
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
         * page's safe control) on activation so the keyboard always has a
         * target. A control that was disabled or hidden meanwhile cannot
         * take the focus: the safe control gets it instead. Only a visible
         * window that is merely re-activated (Alt+Tab, a click) gets its
         * last focus back: a window that was hidden or minimized, or is
         * shown by ui_show (tray, second start - which a forged WM_TRAY can
         * cause), starts on page_safe(): home's "Ayrıntılar", a pushed
         * page's back button, the site field - whose activation is harmless,
         * never on "Çıkış", "Duraklat" or a switch (traypolicy.h). */
        /* the app mode's WM_SETTINGCHANGE comes from a medium-integrity
         * process and UIPI may drop it: check on activation too (returns at
         * once, no repaint, when nothing changed) */
        /* --sim-keys: only the activation the sim driver simulates counts
         * (it calls focus_activate itself); the real one (another preview
         * window, the terminal) has no say there */
        if (g_pv_sim) return 0;
        focus_activate(h, LOWORD(wp) != WA_INACTIVE);
        return 0;
    }
    case WM_SETFOCUS:                  /* the window itself got the focus: a wanted move runs (U3f) */
        if (g_want && !g_preview_shot) focus_apply(0);   /* the window is active (simulated in a sim) */
        return 0;
    case WM_CAPTURECHANGED:            /* U3f: the window's own capture (move / size loop, a menu) */
    case WM_EXITMENULOOP:              /* ended: a focus move it held back runs */
        focus_apply(0);
        break;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp, P->text);
        SetBkColor((HDC)wp, P->sunken);
        return (LRESULT)g_sunken_brush;
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if ((id == IDCANCEL || id == IDOK) && !view_visible()) return 0;   /* U3g: keys of a hidden window */
        if (id == IDCANCEL) {              /* Esc (IsDialogMessage) */
            /* back on a pushed page; nothing on home (V3-SPEC section 7: the
             * caption's close button takes the window to the tray). An open
             * menu or message box takes Esc itself before it gets here. On
             * Site kontrolü a running search is cancelled first; the next
             * Esc goes back. */
            if (g_page == PG_SITE && g_card.busy) site_cancel();
            else if (g_page != PG_HOME) {
                int was = g_cue_req;
                g_cue_req = CUE_SHOW;      /* a key: the page below shows the focus cues (U3f) */
                nav_back();
                g_cue_req = was;
            }
        } else if (id == 100 && code == EN_CHANGE && (HWND)lp == g_edit && g_edit) {
            /* the site field changed: its error line goes; the cue may
             * have to be drawn or wiped over the whole field */
            ui_state_t st;
            snapshot(&st);
            g_field_edited = 1;
            if (g_site_err != US_IN_OK || g_card.field_error) {
                g_site_err = US_IN_OK;
                if (g_card.field_error) g_inv_hidden = st.site_seq + 1;
                field_invalidate();
                update_controls();
            }
            InvalidateRect(g_edit, NULL, TRUE);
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
    case WM_SIZE: {          /* minimize/restore: start or stop the spinner, catch up */
        int restored = g_was_min && wp != SIZE_MINIMIZED;
        spinner_update();
        if (wp == SIZE_MINIMIZED) {
            g_was_min = 1;
            g_was_away = 1;      /* U3g: back on the safe control (focus_activate) */
            g_last_focus = NULL;
            motion_stop_all();   /* every animation at its end, no timer */
            note_pause();        /* the one-time note's hold waits for the window */
            cache_free();        /* nothing to show: the static layer costs nothing while minimised */
            return 0;
        }
        xf_end();                /* the crossfade's pictures have the old size */
        cache_drop();            /* a new size (or back from minimised) */
        if (g_was_min && !g_moving) {
            /* the DPI or the work area may have changed while minimized (refit
             * returns at once for an iconic window): refit if they differ from
             * what the scale was fitted for */
            g_was_min = 0;
            refit_window(0, 0, 0);
        }
        if (restored) {
            un_rearm();         /* U3g: "Kaldır" armed again a double-click time after the restore */
            /* U3g: the activation of a minimized window gave no control the
             * focus (focus_activate): it is given now, if the window is the
             * active one (else its activation does it) */
            if (focus_window_active()) focus_activate(h, 1);
        }
        update_controls();
        note_hold();             /* restored: the one-time note's hold starts again */
        return 0;
    }
    case WM_TIMER:
        if (wp == TIMER_TRAY) { tray_add(); tray_update(); return 0; }
        if (wp == TIMER_PV) { pv_tick(); return 0; }
        if (wp == TIMER_PEND) {
            view_t v;
            view_make(&v);   /* lets answered or expired clicks drop out */
            update_controls();
            if (!g_pend_update.on && !g_pend_start.on && !g_pend_upd.on && !g_pend_check.on && !ms_any_pending() &&
                !g_site_pend.on && !g_site_cancel.on)
                KillTimer(h, TIMER_PEND);
            return 0;
        }
        if (wp == TIMER_UNARM) { un_ok_timer(); return 0; }
        if (wp == TIMER_RPT_HELD) { report_held_tick(); return 0; }
        if (wp == TIMER_MOTION) motion_tick();
        if (wp == TIMER_STILL) {           /* the indeterminate wait has lasted still-trying */
            KillTimer(h, TIMER_STILL);
            if (g_wait_since && GetTickCount64() - g_wait_since >= TOK_MOTION_DURATION_STILL_TRYING - 50) {
                g_still_trying = 1;
                update_controls();
            }
        }
        if (wp == TIMER_NOTE) {            /* the one-time note was held long enough: it fades */
            if (!view_visible()) {         /* not on screen (hidden meanwhile): held again when shown */
                g_note_timer = 1;
                note_pause();
            } else if (g_page != PG_HOME) { /* U3g: on another page: the hold waits for home */
                note_hold();
            } else {
                g_note_timer = 1;
                note_end();
            }
        }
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
        case TRAY_TOGGLE: ui_tray_toggle(in.event); break;   /* a double click only shows (U3g) */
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
    case WM_STATUS: {
        ui_state_t st;
        CNT(g_cnt_status);
        snapshot(&st);
        home_track(&st);     /* visible or not: the first scan, the wait's clock */
        tray_update();
        update_controls();   /* nothing if hidden, minimized or unchanged */
        spinner_update();
        note_hold();         /* shown again with the view unchanged: the note's hold starts */
        return 0;
    }
    case WM_UPDATE_DONE:   /* posted by our own controller thread only */
        if (!g_ui_preview) app_update_done((int)wp, (int)lp);
        return 0;
    case WM_REPORT: {      /* posted by our own controller thread only; no pointer in it */
        /* the text is ours once taken (app_report_take hands it over):
         * report_arrived frees it on every path (--sim-report: the sample) */
        report_arrived(g_ui_preview ? (g_sr_feed ? preview_report_text() : NULL) : app_report_take());
        return 0;
    }
    case WM_DESTROY:
        /* the children still exist here: their annotations are removed and
         * the annotation service released (the app itself ends without
         * destroying the window; the preview destroys it). A crossfade still
         * running ends first, so its overlay's annotation is cleared while
         * the service is still there (U3g review) */
        xf_free();
        acc_props_release();
        break;
    case WM_CLOSE:
        if (g_ui_preview) { DestroyWindow(h); PostQuitMessage(0); return 0; }
        ui_hide();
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

/* H5: a quiet start (--tray, --selftest): the window's content waits for its
 * first show. Before ui_init. */
void ui_set_lazy(int on) {
    g_lazy = on;
}

int ui_init(HINSTANCE inst) {
    WNDCLASSEXW wc;

    g_inst = inst;
    if (!g_lazy && !gdip_start())      /* lazy: ui_realize starts it (and says so if it cannot) */
        return ui_fail(UI_FAIL_GDIPLUS_START);
    palette_refresh();
    menu_theme();
    reduced_refresh();
    {
        HICON none[6];
        (void)tray_icons_fit(none);    /* the first set: nothing to free (U3h) */
    }

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    /* its own handle (shared, never destroyed): the tray's set is replaced
     * when the notification area's DPI changes (U3h) */
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    /* the preview must not be found by the real app's FindWindowW() */
    wc.lpszClassName = g_ui_preview ? L"TurkishDPI_preview" : L"TurkishDPI_main";
    if (!RegisterClassExW(&wc)) return ui_fail(UI_FAIL_WINDOW);
    /* (the crossfade's overlay class: content_create) */

    g_wnd = CreateWindowExW((g_preview_shot ? WS_EX_TOOLWINDOW : 0) | WS_EX_CONTROLPARENT,
                            wc.lpszClassName,
                            g_ui_preview ? L"TurkishDPI (önizleme)" : L"TurkishDPI",
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, NULL, NULL, inst, NULL);
    if (!g_wnd) return ui_fail(UI_FAIL_WINDOW);
    if (g_realized) caption_theme(g_wnd);   /* H5: lazy - by ui_realize */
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
 * before, it starts on page_safe() (see WM_ACTIVATE): ui_show can be
 * caused by a forged WM_TRAY. */
void ui_show(void) {
    ui_show_as(1);
}

/* say: an explicit request (ui_realize); 1 shown, 0 the window cannot be */
static int ui_show_as(int say) {
    if (!ui_realize(say)) return 0;      /* H5: built on the first show */
    theme_changed();                    /* a theme broadcast UIPI dropped (nothing if unchanged) */
    apply_view(1);                       /* texts first: no empty buttons in the first frame */
    g_last_focus = NULL;
    if (!IsIconic(g_wnd)) refit_window(0, 0, 0);
    ShowWindow(g_wnd, SW_SHOW);
    if (IsIconic(g_wnd)) {
        ShowWindow(g_wnd, SW_RESTORE);
        refit_window(0, 0, 0);
    }
    spinner_update();                    /* the ring turns from the first frame on */
    un_rearm();                          /* U3g: "Kaldır" armed only a double-click time after this show */
    if (rpt_front()) {                   /* U3h: the modal report is open: it is the one in front */
        PostMessageW(g_wnd, WM_STATUS, 0, 0);
        return 1;
    }
    SetForegroundWindow(g_wnd);
    focus_want(page_safe(g_page));       /* already active: no WM_ACTIVATE; else on the activation */
    PostMessageW(g_wnd, WM_STATUS, 0, 0);
    if (!g_ui_preview && say != 2) app_attention();  /* 3.1.0 A4: may pull the next round forward; 2: site check */
    return 1;
}

/* U3g: when the last show the tray caused ended (tray_toggle_action) */
static unsigned g_tray_show_at;
static int g_tray_show_valid;

/* a click (ev: TRAY_EV_LBUTTONUP / _LBUTTONDBLCLK) on the tray icon:
 * traypolicy.h's tray_toggle_action decides */
static void ui_tray_toggle(unsigned ev) {
    /* U3h: never hidden under an open report (its loop takes the click): shown, which fronts the report */
    int front = !g_rpt_wnd && IsWindowVisible(g_wnd) && !IsIconic(g_wnd) && GetForegroundWindow() == g_wnd;
    switch (tray_toggle_action(ev, front, GetTickCount(), g_tray_show_valid, g_tray_show_at, GetDoubleClickTime())) {
    case TRAY_ACT_HIDE:
        PostMessageW(g_wnd, WM_CLOSE, 0, 0);
        break;
    case TRAY_ACT_SHOW:
        if (ui_show_as(1)) {
            g_tray_show_at = GetTickCount();   /* after the (maybe slow first) show */
            g_tray_show_valid = 1;
        }
        break;
    }
}

void ui_toggle(void) {
    ui_tray_toggle(TRAY_EV_LBUTTONUP);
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
    if (show) ui_show_as(0);  /* the user had the window open for the click */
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
 *     --page home|details|settings|site|mysites|uninstall  (status = home)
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
 *     --sim-focus out.txt  focus restore with the notice's action gone while inactive
 *     --hc black|white|system  force the high-contrast palette (fixed tables or
 *                          GetSysColor); the user's theme is not touched
 *     --sim-hc prefix      capture normal, then high contrast switched on live,
 *                          then off again: prefix-0/-1/-2.bmp (with --hc colours)
 *     --sim-keys K,K out.txt  key presses through IsDialogMessage (TAB STAB SPACE
 *                          ENTER ESC LEFT RIGHT UP DOWN BACK CTRLK CTRLCOMMA F5
 *                          PGUP PGDN HOME END, WHEELUP WHEELDN: a wheel notch,
 *                          WHEELHR: a quarter notch down (high-resolution
 *                          wheel), P0-P5 page jumps, T=text: the site field's
 *                          text, WAIT: one second of the mock controller,
 *                          ENDB / ENDC: the mock's running site test ends
 *                          blocked / certificate refused, HIDE / HIDEF / MIN
 *                          and SHOW / RESTORE: hidden to the tray / minimized
 *                          while still active, shown / restored again,
 *                          DBL<id> / TRIPLE<id>: a mouse double / triple click
 *                          on control id (each later press goes to whatever
 *                          control is then at that point, as Windows delivers it),
 *                          DPI<percent> (100-300): the monitor's scale changes,
 *                          WM_DPICHANGED through the real handler; logs the
 *                          scale, client size and tray icon frame),
 *                          focus log (on Ayrıntılar with its scroll offset, on
 *                          Site kontrolü with the card, buttons, field and
 *                          accessible descriptions)
 *     --sim-pend out.txt   the pending feedback against the mock controller:
 *                          never answered, answered, failed, two clicks, repeat,
 *                          dropped, merged rescan
 *     --sim-motion out.txt the motion clock: switch knob, hidden mid-slide, reduced
 *                          motion, spinner repaints per second, spin-max, minimise,
 *                          every home transition and the page crossfade
 *     --sim-paygate out.txt  the payment switch clicked (mouse, BM_CLICK) with a modal
 *                          confirmation box open: region, hit test, repaint;
 *                          two queued clicks answered Evet: one box (B3)
 *     --sim-menu out.txt   the tray menu opened from the preview, keys typed into
 *                          it (letters must do nothing; arrows + Enter work)
 *     --sim-tray out.txt   the tray menu's items (label, id, default / grayed)
 *                          and the tooltip for the scenario's state
 *     --sim-report out.txt the "Tanı raporu" window's modal loop: its own DPI
 *                          changes, then tray click / show / tray menu / a
 *                          second report / exit while it is open (no --scale);
 *                          then a report arriving while a confirmation box is
 *                          open (held until the box is closed, B2)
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
 *     --lazy               build the window as a --tray start does (no content),
 *                          feed the mock state while it has none (first state,
 *                          the scenario, the theme, the page), then build it as
 *                          the first show does (preview_lazy); a --shot must be
 *                          byte-identical to the one without --lazy; with
 *                          --sim-tray the menu and tooltip are read before the
 *                          content exists (exit 5 if that built it)
 *     --realize-delay MS   with --lazy: the build-up takes MS (1..10000) ms
 *                          longer, as on a slow first show; the shot must not
 *                          change (what counts from a page's first show counts
 *                          from the end of the build-up)
 *     --tree out.txt      with --shot: the children in reading order (class,
 *                          id, text, visible, enabled, rectangle, region, focus)
 *     --realize-report     print what exists and what it costs (modules, GDI /
 *                          USER objects, private bytes, working set, time) after
 *                          ui_init ("tray" and "fed" with --lazy) and once the
 *                          content is built ("realized"), then exit 0 (stdout)
 *     --scroll N|end       Ayrıntılar: scroll its content to N px (clamped) or to
 *                          the end once the page is shown (shots, layout report,
 *                          --from, --race, sims)
 *     --wheel-lines N|page the wheel's lines per notch (1..100) or one page per
 *                          notch; without it the preview uses 3, never the
 *                          machine's setting, so wheel sims give the same offsets
 *                          everywhere
 * Sim outputs are UTF-8.
 * Nothing but --shot and the sims exits by itself; the other windows run until
 * closed. The real app never reads any of this. */
/* --scroll: the offset asked for, on Ayrıntılar (after its content is laid out) */
static void pv_scroll_apply(void) {
    if (g_pv_scroll == -1 || g_page != PG_DETAILS) return;
    details_scroll(g_pv_scroll == -2 ? ud_max_offset(g_dl.height, UD_VIEW_H) : g_pv_scroll);
}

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
        _snwprintf(g_ui.target[i], UI_HOST_CAP - 1, L"%ls", names[i]);
        g_ui.target[i][UI_HOST_CAP - 1] = 0;
        g_ui.target_ok[i] = ok ? ok[i] : -1;
        g_ui.target_ms[i] = ms ? ms[i] : -1;
        if (ok && ok[i] == 1 && ms && ms[i] > 0) { sum += ms[i]; cnt++; }
    }
    g_ui.avg_ms = cnt ? sum / cnt : -1;
}

/* the controller's window text for a driver error (engine_proc.c; app_int.h
 * is not included here) - the preview shows exactly what the app would */
const wchar_t *windivert_error_text(long e);

/* g_ui.pause_until for a timed pause that ends at hh:mm local time today:
 * a fixed clock time, so the shot reads the same on every machine */
static unsigned long long pv_local_filetime(int hh, int mm) {
    SYSTEMTIME loc, utc;
    FILETIME ft;
    GetLocalTime(&loc);
    loc.wHour = (WORD)hh;
    loc.wMinute = (WORD)mm;
    loc.wSecond = loc.wMilliseconds = 0;
    if (!TzSpecificLocalTimeToSystemTime(NULL, &loc, &utc) || !SystemTimeToFileTime(&utc, &ft)) return 1;
    return ((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}

/* the controller's driver-error state for code e (app.c engine_fatal) */
static void pv_driver(long e) {
    wchar_t st[64], code[24], det[160];
    const wchar_t *msg = windivert_error_text(e);
    g_ui.preset = -1;
    g_ui.driver_err = e;
    g_ui.st_packets = 0;
    g_ui.retry_due = 1;
    _snwprintf(st, 63, L"Sürücü başlatılamadı (%ld)", e);
    st[63] = 0;
    _snwprintf(code, 23, L"hata %ld", e);
    code[23] = 0;
    if (wcsstr(msg, code)) _snwprintf(det, 159, L"%ls", msg);
    else _snwprintf(det, 159, L"%ls (%ls)", msg, code);
    det[159] = 0;
    pv_state(ST_ERROR, st, det);
}

/* U3e: the Site kontrolü scenarios "site-<s>" (use with --page site): the
 * outcome codes app.c sets (uisite.h SR_*), the verdict, the step, the name,
 * and what the field holds. 0 for an unknown one. */
static int pv_site_scenario(const char *s) {
    static const struct {
        const char *name;
        int code, verdict, pos, total, err;
        const wchar_t *host, *typed;
    } t[] = {
        { "empty",         SR_NONE,          0,                   0, 0,  US_IN_OK,  L"", L"" },
        { "checking",      SR_CHECKING,      0,                   0, 0,  US_IN_OK,  L"discord.com", L"discord.com" },
        { "step1",         SR_SEARCHING,     US_V_TLS_BLOCK + 1,  1, 10, US_IN_OK,  L"discord.com", L"discord.com" },
        { "step9",         SR_SEARCHING,     US_V_DNS_POISON + 1, 9, 10, US_IN_OK,  L"discord.com", L"discord.com" },
        { "ok",            SR_OK,            0,                   0, 0,  US_IN_OK,  L"wikipedia.org", L"wikipedia.org" },
        { "fixed",         SR_FIXED,         US_V_TLS_BLOCK + 1,  4, 10, US_IN_OK,  L"discord.com", L"discord.com" },
        { "full",          SR_FIXED_FULL,    US_V_TLS_BLOCK + 1,  4, 10, US_IN_OK,  L"roblox.com", L"roblox.com" },
        { "blocked",       SR_BLOCKED,       US_V_IP_BLOCK + 1,   0, 0,  US_IN_OK,  L"engelli-site.com", L"engelli-site.com" },
        { "noaddr",        SR_NO_ADDRESS,    US_V_NO_DNS + 1,     0, 0,  US_IN_OK,  L"discrod.com", L"discrod.com" },
        { "notfound",      SR_NOT_FOUND,     US_V_DNS_POISON + 1, 10, 10, US_IN_OK, L"wattpad.com", L"wattpad.com" },
        { "cert",          SR_CERT,          US_V_CERT + 1,       0, 0,  US_IN_OK,  L"ornek.com.tr", L"ornek.com.tr" },
        { "held",          SR_HELD,          US_V_TLS_BLOCK + 1,  2, 10, US_IN_OK,  L"discord.com", L"discord.com" },
        { "longname",      SR_FIXED,         US_V_TLS_BLOCK + 1,  3, 10, US_IN_OK,
          L"cok-uzun-bir-alt-alan-adi.bir-baska-uzun-alan.ornek-site.com.tr",
          L"https://cok-uzun-bir-alt-alan-adi.bir-baska-uzun-alan.ornek-site.com.tr/yol/sayfa?a=1" },
        { "longname-busy", SR_CHECKING,      0,                   0, 0,  US_IN_OK,
          L"cok-uzun-bir-alt-alan-adi.bir-baska-uzun-alan.ornek-site.com.tr",
          L"cok-uzun-bir-alt-alan-adi.bir-baska-uzun-alan.ornek-site.com.tr" },
        { "invalid",       SR_NONE,          0,                   0, 0,  US_IN_BAD, L"", L"discord" },
        { "empty-error",   SR_NONE,          0,                   0, 0,  US_IN_EMPTY, L"", L"" },
        /* U3f: "Adres çok uzun." (a name longer than the controller takes) and
         * a name typed with no result yet (the design file's two field states) */
        { "too-long",      SR_NONE,          0,                   0, 0,  US_IN_LONG, L"",
          L"bu-cok-uzun-bir-alt-alan-adi-ornegidir.ve-bir-baska-cok-uzun-alt-alan-adi-daha.yine-bir-baska-uzun-alan-adi."
          L"ornek-bir-site-adresi-com.com.tr" },
        { "typed",         SR_NONE,          0,                   0, 0,  US_IN_OK,  L"", L"discord.com" },
        { "paused",        SR_PAUSED_FAIL,   0,                   0, 0,  US_IN_OK,  L"discord.com", L"discord.com" },
        /* the check stopped at a network-kind verdict (managed: the card says
         * the network or a filtering program may inspect connections) */
        { "gated",         SR_GATED,         0,                   0, 0,  US_IN_OK,  L"discord.com", L"discord.com" },
    };
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        if (strcmp(s, t[i].name)) continue;
        g_ui.site_seq = t[i].code != SR_NONE;
        g_ui.site_code = t[i].code;
        g_ui.site_verdict = t[i].verdict;
        g_ui.site_pos = t[i].pos;
        g_ui.site_total = t[i].total;
        _snwprintf(g_ui.site_host, UI_HOST_CAP - 1, L"%ls", t[i].host);
        g_ui.site_host[UI_HOST_CAP - 1] = 0;
        _snwprintf(g_pv_field, US_INPUT_MAX, L"%ls", t[i].typed);
        g_pv_field[US_INPUT_MAX] = 0;
        g_pv_err = t[i].err;
        if (t[i].code == SR_PAUSED_FAIL) {
            g_paused = 1;
            pv_state(ST_PAUSED, L"Duraklatıldı", L"");
            g_ui.preset = -1;
            g_ui.st_packets = 0;
        }
        return 1;
    }
    return 0;
}

/* Returns 0 for an unknown scenario. All values are mock data; the codes
 * (phase, first_run, new_method, why, no_method, retry_due, conflict, ...)
 * are what the controller sets with those states. */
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
    static const wchar_t *tmany[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com",
                                      L"pastebin.com", L"imgur.com",
                                      L"cok-uzun-bir-alt-alan-adi.bir-baska-uzun-alan.ornek-site.com.tr",
                                      L"cdn.discordapp.com", L"www.example.org" };
    static const int okmany[] = { 1, 1, 0, 1, 0, 1, -1, -1 };
    static const int msmany[] = { 148, 162, -1, 201, -1, 1234, -1, -1 };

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
    /* what only the window knows (home_input) */
    g_fr_scan_seen = g_fr_dismissed = g_updated_dismissed = g_still_trying = 0;
    g_wait_since = 0;
    g_pv_conflict_box = 0;
    g_pv_field[0] = 0;                /* Site kontrolü: nothing typed, no error */
    g_pv_err = US_IN_OK;
    g_auto_update = 1;
    pv_targets(3, t3, ok3, ms3);
    g_ui.st_packets = 18432; g_ui.st_https = 812; g_ui.st_http = 37;
    g_ui.st_dns = 655; g_ui.st_excluded = 6;
    pv_state(ST_ACTIVE, L"Koruma aktif", L"SNI Parçalama + Sahte SNI (DNS)");

    if (!strcmp(name, "active")) {
        /* defaults above */
    } else if (!strcmp(name, "active-new-method") || !strcmp(name, "active-learned")) {
        /* a rescan (watchdog) ended on another preset / the network's record
         * chose it; the reason texts are app.c's, the window reads the codes */
        if (!strcmp(name, "active-new-method")) {
            g_ui.why = WHY_WATCHDOG;
            g_ui.new_method = 1;
            wcscpy(g_ui.reason, L"bekçi sorun bulunca seçildi");
        } else {
            g_ui.why = WHY_KNOWN_NET;
            wcscpy(g_ui.reason, L"bilinen ağda hızlı seçildi");
        }
    } else if (!strcmp(name, "first-run-done") || !strcmp(name, "first-run-offered")) {
        /* the first scan of this session ended, the logon task is off and the
         * offer was never answered (ini AutostartOffered=0); -offered: it was
         * answered on an earlier day, so it is not made again */
        g_ui.learned = 1;
        g_ui.autostart = 0;
        g_ui.autostart_offered = !strcmp(name, "first-run-offered");
        g_fr_scan_seen = 1;
    } else if (!strcmp(name, "starting") || !strcmp(name, "scanning-indeterminate") ||
               !strcmp(name, "scanning-long") || !strcmp(name, "restarting") ||
               !strcmp(name, "site-search")) {
        /* busy without a known step; -long: after motion.duration.still-trying;
         * restarting / site-search: a busy phase after a scan, with the
         * scan's step numbers (3 / 10) left over - they must not show */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        g_ui.scan_total = 0;
        if (!strcmp(name, "starting")) {
            pv_state(ST_STARTING, L"Başlatılıyor…", L"");
            g_ui.phase = PH_START;
        } else if (!strcmp(name, "restarting")) {
            pv_state(ST_SCANNING, L"Yeniden başlatılıyor…", L"");
            g_ui.phase = PH_RESTART;
            g_ui.scan_pos = 3;
            g_ui.scan_total = 10;
            g_ui.preset = 4;
        } else if (!strcmp(name, "site-search")) {
            pv_state(ST_SCANNING, L"Site için çözüm aranıyor…", L"");
            g_ui.phase = PH_SITE;
            g_ui.scan_pos = 3;
            g_ui.scan_total = 10;
        } else {
            pv_state(ST_SCANNING, L"Hazırlanıyor…", L"");
            g_ui.phase = PH_CHECK;
        }
        if (!strcmp(name, "scanning-long")) {
            g_wait_since = GetTickCount64() - TOK_MOTION_DURATION_STILL_TRYING - 5000;
            g_still_trying = 1;
        }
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
    } else if (!strcmp(name, "scanning") || !strcmp(name, "first-run") || !strcmp(name, "first-run-later")) {
        /* first-run-later: the first scan after its first trial was recorded
         * (learned 1): still "İlk kurulum" - the latch holds to the scan's end */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.scan_pos = 3;
        g_ui.st_packets = 0;
        g_ui.phase = PH_SCAN;
        if (strcmp(name, "scanning")) {
            g_ui.learned = !strcmp(name, "first-run-later");
            g_ui.dns_ms = 0;
            g_ui.first_run = 1;
        }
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
    } else if (!strcmp(name, "paused-1h")) {
        /* a timed pause (CMD_PAUSE_FOR, 1 hour) that ends at 14:30 local */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1; g_paused = 1;
        g_ui.st_packets = 0;
        g_ui.pause_until = pv_local_filetime(14, 30);
        pv_state(ST_PAUSED, L"Duraklatıldı", L"Açmak için düğmeye basın");
    } else if (!strcmp(name, "offline")) {
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.network[0] = 0;
        g_ui.st_packets = 0;
        pv_state(ST_OFFLINE, L"İnternet bağlantısı yok", L"Bağlantı gelince otomatik başlayacak");
    } else if (!strcmp(name, "captive") || !strcmp(name, "clock") || !strcmp(name, "clock-wrong")) {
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
    } else if (!strcmp(name, "managed") || !strcmp(name, "managed-network")) {
        /* a school / company network that inspects connections (netgate.h) */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        wcscpy(g_ui.network, L"Okul-Ogrenci");
        pv_state(ST_MANAGED, L"Bu ağda kapalı",
                 L"Bu ağ ya da bilgisayardaki bir güvenlik/filtre programı bağlantıları denetliyor olabilir.");
    } else if (!strcmp(name, "error-driver")) {
        pv_targets(3, t3, unk, NULL);
        pv_driver(2);
    } else if (!strncmp(name, "error-driver-", 13) && name[13] >= '0' && name[13] <= '9') {
        /* any code: 2 126 193 1006 (files: the download question), 1275 1920
         * (antivirus), every other (5, 577, 1753, unknown): the controller's text */
        pv_targets(3, t3, unk, NULL);
        pv_driver(atol(name + 13));
    } else if (!strcmp(name, "error-av") || !strcmp(name, "error-antivirus")) {
        pv_targets(3, t3, unk, NULL);
        pv_driver(1275);
    } else if (!strcmp(name, "error-engine")) {
        /* refused three times ("Başlatılamadı", app.c announce): no retry by
         * itself, no start error of the app's own */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        pv_state(ST_ERROR, L"Başlatılamadı", L"TurkishDPI'ı kapatıp yeniden açın.");
    } else if (!strcmp(name, "error-engine-start")) {
        /* the engine process could not be created (app.c engine_fatal,
         * ENGINE_ERR_SPAWN; 225 = ERROR_VIRUS_INFECTED): retried by the
         * watchdog, so the pause toggle is offered */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1; g_ui.app_err = 1;
        g_ui.retry_due = 1;
        g_ui.st_packets = 0;
        pv_state(ST_ERROR, L"Motor başlatılamadı",
                 L"Motor işlemi başlatılamadı (Windows hatası 225). Antivirüs TurkishDPI.exe'yi engellemiş olabilir.");
    } else if (!strcmp(name, "error-engine-loop")) {
        /* the engine keeps exiting: the controller does not retry by itself */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        pv_state(ST_ERROR, L"Motor sürekli kapanıyor", L"Motor art arda kapandı; Yeniden dene'ye basın.");
    } else if (!strcmp(name, "error-retrying")) {
        /* an error the controller retries by itself (watchdog): pause offered */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.retry_due = 1;
        g_ui.st_packets = 0;
        pv_state(ST_ERROR, L"Başlatılamadı", L"Ters bölme (önerilen)");
    } else if (!strcmp(name, "error-engine-fatal")) {
        /* an app-defined start error (ENGINE_ERR_IMAGE): no retry offered */
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1; g_ui.app_err = 2;
        g_ui.retry_due = 1;             /* app.c sets every error but the two named ones so (watchdog) */
        g_ui.st_packets = 0;
        pv_state(ST_ERROR, L"Motor başlatılamadı",
                 L"Motor başlatılmadı: başlatılan dosya çalışan TurkishDPI.exe değildi (güvenlik "
                 L"denetimi). TurkishDPI'ı kapatıp yeniden açın.");
    } else if (!strcmp(name, "error-noprofile") || !strcmp(name, "error-no-method")) {
        pv_targets(3, t3, none, NULL);
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        g_ui.no_method = 1;
        g_ui.retry_due = 1;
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
        /* the longest tag the notice must fit beside "Yeniden dene" */
        wcscpy(g_ui.update_tag, L"v12.10.11");
        g_ui.update_state = UPD_UI_FAILED;
        wcscpy(g_ui.update_why, L"v12.10.11 kurulamadı");
    } else if (!strcmp(name, "banner-update-package")) {
        /* update.c ui_blocked for a package that lacked a file, same tag */
        wcscpy(g_ui.update_tag, L"v12.10.11");
        g_ui.update_state = UPD_UI_FAILED;
        wcscpy(g_ui.update_why, L"v12.10.11 dosyası eksik");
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
    } else if (!strcmp(name, "notices-several") || !strcmp(name, "notices-all")) {
        /* several notices at once: home shows the first by priority (decision
         * 16.18: the update first, payment-off last) and "n bildirim daha",
         * Ayrıntılar lists them all. The update is a ready one ("Şimdi kur",
         * automatic updates on: Ayarlar says the same), the check time fixed.
         * notices-all: every notice there can be (six rows) */
        g_payment_shown = 0;
        g_ui.proxy_broken = 1;
        wcscpy(g_ui.rival, L"GoodbyeDPI");
        wcscpy(g_ui.update_tag, L"v3.0.1");
        g_ui.update_state = UPD_UI_STAGED;
        g_ui.update_checked = 1796220000;   /* 2026-12-02 (fixed: reproducible shots) */
        if (!strcmp(name, "notices-all")) {
            wcscpy(g_ui.updated_from, L"2.1.0");
            g_ui.learned = 1;
            g_ui.autostart = 0;
            g_fr_scan_seen = 1;
        }
    } else if (!strcmp(name, "conflict") || !strcmp(name, "conflict-named") || !strcmp(name, "conflict-nobox")) {
        /* quiet start held by a conflicting service while its question box is
         * open (conflict-nobox: the box is not there - no button); the texts
         * app.c sets (CONFLICT_STATUS / CONFLICT_DETAIL) are not read */
        g_ui.conflict = 1;
        g_ui.phase = PH_START;
        g_pv_conflict_box = strcmp(name, "conflict-nobox") != 0;
        if (!strcmp(name, "conflict-named")) wcscpy(g_ui.conflict_name, L"zapret");
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.st_packets = 0;
        g_ui.scan_total = 0;
        pv_state(ST_STARTING, L"Çakışan hizmet bulundu", L"Açılan soruyu yanıtlayın; koruma ondan sonra başlar");
    } else if (!strcmp(name, "autostart-unknown")) {
        g_ui.autostart = -1;   /* the controller has not asked Task Scheduler yet */
    } else if (!strcmp(name, "details-many") || !strcmp(name, "details-notices-many")) {
        /* Ayrıntılar' scrolling content: the most test sites the app keeps
         * (PROBE_MAX_HOSTS = 8: three built-in, five of the user's), blocked,
         * untried and a very long name among them; -notices-many: and all
         * six notices above them */
        pv_targets(8, tmany, okmany, msmany);
        g_ui.nreq = 3;
        if (!strcmp(name, "details-notices-many")) {
            g_payment_shown = 0;
            g_ui.proxy_broken = 1;
            wcscpy(g_ui.rival, L"zapret");
            wcscpy(g_ui.update_tag, L"v3.0.1");
            g_ui.update_state = UPD_UI_STAGED;
            g_ui.update_checked = 1796220000;
            wcscpy(g_ui.updated_from, L"2.1.0");
            g_ui.learned = 1;
            g_ui.autostart = 0;
            g_fr_scan_seen = 1;
        }
    } else if (!strcmp(name, "details-long-net")) {
        /* a network name that needs two lines (g_ui.network holds 63
         * characters; past two lines the middle is shortened, uidetails_test) */
        _snwprintf(g_ui.network, 63, L"%ls", L"Çok Uzun Kablosuz Ağ Adı (5 GHz) – Misafir Bağlantısı Kat İki");
        g_ui.network[63] = 0;
        g_ui.preset = 7; g_preset = 7;
    } else if (!strcmp(name, "details-unknown")) {
        /* nothing known yet: every value is "—" (smart.c's placeholder name,
         * no method, no time, no DNS, untried sites) */
        wcscpy(g_ui.network, L"Ağ");
        pv_targets(3, t3, unk, NULL);
        g_ui.preset = -1;
        g_ui.dns = -1;
        g_ui.dns_ms = 0;
        g_ui.learned = 0;
        g_ui.st_packets = 0;
        g_ui.scan_total = 0;
        g_ui.phase = PH_CHECK;
        pv_state(ST_SCANNING, L"Hazırlanıyor…", L"");
    /* U3e */
    } else if (!strncmp(name, "site-", 5) && pv_site_scenario(name + 5)) {
        /* Site kontrolü (pv_site_scenario) */
    /* U3d: Ayarlar (every switch and update state), Sitelerim (0 / 1 / 5 / 8
     * user sites, one very long name, untried, a removal waiting) and the
     * uninstall confirmation (--page uninstall) */
    } else if (!strcmp(name, "autostart-on") || !strcmp(name, "uninstall")) {
        g_ui.autostart = 1;                 /* the defaults; named for the sweep */
    } else if (!strcmp(name, "uninstall-armed")) {
        g_pv_un_armed = 1;                  /* the confirmation's "Kaldır" in its armed look */
    } else if (!strcmp(name, "autostart-off")) {
        g_ui.autostart = 0;
    } else if (!strcmp(name, "settings-all-off")) {
        g_ui.autostart = 0;
        g_auto_update = 0;
        g_payment_shown = 0;
    } else if (!strcmp(name, "settings-upd-current")) {
        g_ui.update_checked = 1796220000;   /* asked, nothing newer: "· güncel" */
        g_ui.update_current = 1;
    } else if (!strcmp(name, "settings-upd-checking")) {
        wcscpy(g_ui.update_tag, L"-");
        g_ui.update_state = UPD_UI_BUSY;
    } else if (!strcmp(name, "settings-upd-downloading")) {
        wcscpy(g_ui.update_tag, L"v12.10.11");   /* the longest tag */
        g_ui.update_state = UPD_UI_BUSY;
    } else if (!strcmp(name, "settings-upd-offer")) {
        wcscpy(g_ui.update_tag, L"v12.10.11");
        g_ui.update_state = UPD_UI_OFFER;
        g_ui.update_checked = 1796220000;
    } else if (!strcmp(name, "settings-upd-staged")) {
        wcscpy(g_ui.update_tag, L"v12.10.11");
        g_ui.update_state = UPD_UI_STAGED;
    } else if (!strcmp(name, "settings-upd-failed")) {
        wcscpy(g_ui.update_tag, L"v12.10.11");
        g_ui.update_state = UPD_UI_FAILED;
        wcscpy(g_ui.update_why, L"v12.10.11 dosyası eksik");
    } else if (!strcmp(name, "settings-upd-checkfail")) {   /* review round 1: a failed check says so */
        wcscpy(g_ui.update_tag, L"-");
        g_ui.update_state = UPD_UI_FAILED;
        wcscpy(g_ui.update_why, L"Güncellemeler denetlenemedi");
        g_ui.update_checked = 1796220000;
    } else if (!strncmp(name, "notice-", 7)) {
        /* U3f: every notice text update.c / app.c can give that no other
         * scenario shows, beside its action (decision 16.26: one line, else
         * two; Ayrıntılar lists the same notice). The longest tag. */
        static const struct { const char *v; const wchar_t *why; } fails[] = {
            { "upd-saved", L"Güncelleme kaydedilemedi" },
            { "upd-verify", L"Güncelleme doğrulanamadı" },
            { "upd-start", L"v12.10.11 açılamadı; sonraki açılışta denenecek" },
            { "upd-install", L"Güncelleme kurulamadı" },
            { "upd-generic", L"" },   /* no reason: uihome's "Güncelleme yapılamadı." */
        };
        const char *v = name + 7;
        int known = 0;
        for (size_t i = 0; i < sizeof(fails) / sizeof(fails[0]); i++) {
            if (strcmp(v, fails[i].v)) continue;
            wcscpy(g_ui.update_tag, L"v12.10.11");
            g_ui.update_state = UPD_UI_FAILED;
            wcscpy(g_ui.update_why, fails[i].why);
            known = 1;
        }
        if (!strcmp(v, "proxy-managed")) {
            g_ui.proxy_broken = 1;   /* never repaired on a managed network: no action */
            pv_targets(3, t3, unk, NULL);
            g_ui.preset = -1;
            g_ui.st_packets = 0;
            pv_state(ST_MANAGED, L"Bu ağda kapalı",
                     L"Bu ağ ya da bilgisayardaki bir güvenlik/filtre programı bağlantıları denetliyor olabilir.");
            known = 1;
        } else if (!strcmp(v, "rival-warp") || !strcmp(v, "rival-winws")) {
            /* the longest names system.c reports */
            wcscpy(g_ui.rival, !strcmp(v, "rival-warp") ? L"Cloudflare WARP" : L"zapret (winws)");
            known = 1;
        }
        if (!known) return 0;
    } else if (!strncmp(name, "mysites-", 8)) {
        static const wchar_t *ms_names[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com",
                                             L"pastebin.com",
                                             L"bir-cok-uzun-alt-alan-adi.bir-baska-uzun-alan.ornek-site.com.tr",
                                             L"imgur.com", L"cdn.discordapp.com", L"www.example.org" };
        static const int ms_ok[] = { 1, 1, 1, 1, 0, 1, -1, 1 };
        static const int ms_ms[] = { 148, 162, 139, 201, -1, 1234, -1, 0 };
        static const int ms_unk[] = { -1, -1, -1, -1, -1, -1, -1, -1 };
        const char *v = name + 8;
        if (!strcmp(v, "0")) {
            pv_targets(3, ms_names, ms_ok, ms_ms);          /* built-in only: the empty text */
        } else if (!strcmp(v, "1")) {
            pv_targets(4, ms_names, ms_ok, ms_ms);
            g_ui.nreq = 3;
        } else if (!strcmp(v, "5") || !strcmp(v, "removing")) {
            pv_targets(8, ms_names, ms_ok, ms_ms);
            g_ui.nreq = 3;
            if (!strcmp(v, "removing")) {
                /* "imgur.com" waits for the controller: its row stays, disabled */
                wcscpy(g_ms_pend[0].host, L"imgur.com");
                g_ms_pend[0].p.on = 1;
                g_ms_pend[0].p.ticket = 0x7fffffffu;   /* never answered in a shot */
                g_ms_pend[0].p.since = GetTickCount();
            }
        } else if (!strcmp(v, "4")) {
            /* U3g: mysites-5 after "pastebin.com" went - every row below moved up */
            static const wchar_t *n4[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com",
                                           L"bir-cok-uzun-alt-alan-adi.bir-baska-uzun-alan.ornek-site.com.tr",
                                           L"imgur.com", L"cdn.discordapp.com", L"www.example.org" };
            static const int ok4[] = { 1, 1, 1, 0, 1, -1, 1 }, ms4[] = { 148, 162, 139, -1, 1234, -1, 0 };
            pv_targets(7, n4, ok4, ms4);
            g_ui.nreq = 3;
        } else if (!strcmp(v, "untried")) {
            pv_targets(8, ms_names, ms_unk, NULL);          /* no result yet: the names alone */
            g_ui.nreq = 3;
        } else if (!strcmp(v, "max")) {
            pv_targets(8, ms_names, ms_ok, ms_ms);          /* eight rows: the most there can be */
            g_ui.nreq = 0;
        } else {
            return 0;
        }
    } else if (!strcmp(name, "active-unverified")) { /* L2 */ g_ui.reach_empty = 1;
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
        else if (c.cmd == CMD_UPDATE || c.cmd == CMD_UPDATE_CHECK) {
            g_ui.update_state = UPD_UI_BUSY;
            if (!g_ui.update_tag[0]) wcscpy(g_ui.update_tag, L"-");   /* a check without a known tag */
        }
        else if (c.cmd == CMD_SITE_REMOVE && c.arg >= 0 && c.arg < 16) {
            /* U3d: the user site leaves the list; the rows after it move up */
            int nt = g_ui.ntargets < 0 ? 0 : g_ui.ntargets > PROBE_MAX_HOSTS ? PROBE_MAX_HOSTS : g_ui.ntargets;
            for (int i = g_ui.nreq < 0 ? 0 : g_ui.nreq; i < nt; i++) {
                if (_wcsicmp(g_ui.target[i], g_pv_rm[c.arg])) continue;
                for (int j = i; j + 1 < nt; j++) {
                    memcpy(g_ui.target[j], g_ui.target[j + 1], sizeof(g_ui.target[j]));
                    g_ui.target_ok[j] = g_ui.target_ok[j + 1];
                    g_ui.target_ms[j] = g_ui.target_ms[j + 1];
                }
                g_ui.ntargets = nt - 1;
                break;
            }
        }
        else if (c.cmd == CMD_AUTOUPDATE) g_auto_update = c.arg != 0;
        else if (c.cmd == CMD_AUTOSTART_OFFERED) g_ui.autostart_offered = 1;
        else if (c.cmd == CMD_TESTSITE) {
            /* the test begins and has found a block: the first method of ten */
            g_ui.site_seq++;
            g_ui.site_code = SR_SEARCHING;
            g_ui.site_verdict = US_V_TLS_BLOCK + 1;
            g_ui.site_pos = 1;
            g_ui.site_total = 10;
            _snwprintf(g_ui.site_host, UI_HOST_CAP - 1, L"%ls", g_pv_site);
            g_ui.site_host[UI_HOST_CAP - 1] = 0;
        } else if (c.cmd == CMD_SITE_CANCEL && site_code_busy(g_ui.site_code)) {
            g_ui.site_code = SR_CANCELLED;
        }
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

/* --sim-focus: the focus was on the update notice's action when the window
 * went inactive; the click that took the action away came meanwhile (the
 * button is hidden now, the notice says "Güncelleniyor"); the window is
 * activated again. */
static int preview_sim_focus(const char *out) {
    FILE *f = fopen(out, "wb");
    wchar_t t[200];
    char a[600];
    HWND fh;
    if (!f) return 4;
    ui_show();
    pump();
    SetFocus(ctl(ID_N_ACT)->hwnd);
    fh = GetFocus();
    GetWindowTextW(fh, t, 200);
    fprintf(f, "focus before: '%s' enabled=%d\n", u8(t, a, 600), IsWindowEnabled(fh) != 0);
    SendMessageW(g_wnd, WM_ACTIVATE, WA_INACTIVE, 0);
    SetFocus(NULL);
    do_click(ID_N_ACT);
    pump();
    SetFocus(NULL);                       /* inactive window: nothing has the focus */
    fprintf(f, "notice action now enabled=%d visible=%d, focus=%p\n", IsWindowEnabled(ctl(ID_N_ACT)->hwnd) != 0,
            IsWindowVisible(ctl(ID_N_ACT)->hwnd) != 0, (void *)GetFocus());
    GetWindowTextW(g_a11y[A_NOTICE], t, 200);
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
     * starts on the page's safe control (page_safe) */
    {
        static const struct { const char *how; int hide; } cases[] = {
            { "re-activated (Alt+Tab)", 0 }, { "hidden, then ui_show", 1 }, { "visible, ui_show (tray)", 2 },
        };
        for (int i = 0; i < 3; i++) {
            SetFocus(ctl(ID_PAUSE)->hwnd);   /* "Duraklat" */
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
        /* U3f: a real deactivation (another program in front) took the
         * focus the simulated activation keeps: given back (no want runs here) */
        if (g_pv_sim) (void)focus_now();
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
    HWND fh = focus_now();
    wchar_t t[200], cls[32];
    /* a real activation change under way can refuse focus_now's give-back
     * for a moment: retried briefly (the simulated window is active) */
    for (int i = 0; !fh && g_pv_sim && g_pv_active && g_pv_seen && ctl_up(g_pv_seen) && view_visible() && i < 10; i++) {
        sim_wait(20);
        fh = focus_now();
    }
    char a[600];
    int id = fh ? GetDlgCtrlID(fh) : 0;
    t[0] = cls[0] = 0;
    if (fh) { GetWindowTextW(fh, t, 200); GetClassNameW(fh, cls, 32); }
    if (fh == g_edit) wcscpy(t, L"(site box)");
    fprintf(f, "%-6s page=%d focus id=%-4d %-7s visible=%d check=%d '%s'", key, g_page, id,
            cls[0] == L'B' ? "button" : cls[0] == L'E' ? "edit" : cls[0] ? "other" : "none",
            fh ? IsWindowVisible(fh) != 0 : 0, fh && cls[0] == L'B' ? (int)SendMessageW(fh, BM_GETCHECK, 0, 0) : -1,
            u8(t, a, 600));
    if (g_page == PG_SITE) {           /* Site kontrolü: the card, the field, the descriptions */
        wchar_t fv[US_INPUT_MAX + 1];
        DWORD s0 = 0, s1 = 0;
        GetWindowTextW(g_edit, fv, US_INPUT_MAX + 1);
        SendMessageW(g_edit, EM_GETSEL, (WPARAM)&s0, (LPARAM)&s1);
        fprintf(f, " | card=%s", g_card.kind == US_K_NONE ? "none" : u8(g_card.title, a, 600));
        fprintf(f, " busy=%d cancel=%d cancelbtn=%s checkbtn=%s field='%s' sel=%lu-%lu", g_card.busy, g_card.cancel,
                IsWindowVisible(ctl(ID_SITE_CANCEL)->hwnd) ? "shown" : "hidden",
                !IsWindowEnabled(ctl(ID_TEST)->hwnd) ? "disabled" : g_card.busy ? "inert" : "enabled",
                u8(fv, a, 600), s0, s1);
        fprintf(f, " err='%s'", u8(site_err_text(), a, 600));
        fprintf(f, " desc='%s'", u8(g_pv_desc_card, a, 600));
        fprintf(f, " fielddesc='%s'", u8(g_pv_desc_field, a, 600));
    }
    if (g_page == PG_DETAILS) {        /* the content's offset, and whether the focused control is in view */
        ctl_t *c = uictl_known(id) ? ctl(id) : NULL;
        fprintf(f, " scroll=%d/%d%s", g_scroll, ud_max_offset(g_dl.height, UD_VIEW_H),
                c && ctl_scrolls(c) ? (c->clip_full ? " in-view" : IsRectEmpty(&c->clip) ? " OUT-OF-VIEW" : " PARTLY")
                                    : "");
    }
    if (g_page == PG_UNINSTALL)        /* U3d: the look "Kaldır" is painted with */
        fprintf(f, " un_ok_look=%s", g_un_ok_painted == 1 ? "armed" : g_un_ok_painted == 0 ? "disabled" : "unpainted");
    if (g_page == PG_SETTINGS)         /* U3d: version-button presses that ran nothing (stale / busy) */
        fprintf(f, " ver_stale=%u", g_ver_stale);
    if (g_page == PG_MYSITES) {        /* U3d: the rows, which are being removed, clicks ignored */
        ui_state_t st;
        int idx[US_MS_MAX], n;
        snapshot(&st);
        n = ms_rows(&st, idx);
        fprintf(f, " rows=%d", n);
        for (int j = 0; j < n; j++) {
            char a2[300];
            fprintf(f, "%s%s%s", j ? "," : " [", u8(st.target[idx[j]], a2, 300),
                    IsWindowEnabled(ctl(ID_MS_DEL0 + j)->hwnd) ? "" : "(removing)");
        }
        fprintf(f, "%s ignored=%u", n ? "]" : "", g_ms_ignored);
    }
    {
        /* U3f: the focus cues (ring shown from the keyboard, hidden after a
         * mouse click; "always" when the user keeps them on) */
        BOOL always = FALSE;
        SystemParametersInfoW(SPI_GETKEYBOARDCUES, 0, &always, 0);
        fprintf(f, " cues=%s", always ? "always"
                               : (SendMessageW(g_wnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) ? "off" : "on");
    }
    {
        /* U3g: the one-time "Sürüm x yüklendi" note: held (its timer runs),
         * paused with the rest of its hold kept, waiting, or gone */
        int has = 0;
        for (int i = 0; g_hout_valid && i < g_hout.nnotice && i < UH_MAX_NOTICES; i++)
            if (g_hout.notice[i].id == UH_N_UPDATED) has = 1;
        if (has || g_updated_dismissed)
            fprintf(f, " note=%s", !has ? "gone" : g_note_timer ? "held" : g_note_left ? "paused" : "waiting");
    }
    if (!IsWindowVisible(g_wnd)) fprintf(f, " win=hidden");   /* U3g: HIDE / MIN */
    else if (IsIconic(g_wnd)) fprintf(f, " win=min");
    fputc('\n', f);
}

/* --sim-keys K1,K2,... out.txt: presses keys in the window the way the user
 * would (WM_KEYDOWN / WM_KEYUP to the focused control, through
 * IsDialogMessage; Shift via the thread's keyboard state) and logs where the
 * focus is after each. Keys: TAB STAB SPACE ENTER ESC LEFT RIGHT UP DOWN,
 * BACK (Alt+Left), BKSP (Backspace), CTRLK, CTRLCOMMA (Ctrl+,), F5, or a page
 * jump P0..P5 (home, Ayrıntılar, Ayarlar, Site kontrolü, Sitelerim, the
 * uninstall confirmation; no key: show_page); WAIT<ms> (the mock controller
 * answers queued commands meanwhile); PGUP PGDN
 * HOME END, WHEELUP WHEELDN (a notch) WHEELHR (a quarter notch down);
 * DPI<percent> (U3h: the monitor's scale changes; scale, client, tray frame);
 * DEACT / ACT (the window loses / regains activation); HIDE (to the tray) /
 * MIN (minimized) while staying the active window, HIDEF (HIDE with the focus
 * left on the bare window), SHOW (ui_show, as the tray's "Aç") / RESTORE;
 * DRAG / DROP and MENU /
 * UNMENU (the window holds the capture: move loop, menu loop); CLICK<id> (BM_CLICK to
 * that control, as UI Automation's Invoke: a content control out of view
 * scrolls into view first, then runs); FOCUS<id> (SetFocus without the mouse,
 * as UI Automation's SetFocus: scrolls it into view); MOUSE<id> (a mouse click
 * on its visible part, with a view refresh while the button is down: it keeps
 * the focus, does not scroll, and runs); MOUSEWHEEL<id> (the same click with
 * three wheel notches while the button is down: the focus stays until the
 * button-up, then is handed on if the control is no longer fully in view);
 * MOUSEX<id>=<scenario> (a long press: the mock state becomes the scenario's
 * while the button is down, one double-click time passes, then the
 * button-up; "press: STALE" when the click ran nothing because the control
 * changed meaning meanwhile).
 * Wheel steps use 3 lines per notch unless --wheel-lines says otherwise.
 * After a key that ran do_click a line
 * "click: ran id=N" or "click: BLOCKED id=N (out of view)" follows. */
static int preview_sim_keys(const char *keys, const char *out) {
    FILE *f = fopen(out, "wb");
    char list[1000], *k, *next;
    if (!f) return 4;
    ui_show();
    pump_dlg();
    /* U3f: from here on the window's activation is the simulated one
     * (DEACT / ACT): the sims give the same result whichever window is in
     * the foreground */
    g_pv_sim = 1;
    g_pv_active = 1;
    g_want = NULL;
    SetFocus(page_first(g_page));
    pump_dlg();
    pv_scroll_apply();
    sim_focus_line(f, "start");
    _snprintf(list, 999, "%s", keys);
    list[999] = 0;
    for (k = list; k && *k; k = next) {
        UINT vk = 0;
        unsigned run0, blocked0;
        int shift = 0, rep = 0, ctrl = 0, alt = 0;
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
        if (!strncmp(k, "CLICK", 5) && k[5] >= '0' && k[5] <= '9') {
            /* BM_CLICK to control id N (what UI Automation's Invoke does),
             * wherever the focus and the pointer are */
            int cid = atoi(k + 5);
            unsigned r0 = g_clicks_run, b0 = g_clicks_blocked;
            ctl_t *cc = uictl_known(cid) ? ctl(cid) : NULL;
            if (cc && cc->hwnd) SendMessageW(cc->hwnd, BM_CLICK, 0, 0);
            pump_dlg();
            sim_focus_line(f, k);
            if (g_clicks_run != r0) fprintf(f, "       click: ran id=%d\n", g_click_last);
            if (g_clicks_blocked != b0) fprintf(f, "       click: BLOCKED id=%d (%s)\n", g_click_last, g_click_why);
            continue;
        }
        if (!strncmp(k, "FOCUS", 5) && k[5] >= '0' && k[5] <= '9') {
            /* SetFocus on control id N without the mouse (what UI
             * Automation's SetFocus does for a screen reader) */
            int cid = atoi(k + 5);
            ctl_t *cc = uictl_known(cid) ? ctl(cid) : NULL;
            if (cc && cc->hwnd) SetFocus(cc->hwnd);
            pump_dlg();
            sim_focus_line(f, k);
            continue;
        }
        if (!strncmp(k, "MOUSEX", 6) && k[6] >= '0' && k[6] <= '9' && strchr(k, '=')) {
            /* U3g: MOUSEX<id>=<scenario>: a long press on control id - while
             * the button is down the mock controller changes to the
             * scenario's state (a status update arrives) and one double-click
             * time passes, then the button-up */
            int cid = atoi(k + 6);
            unsigned r0 = g_clicks_run, b0 = g_clicks_blocked, s0 = g_press_stale;
            ctl_t *cc = uictl_known(cid) ? ctl(cid) : NULL;
            if (cc && cc->hwnd && !ctl_scrolls(cc)) {
                int ok;
                sim_mouse_press(cc->hwnd, cid, 1);   /* no real capture (U3g review) */
                EnterCriticalSection(&g_lock);
                ok = preview_fill(strchr(k, '=') + 1);
                g_ui.cmd_done = g_pv_ticket;
                LeaveCriticalSection(&g_lock);
                if (!ok) { fclose(f); return 2; }
                ui_refresh();
                sim_wait(GetDoubleClickTime() + 100);
                sim_mouse_press(cc->hwnd, cid, 0);
                pump_dlg();
            } else {
                fprintf(f, "%-6s nothing to press\n", k);
            }
            sim_focus_line(f, "MOUSEX");
            if (g_clicks_run != r0) fprintf(f, "       click: ran id=%d\n", g_click_last);
            if (g_clicks_blocked != b0) fprintf(f, "       click: BLOCKED id=%d (%s)\n", g_click_last, g_click_why);
            if (g_press_stale != s0) fprintf(f, "       press: STALE id=%d (changed while held, ran nothing)\n", cid);
            continue;
        }
        if ((!strncmp(k, "DBL", 3) && k[3] >= '0' && k[3] <= '9') ||
            (!strncmp(k, "TRIPLE", 6) && k[6] >= '0' && k[6] <= '9')) {
            /* B4: a double (DBL) or triple (TRIPLE) click in the middle of
             * control id N as Windows delivers it: each press goes to the
             * control at that point then - a WM_LBUTTONDBLCLK if it is the
             * window of the press before and that press was no double click,
             * else a plain WM_LBUTTONDOWN - followed by its up */
            int triple = k[0] == 'T', n = triple ? 3 : 2;
            int cid = atoi(k + (triple ? 6 : 3));
            unsigned r0 = g_clicks_run, b0 = g_clicks_blocked, m0 = g_mpress_ignored;
            ctl_t *cc = uictl_known(cid) ? ctl(cid) : NULL;
            if (cc && ctl_up(cc->hwnd)) {
                RECT cr;
                POINT sp;
                HWND prev = NULL, on[3] = { NULL, NULL, NULL };
                int prev_dbl = 0, dbl[3] = { 0, 0, 0 };
                GetClientRect(cc->hwnd, &cr);
                sp.x = (cr.left + cr.right) / 2;
                sp.y = (cr.top + cr.bottom) / 2;
                ClientToScreen(cc->hwnd, &sp);
                for (int p = 0; p < n; p++) {
                    HWND w = NULL;
                    POINT cp = sp;
                    LPARAM at;
                    for (int i = 0; i < NCTL && !w; i++) {
                        RECT wr;
                        if (!ctl_up(g_ctl[i].hwnd)) continue;
                        GetWindowRect(g_ctl[i].hwnd, &wr);
                        if (PtInRect(&wr, sp)) w = g_ctl[i].hwnd;
                    }
                    if (p == 0) w = cc->hwnd;
                    if (!w) { prev = NULL; prev_dbl = 0; continue; }
                    ScreenToClient(w, &cp);
                    at = MAKELPARAM(cp.x, cp.y);
                    dbl[p] = p > 0 && w == prev && !prev_dbl;
                    on[p] = w;
                    SendMessageW(w, dbl[p] ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN, MK_LBUTTON, at);
                    SendMessageW(w, WM_LBUTTONUP, 0, at);
                    pump_dlg();
                    prev = w;
                    prev_dbl = dbl[p];
                }
                if (!triple)
                    fprintf(f, "%-6s second press on id=%d (%s)%s\n", k, on[1] ? GetDlgCtrlID(on[1]) : 0,
                            !on[1] ? "nothing" : on[1] == cc->hwnd ? "double click" : "plain press",
                            g_mpress_ignored != m0 ? ", ignored after the page change" : "");
                else
                    fprintf(f, "%-6s presses on id=%d,%d,%d (%s,%s) ignored=%u\n", k, GetDlgCtrlID(on[0]),
                            on[1] ? GetDlgCtrlID(on[1]) : 0, on[2] ? GetDlgCtrlID(on[2]) : 0,
                            dbl[1] ? "dblclk" : "down", dbl[2] ? "dblclk" : "down", g_mpress_ignored - m0);
            } else {
                fprintf(f, "%-6s nothing visible to click\n", k);
            }
            sim_focus_line(f, k);
            if (g_clicks_run != r0) fprintf(f, "       clicks: ran %u, last id=%d\n", g_clicks_run - r0, g_click_last);
            if (g_clicks_blocked != b0) fprintf(f, "       click: BLOCKED id=%d (%s)\n", g_click_last, g_click_why);
            continue;
        }
        if ((!strncmp(k, "MOUSE", 5) && k[5] >= '0' && k[5] <= '9') ||
            (!strncmp(k, "MOUSEWHEEL", 10) && k[10] >= '0' && k[10] <= '9')) {
            /* a mouse click in the middle of the visible part of control id N;
             * while the button is down the view is refreshed (details_place,
             * which moves nothing) and the focus rule is forced: neither may
             * take the focus away and cancel the click. MOUSEWHEEL<id>: three
             * wheel notches down while the button is down instead - the hand-on
             * waits for the button-up, then happens */
            int wheel = k[5] == 'W';
            int cid = atoi(k + (wheel ? 10 : 5));
            unsigned r0 = g_clicks_run, b0 = g_clicks_blocked;
            ctl_t *cc = uictl_known(cid) ? ctl(cid) : NULL;
            if (cc && cc->hwnd && (!ctl_scrolls(cc) || (cc->clip_known && !IsRectEmpty(&cc->clip)))) {
                RECT cr;
                LPARAM at;
                if (ctl_scrolls(cc) && !cc->clip_full) cr = cc->clip;
                else GetClientRect(cc->hwnd, &cr);
                at = MAKELPARAM((cr.left + cr.right) / 2, (cr.top + cr.bottom) / 2);
                SendMessageW(cc->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, at);
                if (wheel) {
                    for (int n = 0; n < 3; n++) details_wheel(-WHEEL_DELTA);
                    fprintf(f, "%-6s pressed, after the wheel: focus id=%d scroll=%d\n", k,
                            GetFocus() ? GetDlgCtrlID(GetFocus()) : 0, g_scroll);
                } else if (g_page == PG_DETAILS) {
                    details_place();
                    details_focus_fix(1);
                }
                SendMessageW(cc->hwnd, WM_LBUTTONUP, 0, at);
                pump_dlg();
            } else {
                fprintf(f, "%-6s nothing visible to click\n", k);
            }
            sim_focus_line(f, k);
            if (g_clicks_run != r0) fprintf(f, "       click: ran id=%d\n", g_click_last);
            if (g_clicks_blocked != b0) fprintf(f, "       click: BLOCKED id=%d (%s)\n", g_click_last, g_click_why);
            continue;
        }
        if (!strncmp(k, "T=", 2)) {
            /* U3e: the site field's text is set (as if typed; no comma) */
            wchar_t w[US_INPUT_MAX + 1];
            int n = MultiByteToWideChar(CP_ACP, 0, k + 2, -1, w, US_INPUT_MAX + 1);
            if (n <= 0) w[0] = 0;
            w[US_INPUT_MAX] = 0;
            SetWindowTextW(g_edit, w);
            pump_dlg();
            sim_focus_line(f, "T=");
            continue;
        }
        if (!strcmp(k, "WAIT")) {
            /* U3e: the mock controller answers what is queued (one second) */
            SetTimer(g_wnd, TIMER_PV, 100, NULL);
            sim_wait(1000);
            KillTimer(g_wnd, TIMER_PV);
            sim_focus_line(f, k);
            continue;
        }
        if (!strcmp(k, "ENDB") || !strcmp(k, "ENDC")) {
            /* U3e: the mock controller's running test ends "Bu engel
             * aşılamıyor" (ENDB, ip_block) or "Güvenli bağlantı kurulamıyor"
             * (ENDC, cert) - the field's focus rule after such a result */
            EnterCriticalSection(&g_lock);
            if (site_code_busy(g_ui.site_code)) {
                g_ui.site_code = k[3] == 'B' ? SR_BLOCKED : SR_CERT;
                g_ui.site_verdict = (k[3] == 'B' ? US_V_IP_BLOCK : US_V_CERT) + 1;
                g_ui.site_pos = g_ui.site_total = 0;
            }
            LeaveCriticalSection(&g_lock);
            ui_refresh();
            pump_dlg();
            sim_focus_line(f, k);
            continue;
        }
        if (!strncmp(k, "DPI", 3) && k[3] >= '0' && k[3] <= '9') {
            /* U3h: DPI<percent>: the monitor's scale changes (Settings, or the
             * window on another monitor; the "monitor" is the taskbar's too):
             * WM_DPICHANGED with the rectangle Windows would suggest, through
             * the real handler; then the scale, client size and tray frame */
            int pct = atoi(k + 3);
            UINT dpi = (UINT)MulDiv(96, pct, 100);
            RECT wr, sug, cr;
            int fw, fh;
            if (pct < 100 || pct > 300 || g_force_scale > 0) { fclose(f); return 2; }
            if (!g_force_wa_w) { g_force_wa_w = 3840; g_force_wa_h = 2160; }   /* 300 % fits: no clamp */
            GetWindowRect(g_wnd, &wr);
            g_sim_dpi = dpi;
            frame_size(dpi, &fw, &fh);
            sug.left = wr.left;
            sug.top = wr.top;
            sug.right = sug.left + MulDiv(BASE_W, (int)dpi, 96) + fw;
            sug.bottom = sug.top + MulDiv(BASE_H, (int)dpi, 96) + fh;
            SendMessageW(g_wnd, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), (LPARAM)&sug);
            pump_dlg();
            GetClientRect(g_wnd, &cr);
            fprintf(f, "%-6s scale=%.2f client=%ldx%ld tray_px=%d\n", k, g_scale, cr.right, cr.bottom, g_tray_px);
            sim_focus_line(f, k);
            continue;
        }
        if (!strcmp(k, "DEACT") || !strcmp(k, "ACT")) {
            /* the window loses / regains activation (Alt+Tab away and back):
             * WM_ACTIVATE's own code (focus_activate), the focus gone in between */
            if (k[0] == 'D') {
                focus_activate(g_wnd, 0);
                g_pv_active = 0;
                SetFocus(NULL);
            } else {
                g_pv_active = 1;
                focus_activate(g_wnd, 1);
            }
            pump_dlg();
            sim_focus_line(f, k);
            continue;
        }
        if (!strcmp(k, "HIDE") || !strcmp(k, "HIDEF") || !strcmp(k, "MIN")) {
            /* U3g: the window goes to the tray (ui_hide, as the caption's
             * close button) or is minimized, but stays the active window -
             * as after its tray menu was dismissed with Esc: the activation
             * runs as WM_ACTIVATE's (focus_activate). HIDEF also leaves the
             * focus on the bare window (as if something had put it there), so
             * the dialog manager's keys reach the hidden controls and only the
             * click gate stands (do_click, nav_key) */
            if (k[0] == 'M') ShowWindow(g_wnd, SW_SHOWMINNOACTIVE);
            else ui_hide();
            g_pv_hidden = 1;
            g_pv_active = 1;
            focus_activate(g_wnd, 1);
            if (!strcmp(k, "HIDEF")) SetFocus(g_wnd);
            pump_dlg();
            sim_focus_line(f, k);
            continue;
        }
        if (!strcmp(k, "SHOW") || !strcmp(k, "RESTORE")) {
            /* U3g: shown again from the tray ("Aç": ui_show) / restored from
             * minimized (the taskbar); the window is the active one */
            g_pv_hidden = 0;
            g_pv_active = 1;
            if (k[0] == 'S') {
                ui_show();
                focus_activate(g_wnd, 1);   /* the activation ui_show brings (the real one has no say) */
            } else {
                ShowWindow(g_wnd, SW_RESTORE);   /* WM_SIZE gives the focus (the window is active) */
            }
            pump_dlg();
            sim_focus_line(f, k);
            continue;
        }
        if (!strcmp(k, "DRAG") || !strcmp(k, "DROP") || !strcmp(k, "MENU") || !strcmp(k, "UNMENU")) {
            /* U3f: the window itself holds the mouse capture, as in the move
             * loop (caption drag: DRAG ... DROP - the capture is released,
             * then WM_EXITSIZEMOVE) or a menu's loop (MENU ... UNMENU -
             * WM_EXITMENULOOP while the capture is still held, then it is
             * released): a focus move made meanwhile waits for the end */
            /* (U3g: the hold is only the simulated one, g_pv_hold, which
             * focus_mouse_busy reads - no real SetCapture, so the desktop's
             * mouse is never captured by a preview; the release is delivered
             * as WM_CAPTURECHANGED by the driver) */
            if (!strcmp(k, "DRAG") || !strcmp(k, "MENU")) {
                g_pv_hold = 1;
                SendMessageW(g_wnd, k[0] == 'D' ? WM_ENTERSIZEMOVE : WM_ENTERMENULOOP, k[0] == 'M', 0);
            } else {
                if (k[0] == 'U') SendMessageW(g_wnd, WM_EXITMENULOOP, TRUE, 0);   /* the capture still held */
                g_pv_hold = 0;
                SendMessageW(g_wnd, WM_CAPTURECHANGED, 0, 0);
                if (k[0] == 'D') SendMessageW(g_wnd, WM_EXITSIZEMOVE, 0, 0);
            }
            pump_dlg();
            sim_focus_line(f, k);
            continue;
        }
        if (!strncmp(k, "WAIT", 4) && k[4] >= '0' && k[4] <= '9') {
            /* U3d: time passes; the mock controller answers what is queued */
            SetTimer(g_wnd, TIMER_PV, 50, NULL);
            sim_wait((DWORD)atoi(k + 4));
            sim_focus_line(f, k);
            continue;
        }
        if (k[0] == 'P' && k[1] >= '0' && k[1] <= '5' && !k[2]) {
            show_page(k[1] - '0');
            SetFocus(page_first(g_page));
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
        else if (!strcmp(k, "BACK")) { vk = VK_LEFT; alt = 1; }
        else if (!strcmp(k, "BKSP")) vk = VK_BACK;
        else if (!strcmp(k, "RBKSP")) { vk = VK_BACK; rep = 1; }     /* held: repeats only */
        else if (!strcmp(k, "RESC")) { vk = VK_ESCAPE; rep = 1; }    /* B5: held Esc */
        else if (!strcmp(k, "RBACK")) { vk = VK_LEFT; alt = 1; rep = 1; }   /* B5: held Alt+Left */
        else if (!strcmp(k, "CTRLK")) { vk = 'K'; ctrl = 1; }
        else if (!strcmp(k, "CTRLCOMMA")) { vk = VK_OEM_COMMA; ctrl = 1; }
        else if (!strcmp(k, "F5")) vk = VK_F5;
        else if (!strcmp(k, "PGUP")) vk = VK_PRIOR;
        else if (!strcmp(k, "PGDN")) vk = VK_NEXT;
        else if (!strcmp(k, "HOME")) vk = VK_HOME;
        else if (!strcmp(k, "END")) vk = VK_END;
        else if (!strcmp(k, "WHEELUP") || !strcmp(k, "WHEELDN") || !strcmp(k, "WHEELHR")) {
            /* to the focused control, as the system sends it; it passes it up */
            int delta = !strcmp(k, "WHEELUP") ? WHEEL_DELTA : !strcmp(k, "WHEELDN") ? -WHEEL_DELTA : -WHEEL_DELTA / 4;
            HWND fc = GetFocus() ? GetFocus() : g_wnd;
            RECT wr;
            GetWindowRect(g_wnd, &wr);
            PostMessageW(fc, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)(short)delta),
                         MAKELPARAM((wr.left + wr.right) / 2, (wr.top + wr.bottom) / 2));
            pump_dlg();
            sim_focus_line(f, k);
            continue;
        }
        else { fclose(f); return 2; }
        GetKeyboardState(ks);
        ks[VK_SHIFT] = shift ? 0x80 : 0;
        ks[VK_CONTROL] = ctrl ? 0x80 : 0;
        ks[VK_MENU] = alt ? 0x80 : 0;
        SetKeyboardState(ks);
        to = focus_now() ? focus_now() : g_wnd;
        /* U3g: no window has the keyboard focus (a hidden or minimized active
         * window holds none): Windows sends the keys to the active window as
         * WM_SYSKEYDOWN / WM_SYSKEYUP, which the dialog manager does not act on */
        if (!GetFocus() && g_pv_hidden && !alt) {
            PostMessageW(g_wnd, WM_SYSKEYDOWN, vk, rep ? 0x40000001 : 1);
            PostMessageW(g_wnd, WM_SYSKEYUP, vk, 0xC0000001);
            vk = 0;
        }
        EnterCriticalSection(&g_lock);
        _snwprintf(before, 159, L"%ls", g_ui.site_result);
        LeaveCriticalSection(&g_lock);
        before[159] = 0;
        run0 = g_clicks_run;
        blocked0 = g_clicks_blocked;
        if (!vk) {
            /* (sent above, as WM_SYSKEYDOWN / WM_SYSKEYUP) */
        } else if (rep) {
            /* three repeats (lParam bit 30 set), then the key-up */
            for (int r = 0; r < 3; r++) {
                if (alt) {
                    PostMessageW(to, WM_SYSKEYDOWN, vk, 0x60000001);   /* bits 29 (Alt) and 30 */
                    continue;
                }
                PostMessageW(to, WM_KEYDOWN, vk, 0x40000001);
                PostMessageW(to, WM_CHAR, vk == VK_SPACE ? L' ' : vk == VK_BACK ? L'\b' : vk == VK_ESCAPE ? 27 : L'\r',
                             0x40000001);
            }
        } else if (alt) {
            PostMessageW(to, WM_SYSKEYDOWN, vk, 0x20000001);   /* bit 29: Alt is down */
        } else {
            PostMessageW(to, WM_KEYDOWN, vk, 1);
            if (vk == VK_SPACE) PostMessageW(to, WM_CHAR, L' ', 1);
            if (vk == VK_RETURN) PostMessageW(to, WM_CHAR, L'\r', 1);
            if (vk == VK_ESCAPE) PostMessageW(to, WM_CHAR, 27, 1);
        }
        if (vk) PostMessageW(to, alt ? WM_SYSKEYUP : WM_KEYUP, vk, alt ? 0xE0000001 : 0xC0000001);
        pump_dlg();
        ks[VK_SHIFT] = ks[VK_CONTROL] = ks[VK_MENU] = 0;
        SetKeyboardState(ks);
        if (!IsWindow(g_wnd) || (!IsWindowVisible(g_wnd) && !g_pv_hidden)) { fprintf(f, "%-6s window closed\n", k); break; }
        sim_focus_line(f, k);
        /* do_click: a control's action ran, or was refused (out of view) */
        if (g_clicks_run != run0) fprintf(f, "       click: ran id=%d\n", g_click_last);
        if (g_clicks_blocked != blocked0) fprintf(f, "       click: BLOCKED id=%d (%s)\n", g_click_last, g_click_why);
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
    /* U3d: the second switch is "Otomatik güncelle" ("Otomatik yöntem seçimi" left Ayarlar) */
    fprintf(f, "%-34s start: shown=%d check=%d pend=%d(t%u) real=%d | upd: shown=%d check=%d pend=%d(t%u) real=%d"
               " | cmd_done=%u issued=%u queued=%d\n", what,
            ui_autostart(), (int)SendMessageW(ctl(ID_T_START)->hwnd, BM_GETCHECK, 0, 0), g_pend_start.on,
            g_pend_start.ticket, autostart_real(),
            ui_autoupd(), (int)SendMessageW(ctl(ID_T_UPD)->hwnd, BM_GETCHECK, 0, 0), g_pend_upd.on,
            g_pend_upd.ticket, g_auto_update != 0, st.cmd_done, g_pv_ticket, g_pv_n);
}

static int preview_sim_pend(const char *out) {
    FILE *f = fopen(out, "wb");
    unsigned t1, t2;
    if (!f) return 4;
    SetTimer(g_wnd, TIMER_PV, 100, NULL);
    show_page(PG_SETTINGS);            /* the switches are there; a click from another page runs nothing */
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
    do_click(ID_T_UPD);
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
        { "DOWN,DOWN,DOWN,DOWN,ENTER", 0 }, { "DOWN,DOWN,DOWN,DOWN,DOWN,ENTER", 0 },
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
        fprintf(f, "%-32s filter=%-3s command=%-5d%-14s menu still open after the keys=%d\n", runs[i].keys,
                runs[i].nofilter ? "off" : "on", g_pv_menu_cmd,
                g_pv_menu_cmd == IDM_EXIT ? " (exit)" : g_pv_menu_cmd == IDM_PAUSE ? " (pause/resume)" :
                g_pv_menu_cmd == IDM_PAUSE_1H ? " (pause 1 h)" : g_pv_menu_cmd == IDM_SITECHECK ? " (site check)" :
                g_pv_menu_cmd == IDM_SHOW ? " (open)" : "",
                g_sm_still_open);
    }
    g_pv_menu_nofilter = 0;
    g_pv_menu_record = 0;
    return fclose(f) == 0 ? 0 : 4;
}

/* --sim-report out.txt (U3h): the "Tanı raporu" window opened as the
 * "Göster" click opens it (rpt_show: its own modal loop); a thread timer then
 * runs, inside that loop, what can arrive meanwhile and logs after each step
 * how many report windows exist, whether the main window is enabled, its
 * page and how often the report was brought forward: the report's own DPI
 * changes (144, 192, back to 96; its scale, font height, client size and two
 * controls), a tray click, a second start / the tray's "Aç" (ui_show), the
 * tray menu's "Bir siteyi kontrol et…", the real tray menu over the disabled
 * main window closed with Esc, a second report, an exit request. Then the
 * modal loop's return. The "monitor" is 96 dpi, the work area 3840x2160. */
static FILE *g_sr_f;

static BOOL CALLBACK sr_count(HWND w, LPARAM lp) {
    wchar_t cls[40];
    if (GetClassNameW(w, cls, 40) && !wcscmp(cls, L"TurkishDPI_preview_report")) (*(int *)lp)++;
    return TRUE;
}

static void sr_line(const char *what) {
    int n = 0;
    EnumThreadWindows(GetCurrentThreadId(), sr_count, (LPARAM)&n);
    fprintf(g_sr_f, "%-40s reports=%d main_enabled=%d page=%d fronted=%u\n", what, n, IsWindowEnabled(g_wnd) != 0,
            g_page, g_rpt_fronted);
}

static void sr_geom(const char *what) {
    LOGFONTW lf;
    RECT cr, er, br;
    HWND b = GetDlgItem(g_rpt_wnd, IDCANCEL);
    ZeroMemory(&lf, sizeof(lf));
    GetObjectW(g_rpt_font, sizeof(lf), &lf);
    GetClientRect(g_rpt_wnd, &cr);
    GetWindowRect(g_rpt_edit, &er);
    MapWindowPoints(NULL, g_rpt_wnd, (POINT *)&er, 2);
    GetWindowRect(b, &br);
    MapWindowPoints(NULL, g_rpt_wnd, (POINT *)&br, 2);
    fprintf(g_sr_f, "%-40s scale=%.2f font=%ld client=%ldx%ld edit=%ld,%ld %ldx%ld close=%ld,%ld %ldx%ld\n", what,
            g_rpt_scale, -lf.lfHeight, cr.right, cr.bottom, er.left, er.top, er.right - er.left, er.bottom - er.top,
            br.left, br.top, br.right - br.left, br.bottom - br.top);
}

static void CALLBACK sr_timer(HWND h, UINT msg, UINT_PTR id, DWORD t) {
    static const UINT dpis[] = { 144, 192, 96 };
    RECT r;
    UINT was = 96;
    int shown;
    (void)h; (void)msg; (void)t;
    KillTimer(NULL, id);
    if (!g_rpt_wnd) return;
    sr_line("report open (modal loop)");
    sr_geom("report at 96 dpi");
    for (size_t i = 0; i < sizeof(dpis) / sizeof(dpis[0]); i++) {
        RECT sug;
        char what[40];
        GetWindowRect(g_rpt_wnd, &r);
        g_sim_dpi = dpis[i];
        sug.left = r.left;               /* what Windows suggests: the old size times the DPI ratio */
        sug.top = r.top;
        sug.right = r.left + MulDiv(r.right - r.left, (int)dpis[i], (int)was);
        sug.bottom = r.top + MulDiv(r.bottom - r.top, (int)dpis[i], (int)was);
        SendMessageW(g_rpt_wnd, WM_DPICHANGED, MAKEWPARAM(dpis[i], dpis[i]), (LPARAM)&sug);
        was = dpis[i];
        _snprintf(what, sizeof(what) - 1, "report WM_DPICHANGED %u", dpis[i]);
        what[sizeof(what) - 1] = 0;
        sr_geom(what);
    }
    ui_tray_toggle(TRAY_EV_LBUTTONUP);
    sr_line("tray click");
    ui_show();
    sr_line("second start / tray Aç (ui_show)");
    command(IDM_SITECHECK);
    sr_line("tray menu: Bir siteyi kontrol et");
    GetWindowRect(g_wnd, &r);
    g_pv_menu_record = 1;
    g_pv_menu_cmd = 0;
    g_sm_still_open = 0;
    g_sm_keys = "ESC";
    SetTimer(NULL, 0, 150, sm_timer);
    tray_menu_at(r.left + 60, r.top + 300);   /* returns when the menu closes */
    shown = g_sm_keys == NULL || !*g_sm_keys;   /* the Esc was typed into an open menu */
    g_sm_keys = NULL;                    /* never opened: the timer stops itself */
    g_pv_menu_record = 0;
    fprintf(g_sr_f, "tray menu over the modal report: shown=%d command=%d\n", shown, g_pv_menu_cmd);
    sr_line("tray menu closed with Esc");
    {
        wchar_t *tx = preview_report_text();
        if (tx) {
            rpt_show(tx);                /* WM_REPORT's path: the open one only gets the text */
            HeapFree(GetProcessHeap(), 0, tx);
        }
    }
    sr_line("second report (WM_REPORT)");
    command(IDM_EXIT);
    sr_line("exit request");
}

/* B2 (after the report's own loop): a confirmation box owned by the main
 * window; inside its loop a WM_REPORT arrives (stage 0), is looked at
 * (stage 1) and the box is answered. Then the held report is looked at and
 * closed (sr_held_timer). */
static int g_sr_stage, g_sr_done;

static BOOL CALLBACK sr_find_box(HWND w, LPARAM lp) {
    wchar_t cls[16];
    if (GetClassNameW(w, cls, 16) && !wcscmp(cls, L"#32770") && IsWindowVisible(w)) { *(HWND *)lp = w; return FALSE; }
    return TRUE;
}

static void CALLBACK sr_box_timer(HWND h, UINT msg, UINT_PTR id, DWORD t) {
    HWND box = NULL;
    (void)h; (void)msg; (void)t;
    EnumThreadWindows(GetCurrentThreadId(), sr_find_box, (LPARAM)&box);
    if (!box) return;                    /* not shown yet */
    if (g_sr_stage++ == 0) {
        PostMessageW(g_wnd, WM_REPORT, 0, 0);
        return;
    }
    KillTimer(NULL, id);
    sr_line("report arrived while a box is open");
    PostMessageW(box, WM_COMMAND, IDNO, 0);           /* "Hayır" */
}

static void CALLBACK sr_held_timer(HWND h, UINT msg, UINT_PTR id, DWORD t) {
    (void)h; (void)msg; (void)t;
    KillTimer(NULL, id);
    sr_line("held report after the box");
    if (g_rpt_wnd) rpt_close(g_rpt_wnd);
    g_sr_done = 1;
}

static void sr_box_case(void);

static int preview_sim_report(const char *out) {
    if (g_force_scale > 0) return 2;     /* the report's DPI change needs an unpinned scale */
    g_sr_f = fopen(out, "wb");
    if (!g_sr_f) return 4;
    if (!g_force_wa_w) { g_force_wa_w = 3840; g_force_wa_h = 2160; }
    g_sim_dpi = 96;
    ui_show();
    refit_window(0, 0, 0);
    pump();
    sr_line("before");
    sr_box_case();
    SetTimer(NULL, 0, 200, sr_timer);
    preview_report();                    /* returns when the report window is gone */
    sr_line("modal loop returned");
    return fclose(g_sr_f) == 0 ? 0 : 4;
}

/* B2: a report (WM_REPORT) that arrives while a confirmation box is open
 * waits; it opens once the box is closed, and closing it leaves the main
 * window enabled (run before the exit request above destroys the window) */
static void sr_box_case(void) {
    g_sr_feed = 1;
    g_sr_stage = 0;
    g_sr_done = 0;
    SetTimer(NULL, 0, 150, sr_box_timer);
    MessageBoxW(g_wnd, L"Önizleme: onay kutusu", L"TurkishDPI", MB_YESNO);
    sr_line("confirmation box closed");
    SetTimer(NULL, 0, 3 * TIMER_RPT_HELD_MS, sr_held_timer);
    while (!g_sr_done) {
        MSG m;
        if (GetMessageW(&m, NULL, 0, 0) <= 0) break;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    g_sr_feed = 0;
    sr_line("held report closed");
}

/* --sim-tray out.txt (U3e): the scenario's tray menu as the shell would get
 * it (the HMENU tray_menu_at builds, read back: label, command, default,
 * grayed, separators) and its tooltip. No menu is shown. */
static int preview_sim_tray(const char *out) {
    FILE *f = fopen(out, "wb");
    HMENU m = CreatePopupMenu();
    ui_state_t st;
    wchar_t tip[128];
    char a[600];
    int n;
    if (!f || !m) {
        if (f) fclose(f);
        if (m) DestroyMenu(m);
        return 4;
    }
    tray_menu_fill(m);
    n = GetMenuItemCount(m);
    for (int i = 0; i < n; i++) {
        MENUITEMINFOW mi;
        wchar_t label[TRAY_LABEL];
        ZeroMemory(&mi, sizeof(mi));
        mi.cbSize = sizeof(mi);
        mi.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_STRING;
        mi.dwTypeData = label;
        mi.cch = TRAY_LABEL;
        label[0] = 0;
        if (!GetMenuItemInfoW(m, (UINT)i, TRUE, &mi)) continue;
        if (mi.fType & MFT_SEPARATOR) { fprintf(f, "  ----\n"); continue; }
        fprintf(f, "  %-28s id=%-5u%s%s\n", u8(label, a, 600), mi.wID, (mi.fState & MFS_DEFAULT) ? " default" : "",
                (mi.fState & MFS_GRAYED) ? " grayed" : "");
    }
    DestroyMenu(m);
    snapshot(&st);
    tray_tip(&st, tip, 128);
    fprintf(f, "tooltip: %s\n", u8(tip, a, 600));
    fprintf(f, "resume item: %s\n", g_menu_resume ? "Devam et" : "-");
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

/* every box not answered yet gets "Evet" (B3: boxes may be nested) */
static int g_pg_boxes;
static HWND g_pg_answered[4];

static BOOL CALLBACK pg_find_new_box(HWND w, LPARAM lp) {
    wchar_t cls[16];
    if (!GetClassNameW(w, cls, 16) || wcscmp(cls, L"#32770") || !IsWindowVisible(w)) return TRUE;
    for (int i = 0; i < 4; i++)
        if (g_pg_answered[i] == w) return TRUE;
    *(HWND *)lp = w;
    return FALSE;
}

static void CALLBACK pg_yes_timer(HWND h, UINT msg, UINT_PTR id, DWORD t) {
    HWND box = NULL;
    (void)h; (void)msg; (void)id; (void)t;
    EnumThreadWindows(GetCurrentThreadId(), pg_find_new_box, (LPARAM)&box);
    if (!box) return;
    g_pg_answered[g_pg_boxes++ & 3] = box;
    PostMessageW(box, WM_COMMAND, IDYES, 0);          /* "Evet" */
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
        UINT_PTR tm;
        g_pg_seen = g_pg_rgn = g_pg_hit = g_pg_vis = 0;
        tm = SetTimer(NULL, 0, 200, pg_timer);
        GetClientRect(sw, &r);
        if (i == 0) {
            PostMessageW(sw, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(r.right / 2, r.bottom / 2));
            PostMessageW(sw, WM_LBUTTONUP, 0, MAKELPARAM(r.right / 2, r.bottom / 2));
        } else {
            SendMessageW(sw, BM_CLICK, 0, 0);
        }
        sim_wait(1500);                               /* the posted click, the box, the timer's answer */
        KillTimer(NULL, tm);                          /* no box (protection off): it must not answer a later one */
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
    /* B3: two quick clicks (both queued before the first box opens), every
     * box answered "Evet": one box only, protection ends off */
    g_payment_shown = 1;
    update_controls();
    g_pg_boxes = 0;
    ZeroMemory(g_pg_answered, sizeof(g_pg_answered));
    {
        UINT_PTR tm = SetTimer(NULL, 0, 200, pg_yes_timer);
        SendMessageW(sw, BM_CLICK, 0, 0);
        SendMessageW(sw, BM_CLICK, 0, 0);
        sim_wait(2500);
        KillTimer(NULL, tm);
    }
    fprintf(f, "%-30s boxes=%d switch=%d\n", "two queued clicks, Evet", g_pg_boxes,
            (int)SendMessageW(sw, BM_GETCHECK, 0, 0));
    g_pv_paygate = 0;
    return fclose(f) == 0 ? 0 : 4;
}

/* --sim-motion out.txt: the motion clock in a real (shown) window: the
 * payment switch's knob after a click (sampled while it slides), a click
 * then the window hidden mid-slide, a click with reduced motion, the busy
 * spinner's repaints in one second, the spinner after spin-max, a minimise
 * while it spins; then every home transition of V3-SPEC section 8 (which
 * animations start, the glyph's ring colour at the start and at the end
 * against the target, how long until nothing moves, the timer afterwards)
 * and the page crossfade. Logs the knob value, whether it runs, the timer,
 * repaints. */
static void sm_line(FILE *f, const char *what, motion_ms_t t0) {
    motion_ms_t now = now_ms();
    int i = knob_index(ID_T_PAY);
    fprintf(f, "%-34s t=%4d ms knob=%.4f running=%d timer=%d visible=%d\n", what, (int)(now - t0),
            motion_value(&g_knob[i], now), g_knob[i].running, g_motion_timer, view_visible());
}

static int sm_any(void) {
    return g_ga.kind != GA_NONE || g_ta.on || g_na.phase != NA_NONE || g_xf.on;
}

static void sm_set(const char *scn, int scan_pos) {
    EnterCriticalSection(&g_lock);
    preview_fill(scn);
    if (scan_pos) g_ui.scan_pos = scan_pos;
    LeaveCriticalSection(&g_lock);
}

/* waits until nothing moves (at most 3 s); the time it took, -1 never */
static int sm_settle(motion_ms_t t0) {
    while (now_ms() - t0 < 3000) {
        if (!sm_any()) return (int)(now_ms() - t0);
        sim_wait(4);
    }
    return -1;
}

/* home goes from scenario `from` to `to` (scan step to_pos if not 0) */
static void sm_trans(FILE *f, const char *label, const char *from, const char *to, int to_pos, int want_ms) {
    glyph_look_t l0, l1;
    motion_ms_t t0;
    int ms, ga, ta, na;
    sm_set(from, 0);
    update_controls();
    motion_stop_all();
    spinner_update();
    sim_wait(30);
    sm_set(to, to_pos);
    t0 = now_ms();
    update_controls();
    ga = g_ga.kind;
    ta = g_ta.on;
    na = g_na.phase;
    glyph_look(t0, &l0);
    ms = sm_settle(t0);
    sim_wait(40);
    glyph_look(now_ms(), &l1);
    fprintf(f, "%-30s glyph=%d text=%d notice=%d | ring start %06lx end %06lx want %06lx | settled after %d ms "
               "(expected %d) | timer=%d spinner=%d\n", label, ga, ta, na, (unsigned long)l0.ring,
            (unsigned long)l1.ring, (unsigned long)tone_color(g_gl_tone), ms, want_ms, g_motion_timer, g_spin_on);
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
    /* the busy spinner (home's indeterminate arc: the window repaints the glyph) */
    sm_set("scanning-indeterminate", 0);
    show_page(PG_HOME);
    ui_refresh();
    sim_wait(100);
    d0 = g_cnt_paint;
    t0 = now_ms();
    sim_wait(1000);
    fprintf(f, "4 spinner: %lu window repaints in %d ms (cap %d fps), timer=%d on=%d\n", g_cnt_paint - d0,
            (int)(now_ms() - t0), TOK_MOTION_FPS_SPIN_CAP, g_motion_timer, g_spin_on);
    g_spin_start -= TOK_MOTION_DURATION_SPIN_MAX;   /* as if it had run for spin-max */
    sim_wait(100);
    d0 = g_cnt_paint;
    sim_wait(500);
    fprintf(f, "5 after spin-max: still=%d timer=%d, %lu repaints in 500 ms\n", g_spin_still, g_motion_timer,
            g_cnt_paint - d0);
    show_page(PG_DETAILS);                        /* the arc disappears and comes back: it spins again */
    show_page(PG_HOME);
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
    d0 = g_cnt_paint;
    sim_wait(500);
    fprintf(f, "8d 500 ms later: on=%d timer=%d, %lu repaints\n", g_spin_on, g_motion_timer,
            g_cnt_paint - d0);
    g_force_reduced = 1;
    reduced_refresh();
    sim_wait(100);
    fprintf(f, "9 reduced motion while spinning: moving=%d timer=%d\n", spin_moving(now_ms()), g_motion_timer);

    /* home's transitions (V3-SPEC section 8), with motion on */
    g_force_reduced = 2;
    reduced_refresh();
    sm_trans(f, "10 scanning -> active", "scanning", "active", 0,
             TOK_MOTION_DURATION_RING_COMPLETE + TOK_MOTION_DURATION_STATUS + TOK_MOTION_DURATION_CHECK_IN);
    sm_trans(f, "11 scanning -> no method", "scanning", "error-no-method", 0, TOK_MOTION_DURATION_STATUS_SETTLE);
    sm_trans(f, "12 active -> partial", "active", "partial", 0, TOK_MOTION_DURATION_STATUS);
    sm_trans(f, "13 scanning 3/10 -> 4/10", "scanning", "scanning", 4, TOK_MOTION_DURATION_PROGRESS);
    sm_trans(f, "14 active -> new method", "active", "active-new-method", 0,
             TOK_MOTION_DURATION_TEXT_OUT + TOK_MOTION_DURATION_TEXT_IN);
    sm_trans(f, "15 notice in", "active", "payment-off", 0, TOK_MOTION_DURATION_NOTICE_IN);
    sm_trans(f, "16 notice out", "payment-off", "active", 0, TOK_MOTION_DURATION_NOTICE_OUT);
    sm_trans(f, "17 notice swap", "banner-proxy", "banner-update", 0,
             TOK_MOTION_DURATION_NOTICE_SWAP_OUT + TOK_MOTION_DURATION_NOTICE_SWAP_IN);
    sm_trans(f, "18 paused -> active", "paused", "active", 0, TOK_MOTION_DURATION_STATUS);
    /* the one-time note: held (timer), then at its end it fades */
    sm_set("updated", 0);
    update_controls();
    sm_settle(now_ms());
    fprintf(f, "19 updated note shown: hold timer=%d (hold %d ms)\n", g_note_timer, TOK_MOTION_DURATION_NOTE_HOLD);
    t0 = now_ms();
    SendMessageW(g_wnd, WM_TIMER, TIMER_NOTE, 0);   /* as if note-hold had passed */
    fprintf(f, "19 note-hold over: notice=%d out=%d ms, settled after %d ms (expected %d), dismissed=%d timer=%d\n",
            g_na.phase, g_na.out_ms, sm_settle(t0), TOK_MOTION_DURATION_NOTE_FADE, g_updated_dismissed,
            g_motion_timer);
    /* the hold does not run while nobody can see the note: hidden, it stops
     * (the note stays); shown again, it starts again */
    sm_set("updated", 0);
    update_controls();
    sm_settle(now_ms());
    {
        int before = g_note_timer, hid, dis_hid, shown;
        ShowWindow(g_wnd, SW_HIDE);
        hid = g_note_timer;
        SendMessageW(g_wnd, WM_TIMER, TIMER_NOTE, 0);   /* a hold timer that fired while hidden */
        dis_hid = g_updated_dismissed;
        ShowWindow(g_wnd, SW_SHOW);
        SendMessageW(g_wnd, WM_STATUS, 0, 0);
        shown = g_note_timer;
        fprintf(f, "19b note hold while hidden: timer %d -> hidden %d (dismissed %d) -> shown %d, dismissed=%d\n",
                before, hid, dis_hid, shown, g_updated_dismissed);
        ShowWindow(g_wnd, SW_MINIMIZE);
        hid = g_note_timer;
        ShowWindow(g_wnd, SW_RESTORE);
        fprintf(f, "19c note hold while minimised: timer=%d, restored timer=%d dismissed=%d\n", hid, g_note_timer,
                g_updated_dismissed);
    }
    /* "Hâlâ deneniyor…" after still-trying */
    sm_set("scanning-indeterminate", 0);
    update_controls();
    motion_stop_all();
    spinner_update();
    g_wait_since = GetTickCount64() - TOK_MOTION_DURATION_STILL_TRYING - 1000;
    t0 = now_ms();
    SendMessageW(g_wnd, WM_TIMER, TIMER_STILL, 0);
    {
        int ta = g_ta.on, ms = sm_settle(t0);
        char a[200];
        fprintf(f, "20 still-trying: text=%d settled after %d ms (expected %d), headline '%s', spinner=%d\n", ta, ms,
                TOK_MOTION_DURATION_TEXT_OUT + TOK_MOTION_DURATION_TEXT_IN, u8(g_hout.head, a, 200), g_spin_on);
    }
    /* the page crossfade there and back */
    sm_set("active", 0);
    update_controls();
    motion_stop_all();
    t0 = now_ms();
    nav_push(PG_DETAILS);
    {
        int on = g_xf.on, ms = sm_settle(t0);
        fprintf(f, "21 home -> Ayrıntılar: crossfade=%d settled after %d ms (expected %d) page=%d overlay=%d timer=%d\n",
                on, ms, TOK_MOTION_DURATION_PAGE, g_page, g_xf.ov != NULL, g_motion_timer);
    }
    t0 = now_ms();
    nav_back();
    {
        int on = g_xf.on, ms = sm_settle(t0);
        HWND fo = GetFocus();
        fprintf(f, "22 back: crossfade=%d settled after %d ms page=%d focus id=%d (opener %d) timer=%d\n", on, ms,
                g_page, fo ? GetDlgCtrlID(fo) : 0, ID_DETAILS, g_motion_timer);
    }
    /* a size or scale change during the crossfade ends it at once (its
     * pictures have the old size / scale); a theme change does the same
     * (theme_changed -> xf_end, not simulated: the palette comes from the system) */
    nav_push(PG_DETAILS);
    {
        int on = g_xf.on;
        RECT cr;
        GetClientRect(g_wnd, &cr);
        SendMessageW(g_wnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(cr.right, cr.bottom));
        fprintf(f, "22b size change mid-crossfade: crossfade %d -> %d overlay=%d page=%d\n", on, g_xf.on,
                g_xf.ov != NULL, g_page);
    }
    nav_back();
    {
        int on = g_xf.on;
        apply_scale(g_scale);
        fprintf(f, "22c scale change mid-crossfade: crossfade %d -> %d overlay=%d page=%d\n", on, g_xf.on,
                g_xf.ov != NULL, g_page);
    }
    /* reduced motion: every change at once */
    g_force_reduced = 1;
    reduced_refresh();
    sm_trans(f, "23 reduced: scanning -> active", "scanning", "active", 0, 0);
    t0 = now_ms();
    nav_push(PG_SETTINGS);
    fprintf(f, "24 reduced: page change crossfade=%d page=%d\n", g_xf.on, g_page);
    nav_back();
    g_force_reduced = keep_force;
    reduced_refresh();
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
    in.dns_forged = REPORT_TRI_YES;   /* as report_fill: block pages learned */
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
    in.ipv6 = REPORT_TRI_NO;
    in.managed_override = REPORT_TRI_NO;
    in.netkind_runs = 2;
    in.rescans_1h = 1;
    /* U3d: the engine's counters, as the preview's g_ui has them (buckets) */
    EnterCriticalSection(&g_lock);
    in.counters_known = g_ui.st_known;
    in.cnt_packets = g_ui.st_packets;
    in.cnt_https = g_ui.st_https;
    in.cnt_http = g_ui.st_http;
    in.cnt_dns = g_ui.st_dns;
    LeaveCriticalSection(&g_lock);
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
    static const char *pages[] = { "home", "details", "settings", "site", "mysites", "uninstall" };
    _Static_assert(sizeof(pages) / sizeof(pages[0]) == PG_COUNT, "a name per page");
    RECT w[NCTL + 1];
    int id[NCTL + 1], n = 0, found = 0;
    RECT cr;
    char a[600];
#define LX(v) ((double)(v) / g_scale)
    GetClientRect(g_wnd, &cr);
    for (int i = 0; i < NCTL; i++) {
        ctl_t *c = &g_ctl[i];
        RECT r;
        if (!c->hwnd || !IsWindowVisible(c->hwnd)) continue;
        GetWindowRect(c->hwnd, &r);
        MapWindowPoints(NULL, g_wnd, (POINT *)&r, 2);
        if (ctl_scrolls(c) && c->clip_known && !c->clip_full) {
            /* Ayrıntılar' content: only the part in view is on screen (its region) */
            if (IsRectEmpty(&c->clip)) continue;
            r.right = r.left + c->clip.right;
            r.bottom = r.top + c->clip.bottom;
            r.left += c->clip.left;
            r.top += c->clip.top;
        }
        w[n] = r;
        id[n++] = c->id;
    }
    if (g_edit && IsWindowVisible(g_edit)) {
        GetWindowRect(g_edit, &w[n]);
        MapWindowPoints(NULL, g_wnd, (POINT *)&w[n], 2);
        id[n++] = 100;
    }
    for (int i = 0; i < g_lr_n; i++, found++)
        fprintf(f, "%s %s %s %.2f text %-12s at %.0f,%.0f %.0fx%.0f needs %.0fx%.0f: \"%s\"\n", scenario, pages[g_page],
                theme, g_scale, ctl_name(g_lr[i].ctl), LX(g_lr[i].r.left), LX(g_lr[i].r.top),
                LX(g_lr[i].r.right - g_lr[i].r.left), LX(g_lr[i].r.bottom - g_lr[i].r.top), LX(g_lr[i].need_w),
                LX(g_lr[i].need_h), u8(g_lr[i].s, a, 600));
    for (int i = 0; i < n; i++) {
        RECT ri = w[i], rj, x;
        if (ri.left < 0 || ri.top < 0 || ri.right > cr.right || ri.bottom > cr.bottom) {
            fprintf(f, "%s %s %s %.2f outside %s at %.0f,%.0f %.0fx%.0f (client %.0fx%.0f)\n", scenario, pages[g_page],
                    theme, g_scale, ctl_name(id[i]), LX(ri.left), LX(ri.top), LX(ri.right - ri.left),
                    LX(ri.bottom - ri.top), LX(cr.right), LX(cr.bottom));
            found++;
        }
        for (int j = i + 1; j < n; j++) {
            rj = w[j];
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

/* "--workarea WxH": two decimal numbers of 1..6 digits joined by 'x', nothing
 * else (no sign, no spaces). Hand-parsed so the scanf family is not linked. */
static int parse_wxh(const char *s, int *w, int *h) {
    int v[2] = { 0, 0 };
    for (int k = 0; k < 2; k++) {
        int n = 0;
        if (k == 1 && *s++ != 'x') return 0;
        while (*s >= '0' && *s <= '9') {
            if (++n > 6) return 0;
            v[k] = v[k] * 10 + (*s++ - '0');
        }
        if (!n) return 0;
    }
    if (*s) return 0;
    *w = v[0];
    *h = v[1];
    return 1;
}

/* --page / --from's page names; "status" is home's 2.x name; -1 unknown */
static int page_by_name(const char *p) {
    if (!strcmp(p, "home") || !strcmp(p, "status")) return PG_HOME;
    if (!strcmp(p, "details")) return PG_DETAILS;
    if (!strcmp(p, "settings")) return PG_SETTINGS;
    if (!strcmp(p, "site")) return PG_SITE;
    if (!strcmp(p, "mysites")) return PG_MYSITES;       /* U3d */
    if (!strcmp(p, "uninstall")) return PG_UNINSTALL;   /* U3d */
    return -1;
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
        *page = page_by_name(part[1]);
        if (*page < 0) return 0;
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

/* --realize-report (H5): one line per stage - what exists (controls, mirrors,
 * fonts, GDI+ started, gdiplus.dll mapped), the loaded modules, GDI / USER
 * objects, private bytes and working set, and the time since the preview's
 * start (QueryPerformanceCounter) and since the process was created. A
 * preview measurement: the real --tray start also runs the controller. psapi
 * is not linked: kernel32's K32* entry points, resolved at run time. */
static LARGE_INTEGER g_pv_t0;          /* ui_preview_main's start */

static void realize_report(const char *stage) {
    typedef BOOL (WINAPI *enum_fn)(HANDLE, HMODULE *, DWORD, LPDWORD);
    typedef BOOL (WINAPI *mem_fn)(HANDLE, PROCESS_MEMORY_COUNTERS_EX *, DWORD);
    typedef void (WINAPI *ft_fn)(LPFILETIME);
    typedef DWORD (WINAPI *gui_fn)(HANDLE, DWORD);
    HMODULE k = GetModuleHandleW(L"kernel32.dll"), u = GetModuleHandleW(L"user32.dll");
    gui_fn gr = u ? (gui_fn)(void *)GetProcAddress(u, "GetGuiResources") : NULL;   /* (the exe's imports unchanged) */
    enum_fn em = k ? (enum_fn)(void *)GetProcAddress(k, "K32EnumProcessModules") : NULL;
    mem_fn mi = k ? (mem_fn)(void *)GetProcAddress(k, "K32GetProcessMemoryInfo") : NULL;
    ft_fn precise = k ? (ft_fn)(void *)GetProcAddress(k, "GetSystemTimePreciseAsFileTime") : NULL;
    HMODULE one;
    DWORD need = 0;
    PROCESS_MEMORY_COUNTERS_EX pm;
    LARGE_INTEGER f, now;
    FILETIME cr, ex, kt, ut, nf;
    double t_main, t_proc = -1.0;
    int nctl = 0, nmir = 0, nfont = 0;
    for (int i = 0; i < NCTL; i++) nctl += g_ctl[i].hwnd != NULL;
    for (int i = 0; i < A_COUNT; i++) nmir += g_a11y[i] != NULL;
    nfont = (f_display != NULL) + (f_title != NULL) + (f_body != NULL) + (f_caption != NULL) + (f_label != NULL) +
            (f_button != NULL);
    ZeroMemory(&pm, sizeof(pm));
    pm.cb = sizeof(pm);
    if (!mi || !mi(GetCurrentProcess(), &pm, sizeof(pm))) ZeroMemory(&pm, sizeof(pm));
    if (!em || !em(GetCurrentProcess(), &one, sizeof(one), &need)) need = 0;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&now);
    t_main = f.QuadPart ? (double)(now.QuadPart - g_pv_t0.QuadPart) * 1000.0 / (double)f.QuadPart : -1.0;
    if (GetProcessTimes(GetCurrentProcess(), &cr, &ex, &kt, &ut)) {
        ULARGE_INTEGER a, b;
        if (precise) precise(&nf);
        else GetSystemTimeAsFileTime(&nf);
        a.LowPart = cr.dwLowDateTime; a.HighPart = cr.dwHighDateTime;
        b.LowPart = nf.dwLowDateTime; b.HighPart = nf.dwHighDateTime;
        if (b.QuadPart >= a.QuadPart) t_proc = (double)(b.QuadPart - a.QuadPart) / 10000.0;
    }
    printf("realize-report stage=%s lazy=%d realized=%d gdiplus_started=%d gdiplus_dll=%d controls=%d mirrors=%d "
           "edit=%d tip=%d fonts=%d modules=%lu gdi_objects=%lu user_objects=%lu private_kb=%lu ws_kb=%lu "
           "t_main_ms=%.2f t_proc_ms=%.2f\n",
           stage, g_lazy, g_realized, g_gdip_state > 0, GetModuleHandleW(L"gdiplus.dll") != NULL, nctl, nmir,
           g_edit != NULL, g_tip != NULL, nfont, (unsigned long)(need / sizeof(HMODULE)),
           (unsigned long)(gr ? gr(GetCurrentProcess(), GR_GDIOBJECTS) : 0),
           (unsigned long)(gr ? gr(GetCurrentProcess(), GR_USEROBJECTS) : 0),
           (unsigned long)(pm.PrivateUsage / 1024), (unsigned long)(pm.WorkingSetSize / 1024), t_main, t_proc);
    fflush(stdout);
}

/* --tree out.txt (H5, with --shot): the window's children in z- (reading)
 * order as the Win32 UI Automation proxy finds them - class, id, text,
 * visible, enabled, rectangle, window region - and the focused child: a lazy
 * build must give the same tree as one made in WM_CREATE. UTF-8. */
static int child_tree(const char *out) {
    FILE *f = fopen(out, "wb");
    HWND c, fh = GetFocus();
    char a[600];
    if (!f) return 0;
    /* direct children in z-order (FindWindowExW: already imported) */
    for (c = FindWindowExW(g_wnd, NULL, NULL, NULL); c; c = FindWindowExW(g_wnd, c, NULL, NULL)) {
        wchar_t cls[64], t[300];
        RECT r;
        HRGN rg = CreateRectRgn(0, 0, 0, 0);
        int rt = rg ? GetWindowRgn(c, rg) : ERROR;
        if (rg) DeleteObject(rg);
        if (!GetClassNameW(c, cls, 64)) cls[0] = 0;
        t[0] = 0;
        GetWindowTextW(c, t, 300);
        GetWindowRect(c, &r);
        MapWindowPoints(NULL, g_wnd, (POINT *)&r, 2);
        fprintf(f, "%-8ls id=%-4d vis=%d en=%d rect=%ld,%ld,%ld,%ld rgn=%d%s text='%s'\n", cls, GetDlgCtrlID(c),
                IsWindowVisible(c) != 0, IsWindowEnabled(c) != 0, r.left, r.top, r.right, r.bottom, rt,
                c == fh ? " FOCUS" : "", u8(t, a, 600));
    }
    return fclose(f) == 0;
}

/* --lazy (H5): ui_init has left the content out, as a --tray start does. The
 * mock controller now publishes as the real one would before anybody opens
 * the window: its first state (preview_fill "starting", set by the caller
 * before ui_init), a refresh, the scenario's state (a state change), a
 * refresh, the theme the scenario asks for (a theme broadcast) and the page
 * (a page request). The caller then builds the content as the first show
 * does (ui_realize): the picture must be the one the window shows when it
 * existed all along. */
static void preview_lazy(const char *scenario, int page, int theme, int report) {
    if (report) realize_report("tray");
    ui_refresh();
    pump();
    EnterCriticalSection(&g_lock);
    preview_fill(scenario);
    g_ui.cmd_done = g_pv_ticket;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
    pump();
    if (g_force_theme != theme) {
        g_force_theme = theme;
        SendMessageW(g_wnd, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
    }
    show_page(page);
    pump();
    if (report) realize_report("fed");
}

/* Exit codes: 0 ok, 2 bad arguments/scenario (--layout-report: findings), 3 window failed, 4 capture failed. */
int ui_preview_main(int argc, char **argv) {
    const char *scenario, *shot = NULL, *churn_out = NULL, *sim_dpi = NULL, *sim_focus = NULL;
    const char *sim_keys = NULL, *sim_keys_out = NULL, *sim_pend = NULL, *sim_hc = NULL, *sim_menu = NULL, *sim_paygate = NULL;
    const char *sim_motion = NULL, *sim_tray = NULL, *sim_report = NULL;
    int page = PG_HOME, churn = 0, churn_hidden = 0, hc_arg = 0, unthemed = 0, report = 0;
    int theme = 1, layout_report = 0, from_page = -1, from_theme = -1, lazy = 0, realize_rep = 0;
    float from_scale = 0.0f;
    char from[64] = "";
    const char *race = NULL, *tree = NULL;
    const char *theme_name = "dark";
    MSG m;

    QueryPerformanceCounter(&g_pv_t0);
    if (argc < 3 || argv[2][0] == '-') return 2;
    scenario = argv[2];
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--scale") && i + 1 < argc) {
            g_force_scale = (float)atof(argv[++i]);
            if (g_force_scale < 0.5f || g_force_scale > 4.0f) return 2;
        } else if (!strcmp(argv[i], "--page") && i + 1 < argc) {
            page = page_by_name(argv[++i]);
            if (page < 0) return 2;
        } else if (!strcmp(argv[i], "--shot") && i + 1 < argc) {
            shot = argv[++i];
        } else if (!strcmp(argv[i], "--focus") && i + 1 < argc) {
            g_preview_focus = ID_BACK + atoi(argv[++i]);   /* index into g_ctl ids */
            if (!ctl(g_preview_focus)) return 2;
        } else if (!strcmp(argv[i], "--churn") && i + 2 < argc) {
            churn = atoi(argv[++i]);
            churn_out = argv[++i];
        } else if (!strcmp(argv[i], "--workarea") && i + 1 < argc) {
            if (!parse_wxh(argv[++i], &g_force_wa_w, &g_force_wa_h) || g_force_wa_w < 200 || g_force_wa_h < 200)
                return 2;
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
            g_preview_press = ID_BACK + atoi(argv[++i]);
            if (!ctl(g_preview_press)) return 2;
        } else if (!strcmp(argv[i], "--hc") && i + 1 < argc) {
            const char *v = argv[++i];
            hc_arg = !strcmp(v, "black") ? 1 : !strcmp(v, "white") ? 2 : !strcmp(v, "system") ? 3 : 0;
            if (!hc_arg) return 2;
        } else if (!strcmp(argv[i], "--sim-menu") && i + 1 < argc) {
            sim_menu = argv[++i];
        } else if (!strcmp(argv[i], "--sim-report") && i + 1 < argc) {
            sim_report = argv[++i];
        } else if (!strcmp(argv[i], "--sim-tray") && i + 1 < argc) {
            sim_tray = argv[++i];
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
        } else if (!strcmp(argv[i], "--lazy")) {
            lazy = 1;                   /* H5: built on first show, after the mock state was fed */
        } else if (!strcmp(argv[i], "--realize-report")) {
            realize_rep = 1;
        } else if (!strcmp(argv[i], "--realize-delay") && i + 1 < argc) {
            const char *v = argv[++i];
            char *e = NULL;
            long ms = strtol(v, &e, 10);
            if (!e || *e || e == v || ms < 1 || ms > 10000) return 2;
            g_pv_realize_delay = (DWORD)ms;
        } else if (!strcmp(argv[i], "--tree") && i + 1 < argc) {
            tree = argv[++i];
        } else if (!strcmp(argv[i], "--scroll") && i + 1 < argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "end")) {
                g_pv_scroll = -2;
            } else {
                char *e = NULL;
                long sv = strtol(v, &e, 10);
                if (!e || *e || e == v || sv < 0 || sv > 100000) return 2;
                g_pv_scroll = (int)sv;
            }
        } else if (!strcmp(argv[i], "--wheel-lines") && i + 1 < argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "page")) {
                g_pv_wheel_lines = -1;
            } else {
                char *e = NULL;
                long wl = strtol(v, &e, 10);
                if (!e || *e || e == v || wl < 1 || wl > 100) return 2;
                g_pv_wheel_lines = (int)wl;
            }
        } else {
            return 2;
        }
    }
    if ((from[0] || race) && !shot) return 2;   /* --from / --race only make sense for a shot */
    if (lazy && from[0]) return 2;              /* --from has its own order of events */
    if (g_pv_realize_delay && !lazy) return 2;  /* only the first show of a lazy window is slowed */
    if (realize_rep && (shot || layout_report)) return 2;
    if (tree && (!shot || race || report)) return 2;   /* the plain shot path only */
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
        pv_site_field();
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
        pv_scroll_apply();
        UpdateWindow(g_wnd);
        return preview_capture(g_wnd, shot) ? 0 : 4;
    }
    if (lazy) {
        /* H5: the controller's first state and the other theme until the
         * window is fed (preview_lazy) */
        preview_fill("starting");
        if (theme) g_force_theme = theme == 1 ? 2 : 1;
        g_lazy = 1;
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
    if (realize_rep) {
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        if ((out == NULL || out == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS))
            freopen("CONOUT$", "w", stdout);
    }
    if (!ui_init(GetModuleHandleW(NULL))) return 3;
    if (lazy) {
        preview_lazy(scenario, page, theme, realize_rep);
        if (sim_tray) {
            /* the tray's menu and tooltip without the content; exit 5 if
             * anything on the tray's path built it */
            int r = preview_sim_tray(sim_tray);
            return r ? r : g_realized ? 5 : 0;
        }
        if (!ui_realize(1)) return 3;
    } else {
        show_page(page);
    }
    if (realize_rep) {                  /* the content exists (built now or in WM_CREATE): its cost */
        realize_report("realized");
        return 0;
    }
    if (layout_report) {
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        int found;
        if ((out == NULL || out == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS))
            freopen("CONOUT$", "w", stdout);
        ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
        update_controls();
        pv_scroll_apply();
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
    if (sim_tray) return preview_sim_tray(sim_tray);
    if (sim_report) return preview_sim_report(sim_report);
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
        pv_scroll_apply();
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
        pv_scroll_apply();
        UpdateWindow(g_wnd);
        if (!preview_capture(g_wnd, shot)) return 4;
        return !tree || child_tree(tree) ? 0 : 4;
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
