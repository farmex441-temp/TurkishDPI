/*
 * TurkishDPI - classification of a site that does not open (see diag.h).
 */
#include "diag.h"

diag_t diag_classify(const diag_facts_t *f) {
    if (f->https_ok)
        return DIAG_OK;
    if (f->sys_n == 0 && f->clean_n == 0)
        return DIAG_NO_DNS;
    /* Connections were tried and none got through: the address itself is
     * unreachable. No packet trick on the TLS handshake changes that. */
    if (f->tcp_tried > 0 && !f->tcp_ok)
        return DIAG_IP_BLOCK;
    /* The network's resolver gave only forged answers, or none while the
     * clean one knows the name. Decided before the certificate: the block
     * page's server answers HTTPS with a certificate for another name. */
    if ((f->sys_n > 0 && f->sys_bogus == f->sys_n) || (f->sys_n == 0 && f->clean_n > 0))
        return DIAG_DNS_POISON;
    /* A refused certificate with honest DNS: someone answered for the site
     * with a certificate this machine does not accept. */
    if (f->https_fail == DIAG_HTTPS_CERT)
        return DIAG_CERT;
    return DIAG_TLS_BLOCK;
}

int diag_bypassable(diag_t d) {
    /* DIAG_CERT too: one site refused while the control sites pass is
     * usually a block page served over TLS (an ISP's, or a DNS block page
     * we do not know yet) - a method search is worth it, as for TLS_BLOCK */
    return d == DIAG_DNS_POISON || d == DIAG_TLS_BLOCK || d == DIAG_CERT;
}

const char *diag_code(diag_t d) {
    switch (d) {
    case DIAG_OK:         return "ok";
    case DIAG_NO_DNS:     return "no_dns";
    case DIAG_DNS_POISON: return "dns_poison";
    case DIAG_TLS_BLOCK:  return "tls_block";
    case DIAG_IP_BLOCK:   return "ip_block";
    case DIAG_CERT:       return "cert";
    }
    return "?";
}

/* WinHTTP numbers (winhttp.h), spelled out: this file includes no system header. */
#define W_TIMEOUT                  12002ul
#define W_NAME_NOT_RESOLVED        12007ul
#define W_CANNOT_CONNECT           12029ul
#define W_CONNECTION_ERROR         12030ul
#define W_CERT_DATE_INVALID        12037ul
#define W_CERT_CN_INVALID          12038ul
#define W_INVALID_CA               12045ul
#define W_CERT_REV_FAILED          12057ul
#define W_SECURE_CHANNEL_ERROR     12157ul
#define W_INVALID_CERT             12169ul
#define W_CERT_REVOKED             12170ul
#define W_SECURE_FAILURE           12175ul
#define W_CERT_WRONG_USAGE         12179ul

diag_https_t diag_https_class(unsigned long err, unsigned long secure_flags, unsigned *cert_flags) {
    unsigned cf = (unsigned)(secure_flags & DIAG_CERT_ANY);
    diag_https_t r;
    if (err == 0) {
        cf = 0;
        r = DIAG_HTTPS_OK;
    } else {
        /* the specific certificate errors (synchronous WinHTTP reports them
         * directly; asynchronous mode as SECURE_FAILURE + flags) */
        switch (err) {
        case W_CERT_DATE_INVALID: cf |= DIAG_CERT_DATE;       break;
        case W_CERT_CN_INVALID:   cf |= DIAG_CERT_NAME;       break;
        case W_INVALID_CA:        cf |= DIAG_CERT_UNKNOWN_CA; break;
        case W_CERT_REV_FAILED:   cf |= DIAG_CERT_REV_FAILED; break;
        case W_INVALID_CERT:      cf |= DIAG_CERT_INVALID;    break;
        case W_CERT_REVOKED:      cf |= DIAG_CERT_REVOKED;    break;
        case W_CERT_WRONG_USAGE:  cf |= DIAG_CERT_USAGE;      break;
        default: break;
        }
        if (cf && (err == W_SECURE_FAILURE || err == W_CERT_DATE_INVALID || err == W_CERT_CN_INVALID ||
                   err == W_INVALID_CA || err == W_CERT_REV_FAILED || err == W_INVALID_CERT ||
                   err == W_CERT_REVOKED || err == W_CERT_WRONG_USAGE)) {
            r = DIAG_HTTPS_CERT;
        } else {
            /* certificate bits that came with another error (the request then
             * failed for that other reason) are not a certificate verdict */
            cf = 0;
            switch (err) {
            case W_TIMEOUT:              r = DIAG_HTTPS_TIMEOUT; break;
            case W_NAME_NOT_RESOLVED:    r = DIAG_HTTPS_NAME;    break;
            case W_CANNOT_CONNECT:       r = DIAG_HTTPS_CONNECT; break;
            case W_CONNECTION_ERROR:
            case W_SECURE_CHANNEL_ERROR:
            case W_SECURE_FAILURE:       r = DIAG_HTTPS_RESET;   break;   /* no certificate reason */
            default:                     r = DIAG_HTTPS_OTHER;   break;
            }
        }
    }
    if (cert_flags) *cert_flags = cf;
    return r;
}

const char *diag_https_code(diag_https_t h) {
    switch (h) {
    case DIAG_HTTPS_OK:      return "ok";
    case DIAG_HTTPS_CERT:    return "cert";
    case DIAG_HTTPS_RESET:   return "reset";
    case DIAG_HTTPS_TIMEOUT: return "timeout";
    case DIAG_HTTPS_CONNECT: return "connect";
    case DIAG_HTTPS_NAME:    return "name";
    case DIAG_HTTPS_OTHER:   return "other";
    }
    return "?";
}
