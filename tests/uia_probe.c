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
 * Options (before the command, all optional; without them the behaviour is the
 * old one):
 *   --class <name>   drive only a top-level window of this class. Without it the
 *                    real app (TurkishDPI_main) is tried first, then the
 *                    --ui-preview window. Use "--class TurkishDPI_preview" to be
 *                    sure a running real app is never touched.
 *   --verbose        dump/focus also print the automation id, enabled state,
 *                    keyboard focus, selection, value and live setting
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
#include <wchar.h>

static IUIAutomation *g_uia;
static const wchar_t *g_class;     /* --class */
static int g_verbose;              /* --verbose */

static void out(const wchar_t *s) {
    char b[2048];
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, b, sizeof(b) - 1, NULL, NULL);
    if (n > 0) fputs(b, stdout);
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
    default: return L"Other";
    }
}

static HWND target_window(void) {
    if (g_class) return FindWindowW(g_class, NULL);
    {
        HWND h = FindWindowW(L"TurkishDPI_main", NULL);
        if (!h) h = FindWindowW(L"TurkishDPI_preview", NULL);   /* --ui-preview, no admin needed */
        return h;
    }
}

static IUIAutomationElement *main_window(void) {
    HWND h = target_window();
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

static void describe(IUIAutomationElement *e, int depth) {
    BSTR name = NULL, help = NULL;
    CONTROLTYPEID t = 0;
    BOOL foc = FALSE, off = FALSE;
    IUnknown *p = NULL;
    wchar_t line[1024];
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

static IUIAutomationElement *find_prefix(IUIAutomationTreeWalker *w, IUIAutomationElement *e, const wchar_t *pre) {
    IUIAutomationElement *c = NULL, *n, *hit = NULL;
    IUIAutomationTreeWalker_GetFirstChildElement(w, e, &c);
    while (c && !hit) {
        BSTR name = NULL;
        BOOL off = FALSE;
        IUIAutomationElement_get_CurrentIsOffscreen(c, &off);
        IUIAutomationElement_get_CurrentName(c, &name);
        if (!off && name && !wcsncmp(name, pre, wcslen(pre)) && (!g_need_action || has_action(c))) {
            hit = c;
            IUIAutomationElement_AddRef(hit);
        } else if (!off) {
            hit = find_prefix(w, c, pre);
        }
        SysFreeString(name);
        n = NULL;
        IUIAutomationTreeWalker_GetNextSiblingElement(w, c, &n);
        IUIAutomationElement_Release(c);
        c = n;
    }
    if (c) IUIAutomationElement_Release(c);
    return hit;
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

int wmain(int argc, wchar_t **argv) {
    IUIAutomationElement *win;
    IUIAutomationTreeWalker *w = NULL;
    int rc = 0;
    /* options first; the command and its arguments follow */
    while (argc >= 2 && argv[1][0] == L'-' && argv[1][1] == L'-') {
        if (!wcscmp(argv[1], L"--class") && argc >= 3) {
            g_class = argv[2];
            argv += 2; argc -= 2;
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
        NOTIFYICONIDENTIFIER id;
        RECT r;
        HRESULT hr;
        ZeroMemory(&id, sizeof(id));
        id.cbSize = sizeof(id);
        id.hWnd = FindWindowW(g_class ? g_class : L"TurkishDPI_main", NULL);
        id.uID = 1;
        if (!id.hWnd) { puts("window not found"); return 3; }
        hr = Shell_NotifyIconGetRect(&id, &r);
        if (SUCCEEDED(hr)) printf("tray icon at %ld,%ld-%ld,%ld (%ldx%ld)\n", r.left, r.top, r.right, r.bottom,
                                  r.right - r.left, r.bottom - r.top);
        else printf("tray icon not found: 0x%08lx\n", (unsigned long)hr);
        return SUCCEEDED(hr) ? 0 : 7;
    }
    win = main_window();
    if (!win) { puts("window not found"); return 3; }
    IUIAutomation_get_ControlViewWalker(g_uia, &w);
    if (argc >= 2 && !wcscmp(argv[1], L"invoke") && argc >= 3) {
        IUIAutomationElement *e;
        g_need_action = (argc >= 4 && !wcscmp(argv[3], L"button"));
        e = find_prefix(w, win, argv[2]);
        IUnknown *p = NULL;
        if (!e) { out(L"not found: "); out(argv[2]); out(L"\n"); return 4; }
        describe(e, 0);
        /* BM_CLICK (behind Invoke) can be dropped while the window is not
         * active, e.g. under a full-screen game: bring it to the front first */
        IUIAutomationElement_SetFocus(win);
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
        IUIAutomationElement_Release(e);
    } else if (argc >= 2 && !wcscmp(argv[1], L"focus")) {
        IUIAutomationElement *f = NULL;
        wchar_t cls[64] = L"";
        HWND fg = GetForegroundWindow();
        /* with --class: only when a window of that class is in the foreground;
         * the focused element of another program is never asked for */
        if (g_class && (!fg || !GetClassNameW(GetAncestor(fg, GA_ROOT), cls, 64) || wcscmp(cls, g_class))) {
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
