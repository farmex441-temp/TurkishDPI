/*
 * Manual accessibility check: walks the TurkishDPI window with native UI
 * Automation (the API Narrator and NVDA use) and prints what a screen reader
 * gets. Needs the same integrity level as the app (run it elevated).
 *
 *   uia_probe dump                  list every element on the visible page
 *   uia_probe invoke <name-prefix> [button]
 *                                   press / toggle / select the first visible match;
 *                                   with the optional word "button" only elements that
 *                                   can be invoked, toggled or selected count (a status
 *                                   text that starts with the same words is skipped)
 *   uia_probe focus                 name of the element with keyboard focus (with --class:
 *                                   only if that window is in front, else "focus is elsewhere")
 *   uia_probe tray                  where the shell shows our notification icon
 *   uia_probe listen <ms>           prints the focus, property (name, toggle state,
 *                                   selection, enabled) and notification events of the
 *                                   window for <ms> milliseconds
 *
 * Added for tools/e2e_v30.ps1 (3.0.0 window; all optional):
 *   uia_probe invoke-id <id>        as invoke, the element whose automation id (a Win32
 *                                   control's id) is <id>
 *   uia_probe setfocus-id <id>      UI Automation SetFocus on that element
 *   uia_probe text-id <id>          its name, help text and whole value (no length limit:
 *                                   the diagnostic report's edit box)
 *   uia_probe wait <prefix> <ms>    waits until a visible element whose name starts with
 *                                   <prefix> exists (rc 0) or <ms> passed (rc 8)
 *   uia_probe wait-id <id> <ms>     the same for an automation id
 *   uia_probe gone-id <id> <ms>     waits until no visible element has that id
 *   uia_probe keys K,K,...          real key presses (SendInput) into the window: it is
 *                                   brought to the front first and every key is sent only
 *                                   while it is still the foreground window (rc 9 when it
 *                                   is not); after each key the focused element is printed.
 *                                   Keys: TAB STAB ENTER SPACE ESC BKSP ALTLEFT CTRLK
 *                                   CTRLCOMMA CTRLA F5 UP DOWN LEFT RIGHT HOME END PGUP
 *                                   PGDN WAIT (one second) T=text (types the text)
 *                                   ALTSPACE (the window's system menu: lets the menu
 *                                   commands below be tried on a --ui-preview window)
 *   uia_probe trayclick left|right|double
 *                                   a real mouse click (SendInput) on the centre of our
 *                                   notification icon; the pointer is put back afterwards
 *   uia_probe traytip               the name (= tooltip) the shell's notification area
 *                                   gives a button whose name starts with "TurkishDPI"
 *   uia_probe menu dump             the open popup menu (class #32768) of --pid
 *   uia_probe menu invoke <prefix>  UI Automation Invoke on its item
 *   uia_probe menu key <prefix>     Down arrow up to the item, then Enter (SendInput,
 *                                   only while the menu's process holds the foreground)
 *   uia_probe menu close            Esc into the menu (same foreground rule)
 *   uia_probe windows               top-level windows of --pid (class, visible, title)
 *
 * Options (before the command, all optional; without them the behaviour is the
 * old one):
 *   --class <name>   drive only a top-level window of this class. Without it the
 *                    real app (TurkishDPI_main) is tried first, then the
 *                    --ui-preview window. Use "--class TurkishDPI_preview" to be
 *                    sure a running real app is never touched.
 *   --pid <n>        only a window of this process (with or without --class): other
 *                    TurkishDPI windows (another build, a preview of another
 *                    checkout) are never found
 *   --verbose        dump/focus also print the automation id, enabled state,
 *                    keyboard focus, selection, value and live setting
 *   --key-delay <ms> pause after each key of "keys" (default 300)
 *   --tsv            every element line (dump, focus, keys, wait, invoke, menu dump) as
 *                    depth TAB type TAB automation id TAB name TAB flags TAB value (tabs
 *                    and line breaks in texts become spaces): for scripts
 *
 * Safety (e2e): on a TurkishDPI_main (or _preview) window the uninstall confirmation's "Kaldır"
 * (automation id 412) is never invoked, toggled or selected, and "keys" refuses
 * ENTER / SPACE while it has the focus (rc 10).
 *
 * Exit codes: 0 ok, 2 usage / no UI Automation, 3 window not found, 4 element not
 * found, 5 pattern call failed, 6 no invoke/toggle/select pattern, 7 tray icon or
 * tooltip not found, 8 timeout, 9 the window is not in the foreground, 10 refused.
 *
 * Build: x86_64-w64-mingw32-gcc -O1 -municode tests/uia_probe.c -lole32 -loleaut32 -luuid -o build/uia_probe.exe
 */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <uiautomationclient.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static IUIAutomation *g_uia;
static const wchar_t *g_class;     /* --class */
static DWORD g_pid;                /* --pid (0: any process) */
static int g_verbose;              /* --verbose */
static DWORD g_key_delay = 300;    /* --key-delay */

#define UN_OK_ID L"412"            /* src/app/uictl.h ID_UN_OK: never pressed by this probe */

static void out(const wchar_t *s) {
    char b[2048];
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, b, sizeof(b) - 1, NULL, NULL);
    if (n > 0) fputs(b, stdout);
}

/* any length (report text) */
static void out_long(const wchar_t *s) {
    int n;
    char *b;
    if (!s || !s[0]) return;
    n = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return;
    b = (char *)malloc((size_t)n);
    if (!b) return;
    if (WideCharToMultiByte(CP_UTF8, 0, s, -1, b, n, NULL, NULL) > 0) fputs(b, stdout);
    free(b);
}

static const wchar_t *type_name(CONTROLTYPEID t) {
    switch (t) {
    case UIA_ButtonControlTypeId: return L"Button";
    case UIA_CheckBoxControlTypeId: return L"CheckBox";
    case UIA_RadioButtonControlTypeId: return L"RadioButton";
    case UIA_EditControlTypeId: return L"Edit";
    case UIA_HyperlinkControlTypeId: return L"Hyperlink";
    case UIA_TextControlTypeId: return L"Text";
    case UIA_PaneControlTypeId: return L"Pane";
    case UIA_WindowControlTypeId: return L"Window";
    case UIA_GroupControlTypeId: return L"Group";
    case UIA_TabControlTypeId: return L"Tab";
    case UIA_TabItemControlTypeId: return L"TabItem";
    case UIA_ImageControlTypeId: return L"Image";
    case UIA_ProgressBarControlTypeId: return L"ProgressBar";
    case UIA_StatusBarControlTypeId: return L"StatusBar";
    case UIA_TitleBarControlTypeId: return L"TitleBar";
    case UIA_MenuBarControlTypeId: return L"MenuBar";
    case UIA_MenuControlTypeId: return L"Menu";
    case UIA_MenuItemControlTypeId: return L"MenuItem";
    case UIA_SeparatorControlTypeId: return L"Separator";
    case UIA_DocumentControlTypeId: return L"Document";
    case UIA_ScrollBarControlTypeId: return L"ScrollBar";
    case UIA_ListControlTypeId: return L"List";
    case UIA_ListItemControlTypeId: return L"ListItem";
    case UIA_ToolBarControlTypeId: return L"ToolBar";
    default: return L"Other";
    }
}

/* ---------- windows: by class and (with --pid) by process ---------- */
typedef struct {
    const wchar_t *cls;
    DWORD pid;
    int need_visible;
    HWND found;
} find_t;

static BOOL CALLBACK enum_top(HWND h, LPARAM lp) {
    find_t *f = (find_t *)lp;
    wchar_t c[128];
    DWORD p = 0;
    if (!GetClassNameW(h, c, 128) || wcscmp(c, f->cls)) return TRUE;
    GetWindowThreadProcessId(h, &p);
    if (f->pid && p != f->pid) return TRUE;
    if (f->need_visible && !IsWindowVisible(h)) return TRUE;
    f->found = h;
    return FALSE;
}

static HWND find_top(const wchar_t *cls, DWORD pid, int need_visible) {
    find_t f;
    f.cls = cls;
    f.pid = pid;
    f.need_visible = need_visible;
    f.found = NULL;
    EnumWindows(enum_top, (LPARAM)&f);
    return f.found;
}

static HWND target_window(void) {
    if (g_class) return find_top(g_class, g_pid, 0);
    {
        HWND h = find_top(L"TurkishDPI_main", g_pid, 0);
        if (!h) h = find_top(L"TurkishDPI_preview", g_pid, 0);   /* --ui-preview, no admin needed */
        return h;
    }
}

/* the app's window or its --ui-preview (so the guard below can be checked in the preview) */
static int is_main_class(HWND h) {
    wchar_t c[64];
    return h && GetClassNameW(h, c, 64) && (!wcscmp(c, L"TurkishDPI_main") || !wcscmp(c, L"TurkishDPI_preview"));
}

static IUIAutomationElement *elem_of(HWND h) {
    IUIAutomationElement *e = NULL;
    if (!h) return NULL;
    IUIAutomation_ElementFromHandle(g_uia, h, &e);
    return e;
}

static void describe_verbose(IUIAutomationElement *e) {
    BSTR aid = NULL;
    BOOL en = TRUE, has = FALSE;
    int live = 0;
    IUnknown *p = NULL;
    wchar_t b[64];
    VARIANT v;
    IUIAutomationElement_get_CurrentAutomationId(e, &aid);
    IUIAutomationElement_get_CurrentIsEnabled(e, &en);
    IUIAutomationElement_get_CurrentHasKeyboardFocus(e, &has);
    if (aid && aid[0]) { out(L" id="); out(aid); }
    out(en ? L"" : L" DISABLED");
    if (has) out(L" HASFOCUS");
    VariantInit(&v);
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPropertyValue(e, UIA_LiveSettingPropertyId, &v)) && v.vt == VT_I4)
        live = v.lVal;
    VariantClear(&v);
    if (live) { _snwprintf(b, 63, L" live=%d", live); b[63] = 0; out(b); }
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_SelectionItemPatternId, &p)) && p) {
        BOOL sel = FALSE;
        IUIAutomationSelectionItemPattern_get_CurrentIsSelected((IUIAutomationSelectionItemPattern *)p, &sel);
        out(sel ? L" [selected]" : L" [selectable]");
        IUnknown_Release(p);
        p = NULL;
    }
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_ValuePatternId, &p)) && p) {
        BSTR val = NULL;
        IUIAutomationValuePattern_get_CurrentValue((IUIAutomationValuePattern *)p, &val);
        out(L" [value='"); out(val ? val : L""); out(L"']");
        SysFreeString(val);
        IUnknown_Release(p);
        p = NULL;
    }

    SysFreeString(aid);
}

/* --tsv: s with tabs and line breaks turned into spaces (any length) */
static void out_clean(const wchar_t *s) {
    wchar_t b[512];
    int n = 0;
    for (; s && *s; s++) {
        b[n++] = (*s == L'\t' || *s == L'\r' || *s == L'\n') ? L' ' : *s;
        if (n == 511) { b[n] = 0; out(b); n = 0; }
    }
    b[n] = 0;
    out(b);
}

/* --tsv: depth TAB type TAB automation id TAB name TAB flags TAB value, one line
 * (flags: focusable offscreen disabled hasfocus invoke toggle=on|off|? selected) */
static void describe_tsv(IUIAutomationElement *e, int depth) {
    BSTR name = NULL, aid = NULL;
    CONTROLTYPEID t = 0;
    BOOL foc = FALSE, off = FALSE, en = TRUE, has = FALSE;
    IUnknown *p = NULL;
    wchar_t b[64];
    IUIAutomationElement_get_CurrentName(e, &name);
    IUIAutomationElement_get_CurrentAutomationId(e, &aid);
    IUIAutomationElement_get_CurrentControlType(e, &t);
    IUIAutomationElement_get_CurrentIsKeyboardFocusable(e, &foc);
    IUIAutomationElement_get_CurrentIsOffscreen(e, &off);
    IUIAutomationElement_get_CurrentIsEnabled(e, &en);
    IUIAutomationElement_get_CurrentHasKeyboardFocus(e, &has);
    _snwprintf(b, 63, L"%d\t%ls\t", depth, type_name(t));
    b[63] = 0;
    out(b);
    out_clean(aid);
    out(L"\t");
    out_clean(name);
    out(L"\t");
    if (foc) out(L"focusable ");
    if (off) out(L"offscreen ");
    if (!en) out(L"disabled ");
    if (has) out(L"hasfocus ");
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_InvokePatternId, &p)) && p) {
        out(L"invoke ");
        IUnknown_Release(p);
        p = NULL;
    }
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_TogglePatternId, &p)) && p) {
        enum ToggleState s = ToggleState_Indeterminate;
        IUIAutomationTogglePattern_get_CurrentToggleState((IUIAutomationTogglePattern *)p, &s);
        out(s == ToggleState_On ? L"toggle=on " : s == ToggleState_Off ? L"toggle=off " : L"toggle=? ");
        IUnknown_Release(p);
        p = NULL;
    }
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_SelectionItemPatternId, &p)) && p) {
        BOOL sel = FALSE;
        IUIAutomationSelectionItemPattern_get_CurrentIsSelected((IUIAutomationSelectionItemPattern *)p, &sel);
        if (sel) out(L"selected ");
        IUnknown_Release(p);
        p = NULL;
    }
    out(L"\t");
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_ValuePatternId, &p)) && p) {
        BSTR val = NULL;
        IUIAutomationValuePattern_get_CurrentValue((IUIAutomationValuePattern *)p, &val);
        out_clean(val);
        SysFreeString(val);
        IUnknown_Release(p);
    }
    out(L"\n");
    SysFreeString(name);
    SysFreeString(aid);
}

static int g_tsv;                  /* --tsv */

static void describe(IUIAutomationElement *e, int depth) {
    BSTR name = NULL, help = NULL;
    CONTROLTYPEID t = 0;
    BOOL foc = FALSE, off = FALSE;
    IUnknown *p = NULL;
    wchar_t line[1024];
    if (g_tsv) { describe_tsv(e, depth); return; }
    IUIAutomationElement_get_CurrentName(e, &name);
    IUIAutomationElement_get_CurrentHelpText(e, &help);
    IUIAutomationElement_get_CurrentControlType(e, &t);
    IUIAutomationElement_get_CurrentIsKeyboardFocusable(e, &foc);
    IUIAutomationElement_get_CurrentIsOffscreen(e, &off);
    _snwprintf(line, 1023, L"%*ls%ls name='%ls'%ls%ls", depth * 2, L"", type_name(t),
               name ? name : L"", foc ? L" focusable" : L"", off ? L" OFFSCREEN" : L"");
    line[1023] = 0;
    out(line);
    if (help && help[0]) { out(L" help='"); out(help); out(L"'"); }
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_InvokePatternId, &p)) && p) {
        out(L" [invoke]");
        IUnknown_Release(p);
        p = NULL;
    }
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_TogglePatternId, &p)) && p) {
        enum ToggleState s = ToggleState_Indeterminate;
        IUIAutomationTogglePattern_get_CurrentToggleState((IUIAutomationTogglePattern *)p, &s);
        out(s == ToggleState_On ? L" [toggle: on]" : s == ToggleState_Off ? L" [toggle: off]" : L" [toggle: ?]");
        IUnknown_Release(p);
    }
    if (g_verbose) describe_verbose(e);
    out(L"\n");
    SysFreeString(name);
    SysFreeString(help);
}

static void walk(IUIAutomationTreeWalker *w, IUIAutomationElement *e, int depth) {
    IUIAutomationElement *c = NULL, *n;
    describe(e, depth);
    IUIAutomationTreeWalker_GetFirstChildElement(w, e, &c);
    while (c) {
        BOOL off = FALSE;
        IUIAutomationElement_get_CurrentIsOffscreen(c, &off);
        if (!off) walk(w, c, depth + 1);
        n = NULL;
        IUIAutomationTreeWalker_GetNextSiblingElement(w, c, &n);
        IUIAutomationElement_Release(c);
        c = n;
    }
}

static int g_need_action;   /* invoke ... button: only invokable / toggleable / selectable matches */

static int has_action(IUIAutomationElement *e) {
    static const PATTERNID ids[] = { UIA_InvokePatternId, UIA_TogglePatternId, UIA_SelectionItemPatternId };
    for (int i = 0; i < 3; i++) {
        IUnknown *p = NULL;
        if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, ids[i], &p)) && p) {
            IUnknown_Release(p);
            return 1;
        }
    }
    return 0;
}

/* match by name prefix (by_id 0) or by exact automation id (by_id 1) */
static int elem_match(IUIAutomationElement *e, const wchar_t *key, int by_id) {
    BSTR s = NULL;
    int hit;
    if (by_id) IUIAutomationElement_get_CurrentAutomationId(e, &s);
    else IUIAutomationElement_get_CurrentName(e, &s);
    hit = s && (by_id ? !wcscmp(s, key) : !wcsncmp(s, key, wcslen(key)));
    SysFreeString(s);
    return hit;
}

static IUIAutomationElement *find_elem(IUIAutomationTreeWalker *w, IUIAutomationElement *e, const wchar_t *key,
                                       int by_id) {
    IUIAutomationElement *c = NULL, *n, *hit = NULL;
    IUIAutomationTreeWalker_GetFirstChildElement(w, e, &c);
    while (c && !hit) {
        BOOL off = FALSE;
        IUIAutomationElement_get_CurrentIsOffscreen(c, &off);
        if (!off && elem_match(c, key, by_id) && (!g_need_action || has_action(c))) {
            hit = c;
            IUIAutomationElement_AddRef(hit);
        } else if (!off) {
            hit = find_elem(w, c, key, by_id);
        }
        n = NULL;
        IUIAutomationTreeWalker_GetNextSiblingElement(w, c, &n);
        IUIAutomationElement_Release(c);
        c = n;
    }
    if (c) IUIAutomationElement_Release(c);
    return hit;
}

static IUIAutomationElement *find_prefix(IUIAutomationTreeWalker *w, IUIAutomationElement *e, const wchar_t *pre) {
    return find_elem(w, e, pre, 0);
}

/* the uninstall confirmation's "Kaldır" of the real app */
static int is_un_ok(HWND win, IUIAutomationElement *e) {
    BSTR aid = NULL;
    int r;
    if (!is_main_class(win)) return 0;
    IUIAutomationElement_get_CurrentAutomationId(e, &aid);
    r = aid && !wcscmp(aid, UN_OK_ID);
    SysFreeString(aid);
    return r;
}

/* toggle, invoke or select e; rc as the exit codes */
static int act_on(HWND win, IUIAutomationElement *winel, IUIAutomationElement *e) {
    IUnknown *p = NULL;
    int rc;
    if (is_un_ok(win, e)) { out(L"refused: the uninstall confirmation is never pressed by this probe\n"); return 10; }
    describe(e, 0);
    /* BM_CLICK (behind Invoke) can be dropped while the window is not
     * active, e.g. under a full-screen game: bring it to the front first */
    if (winel) IUIAutomationElement_SetFocus(winel);
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_TogglePatternId, &p)) && p) {
        rc = FAILED(IUIAutomationTogglePattern_Toggle((IUIAutomationTogglePattern *)p)) ? 5 : 0;
    } else if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_InvokePatternId, &p)) && p) {
        rc = FAILED(IUIAutomationInvokePattern_Invoke((IUIAutomationInvokePattern *)p)) ? 5 : 0;
    } else if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_SelectionItemPatternId, &p)) && p) {
        rc = FAILED(IUIAutomationSelectionItemPattern_Select((IUIAutomationSelectionItemPattern *)p)) ? 5 : 0;
    } else {
        out(L"no invoke/toggle/select pattern\n");
        rc = 6;
    }
    if (p) IUnknown_Release(p);
    return rc;
}

/* ---------- listen: event handlers (static COM objects, never freed) ---------- */
static CRITICAL_SECTION g_out_lock;

static void ev_line(const wchar_t *what, IUIAutomationElement *sender, const wchar_t *extra) {
    BSTR name = NULL;
    CONTROLTYPEID t = 0;
    wchar_t b[1400];
    if (sender) {
        IUIAutomationElement_get_CurrentName(sender, &name);
        IUIAutomationElement_get_CurrentControlType(sender, &t);
    }
    _snwprintf(b, 1399, L"%lu %ls %ls '%ls'%ls%ls\n", (unsigned long)GetTickCount() % 100000UL, what,
               type_name(t), name ? name : L"", extra && extra[0] ? L" " : L"", extra ? extra : L"");
    b[1399] = 0;
    EnterCriticalSection(&g_out_lock);
    out(b);
    fflush(stdout);
    LeaveCriticalSection(&g_out_lock);
    SysFreeString(name);
}

/* each object implements IUnknown + exactly the one handler interface it is registered as */
static HRESULT qi_one(IUnknown *This, REFIID riid, const IID *mine, void **ppv) {
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, mine)) { *ppv = This; return S_OK; }
    *ppv = NULL;
    return E_NOINTERFACE;
}
static HRESULT STDMETHODCALLTYPE qi_focus(IUnknown *This, REFIID riid, void **ppv) {
    return qi_one(This, riid, &IID_IUIAutomationFocusChangedEventHandler, ppv);
}
static HRESULT STDMETHODCALLTYPE qi_prop(IUnknown *This, REFIID riid, void **ppv) {
    return qi_one(This, riid, &IID_IUIAutomationPropertyChangedEventHandler, ppv);
}
static HRESULT STDMETHODCALLTYPE qi_note(IUnknown *This, REFIID riid, void **ppv) {
    return qi_one(This, riid, &IID_IUIAutomationNotificationEventHandler, ppv);
}
static ULONG STDMETHODCALLTYPE h_addref(IUnknown *This) { (void)This; return 2; }
static ULONG STDMETHODCALLTYPE h_release(IUnknown *This) { (void)This; return 1; }

static HRESULT STDMETHODCALLTYPE h_focus(IUIAutomationFocusChangedEventHandler *This, IUIAutomationElement *sender) {
    (void)This;
    ev_line(L"FOCUS", sender, NULL);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE h_prop(IUIAutomationPropertyChangedEventHandler *This, IUIAutomationElement *sender,
                                        PROPERTYID id, VARIANT v) {
    wchar_t b[700];
    (void)This;
    if (v.vt == VT_BSTR) _snwprintf(b, 699, L"prop %d = '%ls'", (int)id, v.bstrVal ? v.bstrVal : L"");
    else if (v.vt == VT_I4) _snwprintf(b, 699, L"prop %d = %ld", (int)id, (long)v.lVal);
    else if (v.vt == VT_BOOL) _snwprintf(b, 699, L"prop %d = %ls", (int)id, v.boolVal ? L"true" : L"false");
    else _snwprintf(b, 699, L"prop %d (vt %d)", (int)id, (int)v.vt);
    b[699] = 0;
    ev_line(L"PROPERTY", sender, b);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE h_note(IUIAutomationNotificationEventHandler *This, IUIAutomationElement *sender,
                                        enum NotificationKind k, enum NotificationProcessing p, BSTR text, BSTR act) {
    wchar_t b[1000];
    (void)This;
    _snwprintf(b, 999, L"kind=%d processing=%d text='%ls' activity='%ls'", (int)k, (int)p, text ? text : L"",
               act ? act : L"");
    b[999] = 0;
    ev_line(L"NOTIFICATION", sender, b);
    return S_OK;
}

static IUIAutomationFocusChangedEventHandlerVtbl v_focus = {
    (void *)qi_focus, (void *)h_addref, (void *)h_release, h_focus };
static IUIAutomationPropertyChangedEventHandlerVtbl v_prop = {
    (void *)qi_prop, (void *)h_addref, (void *)h_release, h_prop };
static IUIAutomationNotificationEventHandlerVtbl v_note = {
    (void *)qi_note, (void *)h_addref, (void *)h_release, h_note };
static IUIAutomationFocusChangedEventHandler o_focus = { &v_focus };
static IUIAutomationPropertyChangedEventHandler o_prop = { &v_prop };
static IUIAutomationNotificationEventHandler o_note = { &v_note };

static int listen_events(IUIAutomationElement *win, DWORD ms) {
    PROPERTYID props[] = { UIA_NamePropertyId, UIA_ToggleToggleStatePropertyId, UIA_SelectionItemIsSelectedPropertyId,
                           UIA_IsEnabledPropertyId };
    IUIAutomation5 *u5 = NULL;
    HRESULT hr;
    InitializeCriticalSection(&g_out_lock);
    hr = IUIAutomation_AddFocusChangedEventHandler(g_uia, NULL, &o_focus);
    printf("focus handler 0x%08lx\n", (unsigned long)hr);
    hr = IUIAutomation_AddPropertyChangedEventHandlerNativeArray(g_uia, win, TreeScope_Subtree, NULL, &o_prop, props, 4);
    printf("property handler 0x%08lx\n", (unsigned long)hr);
    if (SUCCEEDED(IUIAutomation_QueryInterface(g_uia, &IID_IUIAutomation5, (void **)&u5)) && u5) {
        hr = IUIAutomation5_AddNotificationEventHandler(u5, win, TreeScope_Subtree, NULL, &o_note);
        printf("notification handler 0x%08lx\n", (unsigned long)hr);
    } else {
        puts("(no IUIAutomation5: notification events not available on this system)");
    }
    puts("listening");
    fflush(stdout);
    Sleep(ms);
    IUIAutomation_RemoveAllEventHandlers(g_uia);
    if (u5) IUIAutomation5_Release(u5);
    puts("done");
    return 0;
}

/* ---------- input (SendInput) ---------- */
static HWND fg_root(void) {
    HWND f = GetForegroundWindow();
    return f ? GetAncestor(f, GA_ROOT) : NULL;
}

static DWORD fg_pid(void) {
    DWORD p = 0;
    HWND f = GetForegroundWindow();
    if (f) GetWindowThreadProcessId(f, &p);
    return p;
}

/* brings win to the front; 1 when it is the foreground window afterwards */
static int bring_front(HWND win, IUIAutomationElement *winel) {
    INPUT in;
    if (fg_root() == win) return 1;
    if (winel) IUIAutomationElement_SetFocus(winel);
    Sleep(150);
    if (fg_root() == win) return 1;
    /* a zero mouse move makes this process the source of the last input
     * (SetForegroundWindow's rule); nothing moves, nothing is clicked */
    ZeroMemory(&in, sizeof(in));
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &in, sizeof(in));
    SetForegroundWindow(win);
    Sleep(150);
    return fg_root() == win;
}

static void key_event(WORD vk, int up) {
    INPUT in;
    ZeroMemory(&in, sizeof(in));
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN || vk == VK_HOME || vk == VK_END ||
        vk == VK_PRIOR || vk == VK_NEXT)
        in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    SendInput(1, &in, sizeof(in));
}

static void key_press(WORD mod, WORD vk) {
    if (mod) key_event(mod, 0);
    key_event(vk, 0);
    key_event(vk, 1);
    if (mod) key_event(mod, 1);
}

static void type_text(const wchar_t *s) {
    for (; *s; s++) {
        INPUT in[2];
        ZeroMemory(in, sizeof(in));
        in[0].type = in[1].type = INPUT_KEYBOARD;
        in[0].ki.wScan = in[1].ki.wScan = *s;
        in[0].ki.dwFlags = KEYEVENTF_UNICODE;
        in[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        SendInput(2, in, sizeof(INPUT));
        Sleep(10);
    }
}

/* the key named k: 1 sent, 0 unknown name */
static int send_named_key(const wchar_t *k) {
    static const struct { const wchar_t *name; WORD mod, vk; } t[] = {
        { L"TAB", 0, VK_TAB }, { L"STAB", VK_SHIFT, VK_TAB }, { L"ENTER", 0, VK_RETURN }, { L"SPACE", 0, VK_SPACE },
        { L"ESC", 0, VK_ESCAPE }, { L"BKSP", 0, VK_BACK }, { L"ALTLEFT", VK_MENU, VK_LEFT },
        { L"CTRLK", VK_CONTROL, 'K' }, { L"CTRLCOMMA", VK_CONTROL, VK_OEM_COMMA }, { L"CTRLA", VK_CONTROL, 'A' },
        { L"F5", 0, VK_F5 }, { L"UP", 0, VK_UP }, { L"DOWN", 0, VK_DOWN }, { L"LEFT", 0, VK_LEFT },
        { L"RIGHT", 0, VK_RIGHT }, { L"HOME", 0, VK_HOME }, { L"END", 0, VK_END }, { L"PGUP", 0, VK_PRIOR },
        { L"PGDN", 0, VK_NEXT }, { L"ALTSPACE", VK_MENU, VK_SPACE },
    };
    if (!wcsncmp(k, L"T=", 2)) { type_text(k + 2); return 1; }
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        if (!wcscmp(k, t[i].name)) { key_press(t[i].mod, t[i].vk); return 1; }
    return 0;
}

static void print_focus(const wchar_t *prefix) {
    IUIAutomationElement *f = NULL;
    int v = g_verbose;
    out(prefix);
    IUIAutomation_GetFocusedElement(g_uia, &f);
    if (!f) { out(L"(no focus)\n"); return; }
    g_verbose = 1;                       /* the automation id is what the script compares */
    describe(f, 0);
    g_verbose = v;
    IUIAutomationElement_Release(f);
}

static int focused_is_un_ok(HWND win) {
    IUIAutomationElement *f = NULL;
    int r = 0;
    if (!is_main_class(win)) return 0;
    IUIAutomation_GetFocusedElement(g_uia, &f);
    if (f) { r = is_un_ok(win, f); IUIAutomationElement_Release(f); }
    return r;
}

/* keys K,K,... into win */
static int send_keys(HWND win, IUIAutomationElement *winel, const wchar_t *list) {
    wchar_t *copy = _wcsdup(list), *k, *next;
    int rc = 0;
    if (!copy) return 2;
    if (!bring_front(win, winel)) { out(L"the window could not be brought to the front: no key sent\n"); free(copy); return 9; }
    for (k = copy; k && *k && !rc; k = next) {
        next = wcschr(k, L',');
        if (next) *next++ = 0;
        if (!wcscmp(k, L"WAIT")) { Sleep(1000); out(L"WAIT\n"); continue; }
        if (fg_root() != win) { out(L"the window is no longer in front: stopped before "); out(k); out(L"\n"); rc = 9; break; }
        if ((!wcscmp(k, L"ENTER") || !wcscmp(k, L"SPACE")) && focused_is_un_ok(win)) {
            out(L"refused: ENTER / SPACE on the uninstall confirmation's button\n");
            rc = 10;
            break;
        }
        if (!send_named_key(k)) { out(L"unknown key: "); out(k); out(L"\n"); rc = 2; break; }
        Sleep(g_key_delay);
        {
            wchar_t p[160];
            _snwprintf(p, 159, L"key %ls -> focus: ", wcsncmp(k, L"T=", 2) ? k : L"T=...");
            p[159] = 0;
            if (fg_root() == win) print_focus(p);
            else { out(p); out(L"(another window is in front)\n"); }
        }
    }
    free(copy);
    return rc;
}

/* ---------- notification area ---------- */
static HWND icon_owner(void) {
    if (g_class) return find_top(g_class, g_pid, 0);
    return find_top(L"TurkishDPI_main", g_pid, 0);
}

static int tray_rect(RECT *r) {
    NOTIFYICONIDENTIFIER id;
    ZeroMemory(&id, sizeof(id));
    id.cbSize = sizeof(id);
    id.hWnd = icon_owner();
    id.uID = 1;
    if (!id.hWnd) return 3;
    return SUCCEEDED(Shell_NotifyIconGetRect(&id, r)) ? 0 : 7;
}

static void mouse_at(int x, int y, DWORD flags) {
    INPUT in;
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    ZeroMemory(&in, sizeof(in));
    in.type = INPUT_MOUSE;
    in.mi.dx = vw > 1 ? (LONG)(((long long)(x - vx) * 65535) / (vw - 1)) : 0;
    in.mi.dy = vh > 1 ? (LONG)(((long long)(y - vy) * 65535) / (vh - 1)) : 0;
    in.mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_MOVE | flags;
    SendInput(1, &in, sizeof(in));
}

/* Windows 11 shows notification icons as buttons (automation id "NotifyItemIcon",
 * name = tooltip) in Shell_TrayWnd, or - for a hidden icon, the default for an exe
 * the shell has not seen before - in the overflow flyout, opened by the chevron
 * (automation id "SystemTrayIcon", class "SystemTray.NormalButton"). The taskbar's
 * button of a window ("TurkishDPI - ... running window") is a different class. */
static const wchar_t *const k_overflow_cls[] = { L"TopLevelWindowForOverflowXamlIsland", L"NotifyIconOverflowWindow" };

static int shell_button(HWND host, const wchar_t *aid, const wchar_t *cls, const wchar_t *name_prefix, RECT *r,
                        wchar_t *name_out, int name_n) {
    IUIAutomationElement *e = elem_of(host);
    IUIAutomationCondition *all = NULL;
    IUIAutomationElementArray *a = NULL;
    int n = 0, hit = 0;
    if (!e) return 0;
    IUIAutomation_CreateTrueCondition(g_uia, &all);
    if (SUCCEEDED(IUIAutomationElement_FindAll(e, TreeScope_Descendants, all, &a)) && a) {
        IUIAutomationElementArray_get_Length(a, &n);
        for (int k = 0; k < n && !hit; k++) {
            IUIAutomationElement *c = NULL;
            BSTR id = NULL, ec = NULL, name = NULL;
            IUIAutomationElementArray_GetElement(a, k, &c);
            if (!c) continue;
            IUIAutomationElement_get_CurrentAutomationId(c, &id);
            IUIAutomationElement_get_CurrentClassName(c, &ec);
            IUIAutomationElement_get_CurrentName(c, &name);
            if (id && !wcscmp(id, aid) && (!cls || (ec && !wcscmp(ec, cls))) &&
                (!name_prefix || (name && !wcsncmp(name, name_prefix, wcslen(name_prefix))))) {
                RECT b;
                if (SUCCEEDED(IUIAutomationElement_get_CurrentBoundingRectangle(c, &b)) && b.right > b.left &&
                    b.bottom > b.top) {
                    *r = b;
                    if (name_out && name_n > 0) {
                        _snwprintf(name_out, (size_t)name_n - 1, L"%ls", name ? name : L"");
                        name_out[name_n - 1] = 0;
                    }
                    hit = 1;
                }
            }
            SysFreeString(id);
            SysFreeString(ec);
            SysFreeString(name);
            IUIAutomationElement_Release(c);
        }
        IUIAutomationElementArray_Release(a);
    }
    if (all) IUIAutomationCondition_Release(all);
    IUIAutomationElement_Release(e);
    return hit;
}

static HWND overflow_window(void) {
    for (size_t i = 0; i < sizeof(k_overflow_cls) / sizeof(k_overflow_cls[0]); i++) {
        HWND h = find_top(k_overflow_cls[i], 0, 1);
        if (h) return h;
    }
    return NULL;
}

static void click_at(int x, int y, int right) {
    mouse_at(x, y, 0);
    Sleep(60);
    mouse_at(x, y, right ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN);
    mouse_at(x, y, right ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP);
}

/* our icon's button (visible area, else the overflow opened by the chevron);
 * *opened: the probe opened the flyout. 1 found. */
static int find_icon_button(const wchar_t *prefix, RECT *r, wchar_t *name, int name_n, int *opened) {
    HWND tray = find_top(L"Shell_TrayWnd", 0, 0), ov;
    RECT ch;
    *opened = 0;
    if (tray && shell_button(tray, L"NotifyItemIcon", NULL, prefix, r, name, name_n)) return 1;
    ov = overflow_window();
    if (ov && shell_button(ov, L"NotifyItemIcon", NULL, prefix, r, name, name_n)) return 1;
    if (!tray || !shell_button(tray, L"SystemTrayIcon", L"SystemTray.NormalButton", NULL, &ch, NULL, 0)) return 0;
    {
        POINT old;
        GetCursorPos(&old);
        click_at((ch.left + ch.right) / 2, (ch.top + ch.bottom) / 2, 0);
        SetCursorPos(old.x, old.y);
    }
    *opened = 1;
    for (int i = 0; i < 20; i++) {
        Sleep(100);
        ov = overflow_window();
        if (ov && shell_button(ov, L"NotifyItemIcon", NULL, prefix, r, name, name_n)) return 1;
    }
    return 0;
}

/* closes the flyout the probe opened (the chevron toggles it) */
static void close_overflow(void) {
    HWND tray = find_top(L"Shell_TrayWnd", 0, 0);
    RECT ch;
    POINT old;
    if (!overflow_window() || !tray || !shell_button(tray, L"SystemTrayIcon", L"SystemTray.NormalButton", NULL, &ch, NULL, 0))
        return;
    GetCursorPos(&old);
    click_at((ch.left + ch.right) / 2, (ch.top + ch.bottom) / 2, 0);
    SetCursorPos(old.x, old.y);
}

static int tray_click(const wchar_t *how) {
    RECT r, sr;
    POINT old;
    wchar_t name[256] = L"";
    int x, y, right = !wcscmp(how, L"right"), dbl = !wcscmp(how, L"double"), opened = 0, have_sr;
    if (!right && !dbl && wcscmp(how, L"left")) { puts("trayclick left|right|double"); return 2; }
    if (!icon_owner()) { puts("window not found"); return 3; }
    have_sr = tray_rect(&sr) == 0;
    /* the shell's button (Windows 11, also in the overflow); else the rectangle
     * Shell_NotifyIconGetRect gives (older shells) */
    if (!find_icon_button(L"TurkishDPI", &r, name, 256, &opened)) {
        if (!have_sr) { if (opened) close_overflow(); puts("tray icon not found"); return 7; }
        r = sr;
    }
    x = (r.left + r.right) / 2;
    y = (r.top + r.bottom) / 2;
    out(L"icon button '"); out(name); out(L"'\n");
    if (have_sr) printf("Shell_NotifyIconGetRect %ld,%ld-%ld,%ld%s\n", sr.left, sr.top, sr.right, sr.bottom,
                        (x >= sr.left - 4 && x < sr.right + 4 && y >= sr.top - 4 && y < sr.bottom + 4) ? " (contains the click)"
                                                                                                  : " (does NOT contain the click)");
    if (opened) puts("(the hidden-icons flyout was opened for the click)");
    GetCursorPos(&old);
    mouse_at(x, y, 0);
    Sleep(60);
    for (int i = 0; i < (dbl ? 2 : 1); i++) {
        mouse_at(x, y, right ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN);
        mouse_at(x, y, right ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP);
        if (dbl && !i) Sleep(60);
    }
    printf("clicked %ls at %d,%d (icon %ld,%ld-%ld,%ld)\n", how, x, y, r.left, r.top, r.right, r.bottom);
    /* a right click opens a menu at the pointer: the pointer stays there until
     * the menu is gone (moving it would not close the menu, but it is the
     * user's pointer: put back by the caller with "menu close" / after) */
    if (!right) { Sleep(100); SetCursorPos(old.x, old.y); }
    return 0;
}

static int tray_tip(void) {
    RECT r;
    wchar_t name[256] = L"";
    int opened = 0, ok = find_icon_button(L"TurkishDPI", &r, name, 256, &opened);
    if (ok) { out(L"tip='"); out(name); out(L"'\n"); }
    else puts("tooltip not found (no notification icon named TurkishDPI...)");
    if (opened) { puts("(the hidden-icons flyout was opened to read it, and closed)"); close_overflow(); }
    return ok ? 0 : 7;
}

/* ---------- popup menu (#32768) of --pid ---------- */
static int menu_cmd(IUIAutomationTreeWalker *w, int argc, wchar_t **argv) {
    HWND m;
    IUIAutomationElement *me;
    int rc = 0;
    if (!g_pid) { puts("menu needs --pid"); return 2; }
    m = find_top(L"#32768", g_pid, 1);
    if (!m) { puts("no open menu of that process"); return 3; }
    me = elem_of(m);
    if (!me) return 3;
    if (argc >= 3 && !wcscmp(argv[2], L"dump")) {
        walk(w, me, 0);
    } else if (argc >= 4 && !wcscmp(argv[2], L"invoke")) {
        IUIAutomationElement *e = find_prefix(w, me, argv[3]);
        if (!e) { out(L"not found: "); out(argv[3]); out(L"\n"); rc = 4; }
        else { rc = act_on(m, NULL, e); IUIAutomationElement_Release(e); }
    } else if (argc >= 4 && !wcscmp(argv[2], L"key")) {
        /* the items in order (separators do not take a Down press) */
        IUIAutomationCondition *all = NULL;
        IUIAutomationElementArray *a = NULL;
        int n = 0, idx = -1, pos = 0;
        IUIAutomation_CreateTrueCondition(g_uia, &all);
        if (SUCCEEDED(IUIAutomationElement_FindAll(me, TreeScope_Descendants, all, &a)) && a) {
            IUIAutomationElementArray_get_Length(a, &n);
            for (int k = 0; k < n && idx < 0; k++) {
                IUIAutomationElement *c = NULL;
                CONTROLTYPEID t = 0;
                IUIAutomationElementArray_GetElement(a, k, &c);
                if (!c) continue;
                IUIAutomationElement_get_CurrentControlType(c, &t);
                if (t == UIA_MenuItemControlTypeId) {
                    if (elem_match(c, argv[3], 0)) idx = pos;
                    pos++;
                }
                IUIAutomationElement_Release(c);
            }
            IUIAutomationElementArray_Release(a);
        }
        if (all) IUIAutomationCondition_Release(all);
        if (idx < 0) { out(L"not found: "); out(argv[3]); out(L"\n"); rc = 4; }
        else if (fg_pid() != g_pid) { puts("the menu's process is not in the foreground: no key sent"); rc = 9; }
        else {
            for (int k = 0; k <= idx; k++) { key_press(0, VK_DOWN); Sleep(80); }
            if (fg_pid() != g_pid) { puts("the foreground changed: Enter not sent"); rc = 9; }
            else { key_press(0, VK_RETURN); printf("item %d chosen with Down x%d + Enter\n", idx, idx + 1); }
        }
    } else if (argc >= 3 && !wcscmp(argv[2], L"close")) {
        if (fg_pid() != g_pid) { puts("the menu's process is not in the foreground: no key sent"); rc = 9; }
        else { key_press(0, VK_ESCAPE); puts("Esc sent"); }
    } else {
        puts("menu dump | invoke <prefix> | key <prefix> | close");
        rc = 2;
    }
    IUIAutomationElement_Release(me);
    return rc;
}

/* ---------- windows of --pid ---------- */
static BOOL CALLBACK enum_list(HWND h, LPARAM lp) {
    wchar_t c[128], t[256], line[520];
    DWORD p = 0;
    GetWindowThreadProcessId(h, &p);
    if (p != (DWORD)lp) return TRUE;
    if (!GetClassNameW(h, c, 128)) c[0] = 0;
    if (!GetWindowTextW(h, t, 256)) t[0] = 0;
    _snwprintf(line, 519, L"window class='%ls' visible=%d title='%ls'\n", c, IsWindowVisible(h) ? 1 : 0, t);
    line[519] = 0;
    out(line);
    return TRUE;
}

static int wait_for(IUIAutomationTreeWalker *w, const wchar_t *key, int by_id, DWORD ms, int gone) {
    DWORD t0 = GetTickCount();
    for (;;) {
        HWND h = target_window();
        IUIAutomationElement *win = elem_of(h), *e = NULL;
        if (win) { e = find_elem(w, win, key, by_id); IUIAutomationElement_Release(win); }
        if (e && !gone) {
            describe(e, 0);
            IUIAutomationElement_Release(e);
            return 0;
        }
        if (e) IUIAutomationElement_Release(e);
        else if (gone && h) { printf("gone after %lu ms\n", (unsigned long)(GetTickCount() - t0)); return 0; }
        if (GetTickCount() - t0 >= ms) { out(L"timeout waiting for "); out(key); out(L"\n"); return 8; }
        Sleep(100);
    }
}

int wmain(int argc, wchar_t **argv) {
    IUIAutomationElement *win;
    IUIAutomationTreeWalker *w = NULL;
    HWND hwin;
    int rc = 0;
    /* options first; the command and its arguments follow */
    while (argc >= 2 && argv[1][0] == L'-' && argv[1][1] == L'-') {
        if (!wcscmp(argv[1], L"--class") && argc >= 3) {
            g_class = argv[2];
            argv += 2; argc -= 2;
        } else if (!wcscmp(argv[1], L"--pid") && argc >= 3) {
            g_pid = (DWORD)wcstoul(argv[2], NULL, 10);
            argv += 2; argc -= 2;
        } else if (!wcscmp(argv[1], L"--key-delay") && argc >= 3) {
            g_key_delay = (DWORD)wcstoul(argv[2], NULL, 10);
            argv += 2; argc -= 2;
        } else if (!wcscmp(argv[1], L"--tsv")) {
            g_tsv = 1;
            argv += 1; argc -= 1;
        } else if (!wcscmp(argv[1], L"--verbose")) {
            g_verbose = 1;
            argv += 1; argc -= 1;
        } else {
            puts("unknown option");
            return 2;
        }
    }
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    /* CUIAutomation8 (Windows 8+) gives IUIAutomation2..6; CUIAutomation on Windows 7 */
    if (FAILED(CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&g_uia)) &&
        FAILED(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&g_uia))) {
        puts("no UI Automation");
        return 2;
    }
    if (argc >= 2 && !wcscmp(argv[1], L"tray")) {
        RECT r;
        int t = tray_rect(&r);
        if (t == 3) { puts("window not found"); return 3; }
        if (!t) printf("tray icon at %ld,%ld-%ld,%ld (%ldx%ld)\n", r.left, r.top, r.right, r.bottom,
                       r.right - r.left, r.bottom - r.top);
        else puts("tray icon not found");
        return t ? 7 : 0;
    }
    if (argc >= 3 && !wcscmp(argv[1], L"trayclick")) return tray_click(argv[2]);
    if (argc >= 2 && !wcscmp(argv[1], L"traytip")) return tray_tip();
    if (argc >= 2 && !wcscmp(argv[1], L"windows")) {
        if (!g_pid) { puts("windows needs --pid"); return 2; }
        EnumWindows(enum_list, (LPARAM)g_pid);
        return 0;
    }
    IUIAutomation_get_ControlViewWalker(g_uia, &w);
    if (argc >= 2 && !wcscmp(argv[1], L"menu")) return menu_cmd(w, argc, argv);
    if (argc >= 4 && !wcscmp(argv[1], L"wait")) return wait_for(w, argv[2], 0, (DWORD)_wtoi(argv[3]), 0);
    if (argc >= 4 && !wcscmp(argv[1], L"wait-id")) return wait_for(w, argv[2], 1, (DWORD)_wtoi(argv[3]), 0);
    if (argc >= 4 && !wcscmp(argv[1], L"gone-id")) return wait_for(w, argv[2], 1, (DWORD)_wtoi(argv[3]), 1);
    hwin = target_window();
    win = elem_of(hwin);
    if (!win) { puts("window not found"); return 3; }
    if (argc >= 3 && (!wcscmp(argv[1], L"invoke") || !wcscmp(argv[1], L"invoke-id"))) {
        int by_id = !wcscmp(argv[1], L"invoke-id");
        IUIAutomationElement *e;
        g_need_action = !by_id && (argc >= 4 && !wcscmp(argv[3], L"button"));
        e = find_elem(w, win, argv[2], by_id);
        if (!e) { out(L"not found: "); out(argv[2]); out(L"\n"); rc = 4; }
        else { rc = act_on(hwin, win, e); IUIAutomationElement_Release(e); }
    } else if (argc >= 3 && !wcscmp(argv[1], L"setfocus-id")) {
        IUIAutomationElement *e = find_elem(w, win, argv[2], 1);
        if (!e) { out(L"not found: "); out(argv[2]); out(L"\n"); rc = 4; }
        else {
            rc = FAILED(IUIAutomationElement_SetFocus(e)) ? 5 : 0;
            describe(e, 0);
            IUIAutomationElement_Release(e);
        }
    } else if (argc >= 3 && !wcscmp(argv[1], L"text-id")) {
        IUIAutomationElement *e = find_elem(w, win, argv[2], 1);
        if (!e) { out(L"not found: "); out(argv[2]); out(L"\n"); rc = 4; }
        else {
            BSTR name = NULL, help = NULL;
            IUnknown *p = NULL;
            IUIAutomationElement_get_CurrentName(e, &name);
            IUIAutomationElement_get_CurrentHelpText(e, &help);
            out(L"name: "); out_long(name); out(L"\n");
            out(L"help: "); out_long(help); out(L"\n");
            if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_ValuePatternId, &p)) && p) {
                BSTR val = NULL;
                IUIAutomationValuePattern_get_CurrentValue((IUIAutomationValuePattern *)p, &val);
                out(L"value:\n"); out_long(val); out(L"\n");
                SysFreeString(val);
                IUnknown_Release(p);
                p = NULL;
            }
            /* a multi-line EDIT (the report) is a Document: its text comes through TextPattern */
            if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(e, UIA_TextPatternId, &p)) && p) {
                IUIAutomationTextRange *r = NULL;
                if (SUCCEEDED(IUIAutomationTextPattern_get_DocumentRange((IUIAutomationTextPattern *)p, &r)) && r) {
                    BSTR txt = NULL;
                    IUIAutomationTextRange_GetText(r, -1, &txt);
                    out(L"text:\n"); out_long(txt); out(L"\n");
                    SysFreeString(txt);
                    IUIAutomationTextRange_Release(r);
                }
                IUnknown_Release(p);
            }
            SysFreeString(name);
            SysFreeString(help);
            IUIAutomationElement_Release(e);
        }
    } else if (argc >= 3 && !wcscmp(argv[1], L"keys")) {
        rc = send_keys(hwin, win, argv[2]);
    } else if (argc >= 2 && !wcscmp(argv[1], L"focus")) {
        IUIAutomationElement *f = NULL;
        wchar_t cls[64] = L"";
        HWND fg = GetForegroundWindow();
        /* with --class / --pid: only when that window is in the foreground;
         * the focused element of another program is never asked for */
        if ((g_class && (!fg || !GetClassNameW(GetAncestor(fg, GA_ROOT), cls, 64) || wcscmp(cls, g_class))) ||
            (g_pid && fg_pid() != g_pid)) {
            out(L"focus is elsewhere\n");
        } else {
            IUIAutomation_GetFocusedElement(g_uia, &f);
            if (f) { describe(f, 0); IUIAutomationElement_Release(f); }
        }
    } else if (argc >= 3 && !wcscmp(argv[1], L"listen")) {
        rc = listen_events(win, (DWORD)_wtoi(argv[2]));
    } else {
        walk(w, win, 0);
    }
    IUIAutomationTreeWalker_Release(w);
    IUIAutomationElement_Release(win);
    IUIAutomation_Release(g_uia);
    CoUninitialize();
    return rc;
}
