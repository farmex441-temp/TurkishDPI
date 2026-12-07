/*
 * TurkishDPI - what the "Site kontrolü" page shows (docs/design/V3-SPEC.md
 * sections 5, 10 and decision 16.25): the controller's site-test codes in,
 * the one result card out (kind, glyph, tone, title, sentence, progress,
 * which buttons, the accessible description); plus the check of what the
 * user typed before anything is sent to the controller.
 *
 * Pure C, no Win32 (tests/uisite_test.c: one case per code). ui.c copies the
 * g_ui fields into usite_in_t, calls usite_map() and draws what comes out; it never
 * reads the controller's result text (g_ui.site_result) to find the state.
 * Strings are wide literals built without the C library's wide printf.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_UISITE_H
#define TURKISHDPI_UISITE_H
#include <wchar.h>

/*
 * The controller's site-test outcome (g_ui.site_code; app.h includes this
 * header, app.c sets the code with every result line). Appended only: the
 * numbers are not stored anywhere, but keep the list in this order.
 */
enum {
    SR_NONE = 0,       /* no test yet                                                     */
    SR_INVALID,        /* the controller refused the name (the UI checks first)           */
    SR_CHECKING,       /* the site is being opened / diagnosed                            */
    SR_SEARCHING,      /* blocked (dns_poison / tls_block / cert): methods tried, pos / total */
    SR_HELD,           /* interrupted by another command, repeated after it               */
    SR_OK,             /* it opens                                                         */
    SR_FIXED,          /* a method opened it; added to Sitelerim                           */
    SR_FIXED_KNOWN,    /* ... it was watched already (a user site or a built-in target)    */
    SR_FIXED_FULL,     /* ... not added: the list is full                                  */
    SR_FIXED_UNSAVED,  /* ... not added: the ini could not be written                      */
    SR_BLOCKED,        /* ip_block: no method can help                                     */
    SR_NO_ADDRESS,     /* no_dns: no such name                                             */
    SR_NOT_FOUND,      /* every method tried, none opened it                               */
    SR_CERT,           /* the certificate was refused and no method opened it / no search  */
    SR_NO_SEARCH,      /* this network's kind allows no search                             */
    SR_MANUAL,         /* manual mode: the chosen method is kept, nothing is searched      */
    SR_NO_NET,         /* the control sites did not answer: no internet                    */
    SR_OFFLINE,        /* the link went down during the search                             */
    SR_GATED,          /* the network turned out to inspect connections (managed state)   */
    SR_DRIVER,         /* the driver could not start                                       */
    SR_INTERRUPTED,    /* another command ended the test (not repeated)                    */
    SR_CANCELLED,      /* "İptal" / Esc / back ended it (CMD_SITE_CANCEL)                  */
    SR_PAUSED_OK,      /* paused: checked without the engine, it opens                     */
    SR_PAUSED_FAIL,    /* paused: checked without the engine, it does not open             */
    SR_MANAGED_OK,     /* managed network: checked without the engine, it opens            */
    SR_MANAGED_FAIL,   /* managed network: checked without the engine, it does not open   */
    SR_CONFLICT,       /* not tested: the conflicting-program question is open             */
    SR_COUNT
};

/* g_ui.site_verdict - 1: diag.h's diag_t, in its order (ui.c checks) */
enum { US_V_OK, US_V_NO_DNS, US_V_DNS_POISON, US_V_TLS_BLOCK, US_V_IP_BLOCK, US_V_CERT, US_V_COUNT };

/* the card's kind: the spec's six (section 5); every other outcome takes the
 * look of the nearest one (decision 16.25) */
enum { US_K_NONE, US_K_OK, US_K_SEARCHING, US_K_FIXED, US_K_BLOCKED, US_K_NO_ADDRESS, US_K_NOT_FOUND };
enum { US_GL_CHECK, US_GL_REFRESH, US_GL_CROSS, US_GL_BANG };
enum { US_TONE_OK, US_TONE_BUSY, US_TONE_ERROR, US_TONE_WARN };

#define US_TEXT 200
#define US_SITE_MAX 17        /* {site} in a title: longer names lose their middle (section 10) */
#define US_INPUT_MAX 1000     /* the field's limit: a pasted address with a long path still fits */

/* the page's fixed texts (section 10) */
#define US_PROMPT     L"Açılmayan sitenin adresini yazın."
#define US_CUE        L"örnek: discord.com"
#define US_FIELD_NAME L"Site adresi"
#define US_CHECK      L"Kontrol et"
#define US_HINT       L"TurkishDPI siteyi dener; açılmıyorsa uygun yöntemi arar."
#define US_CANCEL     L"İptal"
#define US_NEXT       L"Başka bir siteyi deneyebilirsiniz."

typedef struct {
    int code;                 /* SR_* */
    int verdict;              /* diag_t + 1 of the diagnosis, 0 none */
    int pos, total;           /* SR_SEARCHING: method pos of total (0 = not known) */
    const wchar_t *site;      /* the name as the controller shows it (NULL / "" none) */
    int site_max;             /* {site} at most this many characters in a title (0: US_SITE_MAX) */
} usite_in_t;

typedef struct {
    int kind;                 /* US_K_*; US_K_NONE: no card (the hint shows) */
    int glyph, tone;          /* US_GL_*, US_TONE_* */
    int id;                   /* the card's identity: another id = another card (replace motion);
                                 a new step of the same search keeps it */
    wchar_t title[US_TEXT];
    wchar_t text[US_TEXT];    /* the sentence */
    int progress;             /* the bar is drawn: pos / total */
    int pos, total;
    int cancel;               /* "İptal" at the card's right edge */
    int busy;                 /* a test runs: "Kontrol et" is disabled, Esc cancels */
    int next;                 /* "Başka bir siteyi deneyebilirsiniz." under the card; the field
                                 gets the focus with its text selected */
    int field_error;          /* no card: the field's error line (the controller refused the name) */
    wchar_t desc[US_TEXT];    /* accessible description: the technical verdict ("" none) */
} usite_out_t;

/* The card for one outcome (V3-SPEC section 5, decision 16.25). */
void usite_map(const usite_in_t *in, usite_out_t *out);

/* What the user typed (us_check_input). */
enum { US_IN_OK,      /* host: the lower-case ASCII name - send it                          */
       US_IN_IDN,     /* host: the name with non-ASCII letters (as typed, scheme / path /
                         port removed); valid only if the controller's IDN conversion takes
                         it (ui.c asks probe_normalize_host before sending)                  */
       US_IN_EMPTY,   /* nothing but blanks                                                 */
       US_IN_BAD,     /* not a host name (an IP address, one label, bad characters, ...)    */
       US_IN_LONG };  /* longer than the controller takes: cap - 1 characters (127 with
                         UI_HOST_CAP), in the typed form or (IDN) in punycode            */

/* Checks typed text the way the controller will (probe_normalize_host: blanks
 * trimmed, scheme, user@, :port, path, query and trailing dots removed, at
 * least two labels, letters / digits / '-', the last label not a number).
 * host gets the name to send (cap characters with the terminator; "" unless
 * OK / IDN). Never widens what the controller accepts. */
int us_check_input(const wchar_t *typed, wchar_t *host, int cap);

/* After us_check_input returned r (OK / IDN): the controller's own
 * conversion (probe_normalize_host into a buffer of more than 253 characters)
 * returned ok and an ASCII (punycode) name of ascii_len characters. Returns r
 * when the name fits cap (the same cap as us_check_input: the controller's
 * buffer), US_IN_LONG when its ASCII form does not, US_IN_BAD when the
 * conversion refused it; any other r is returned unchanged. */
int us_check_normalized(int r, int ok, int ascii_len, int cap);

/* The field's error line for a us_check_input result ("" for OK / IDN). */
const wchar_t *us_input_error(int r);

/* "Kontrol et"'s accessible name (U3f): while a test runs (busy) the button
 * stays focusable but does nothing, so its name says so - the visible text
 * and ", bekleyin", as Ayarlar' busy version button (uisettings.c) - and
 * never offers a verb it does not perform. */
const wchar_t *us_check_name(int busy);

#endif
