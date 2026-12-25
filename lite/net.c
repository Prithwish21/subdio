/* One HTTPS request at a time, over plain sockets with BearSSL.

   Weather Union no longer accepts the encryption built into Windows 8.1 and
   older, so Lite brings its own, and uses it everywhere. What runs on Windows 11
   is then the same code that runs on the oldest PC. Sockets, random numbers and
   the certificate store are loaded for a request and let go after it. */

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincrypt.h>
#include "bearssl.h"
#include "roots.h"

#define VERSION "0.3.1"

typedef struct {
    int status; /* 0 when there was no answer; then `problem` says why. */
    Problem problem;
    char *body; /* Part of `memory`, which the caller frees. */
    char *memory;
} Answer;

typedef struct {
    HMODULE dll;
    int (WSAAPI *start)(WORD, WSADATA *);
    int (WSAAPI *stop)(void);
    SOCKET (WSAAPI *open)(int, int, int);
    int (WSAAPI *close)(SOCKET);
    int (WSAAPI *connect)(SOCKET, const struct sockaddr *, int);
    int (WSAAPI *control)(SOCKET, long, u_long *);
    int (WSAAPI *select)(int, fd_set *, fd_set *, fd_set *, const struct timeval *);
    int (WSAAPI *option)(SOCKET, int, int, const char *, int);
    int (WSAAPI *send)(SOCKET, const char *, int, int);
    int (WSAAPI *receive)(SOCKET, char *, int, int);
    struct hostent *(WSAAPI *old_find)(const char *);
    int (WSAAPI *find)(const char *, const char *, const struct addrinfo *, struct addrinfo **);
    void (WSAAPI *forget)(struct addrinfo *);
} Sockets;

typedef struct {
    Sockets net;
    SOCKET socket;
    DWORD began;
    br_ssl_client_context client;
    br_x509_minimal_context x509;
    br_sslio_context io;
    unsigned char buffer[BR_SSL_BUFSIZE_MONO];
    unsigned char dn[1024]; /* For reading certificates. */
    size_t dn_length;
} Session;

enum { PATIENCE = 25000, LARGEST = 400000 };

static void *take(size_t size) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size); }
static void give(void *memory) { if (memory) HeapFree(GetProcessHeap(), 0, memory); }

static bool load_sockets(Sockets *net) {
    static const char *const names[] = {
        "WSAStartup", "WSACleanup", "socket", "closesocket", "connect", "ioctlsocket", "select", "setsockopt", "send", "recv",
        "gethostbyname", "getaddrinfo", "freeaddrinfo",
    };
    net->dll = LoadLibraryW(L"ws2_32.dll");
    if (!net->dll) return false;
    FARPROC *slot = (FARPROC *)(void *)&net->start;
    for (int i = 0; i < COUNT(names); i++) slot[i] = GetProcAddress(net->dll, names[i]);
    WSADATA about;
    return net->start && net->start(MAKEWORD(2, 2), &about) == 0;
}

static void unload_sockets(Sockets *net) {
    if (!net->dll) return;
    if (net->stop) net->stop();
    FreeLibrary(net->dll);
}

/* Connects without waiting for ever on an address that doesn't answer. */
static SOCKET try_address(Session *s, int family, const struct sockaddr *address, int length) {
    const Sockets *net = &s->net;
    SOCKET sock = net->open(family, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) return sock;
    u_long on = 1, off = 0;
    net->control(sock, FIONBIO, &on);
    net->connect(sock, address, length);
    fd_set done, failed;
    FD_ZERO(&done), FD_ZERO(&failed);
    done.fd_array[done.fd_count++] = sock;
    failed.fd_array[failed.fd_count++] = sock;
    struct timeval wait = { 7, 0 };
    if (net->select(0, NULL, &done, &failed, &wait) <= 0 || !done.fd_count) {
        net->close(sock);
        return INVALID_SOCKET;
    }
    net->control(sock, FIONBIO, &off);
    DWORD patience = 12000;
    net->option(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&patience, sizeof patience);
    net->option(sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&patience, sizeof patience);
    return sock;
}

static SOCKET dial(Session *s, const char *host) {
    const Sockets *net = &s->net;
    SOCKET sock = INVALID_SOCKET;
    if (net->find && net->forget) {
        struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *list = NULL;
        if (net->find(host, "443", &hints, &list)) return sock;
        int tries = 0;
        for (struct addrinfo *a = list; a && sock == INVALID_SOCKET && tries < 3; a = a->ai_next, tries++) {
            sock = try_address(s, a->ai_family, a->ai_addr, (int)a->ai_addrlen);
        }
        net->forget(list);
        return sock;
    }
    /* Windows 2000 has only the older call. */
    struct hostent *found = net->old_find(host);
    for (int i = 0; found && found->h_addr_list[i] && i < 3 && sock == INVALID_SOCKET; i++) {
        struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = 0xbb01 }; /* 443, highest byte first. */
        memcpy(&to.sin_addr, found->h_addr_list[i], 4);
        sock = try_address(s, AF_INET, (struct sockaddr *)&to, sizeof to);
    }
    return sock;
}

static bool out_of_time(const Session *s) { return GetTickCount() - s->began > PATIENCE; }

static int receive(void *context, unsigned char *data, size_t length) {
    Session *s = context;
    if (out_of_time(s)) return -1;
    int got = s->net.receive(s->socket, (char *)data, (int)length, 0);
    return got > 0 ? got : -1;
}

static int transmit(void *context, const unsigned char *data, size_t length) {
    Session *s = context;
    if (out_of_time(s)) return -1;
    int sent = s->net.send(s->socket, (const char *)data, (int)length, 0);
    return sent > 0 ? sent : -1;
}

static bool random_bytes(void *to, DWORD length) {
    HMODULE dll = LoadLibraryW(L"advapi32.dll");
    if (!dll) return false;
    BOOLEAN (WINAPI *modern)(void *, ULONG) = (void *)GetProcAddress(dll, "SystemFunction036"); /* RtlGenRandom, since XP. */
    bool done = modern && modern(to, length);
    if (!done) {
        BOOL (WINAPI *open)(HCRYPTPROV *, LPCSTR, LPCSTR, DWORD, DWORD) = (void *)GetProcAddress(dll, "CryptAcquireContextA");
        BOOL (WINAPI *fill)(HCRYPTPROV, DWORD, BYTE *) = (void *)GetProcAddress(dll, "CryptGenRandom");
        BOOL (WINAPI *close)(HCRYPTPROV, DWORD) = (void *)GetProcAddress(dll, "CryptReleaseContext");
        HCRYPTPROV provider;
        if (open && fill && close && open(&provider, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
            done = fill(provider, length, to);
            close(provider, 0);
        }
    }
    FreeLibrary(dll);
    return done;
}

static void set_up_tls(Session *s, const br_x509_trust_anchor *roots, size_t count, const char *host) {
    static const uint16_t suites[] = {
        /* ChaCha20 first: it is the quick one on a processor without AES instructions. */
        BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256, BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
        BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256, BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
        BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384, BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
    };
    br_ssl_client_context *c = &s->client;
    br_ssl_engine_context *e = &c->eng;
    br_x509_minimal_context *x = &s->x509;
    br_ssl_client_zero(c);
    br_ssl_engine_set_versions(e, BR_TLS12, BR_TLS12);
    br_ssl_engine_set_suites(e, suites, COUNT(suites));
    br_ssl_engine_set_ec(e, &br_ec_all_m31);
    br_ssl_engine_set_ecdsa(e, br_ecdsa_i31_vrfy_asn1);
    br_ssl_engine_set_rsavrfy(e, br_rsa_i31_pkcs1_vrfy);
    br_ssl_engine_set_hash(e, br_sha256_ID, &br_sha256_vtable);
    br_ssl_engine_set_hash(e, br_sha384_ID, &br_sha384_vtable);
    br_ssl_engine_set_hash(e, br_sha512_ID, &br_sha512_vtable);
    br_ssl_engine_set_prf_sha256(e, br_tls12_sha256_prf);
    br_ssl_engine_set_prf_sha384(e, br_tls12_sha384_prf);
    br_ssl_engine_set_aes_ctr(e, &br_aes_ct_ctr_vtable);
    br_ssl_engine_set_ghash(e, br_ghash_ctmul);
    br_ssl_engine_set_gcm(e, &br_sslrec_in_gcm_vtable, &br_sslrec_out_gcm_vtable);
    br_ssl_engine_set_chacha20(e, br_chacha20_ct_run);
    br_ssl_engine_set_poly1305(e, br_poly1305_ctmul_run);
    br_ssl_engine_set_chapol(e, &br_sslrec_in_chapol_vtable, &br_sslrec_out_chapol_vtable);

    br_x509_minimal_init(x, &br_sha256_vtable, roots, count);
    br_x509_minimal_set_rsa(x, br_rsa_i31_pkcs1_vrfy);
    br_x509_minimal_set_ecdsa(x, &br_ec_all_m31, br_ecdsa_i31_vrfy_asn1);
    br_x509_minimal_set_hash(x, br_sha256_ID, &br_sha256_vtable);
    br_x509_minimal_set_hash(x, br_sha384_ID, &br_sha384_vtable);
    br_x509_minimal_set_hash(x, br_sha512_ID, &br_sha512_vtable);
    Time now = unix_now();
    br_x509_minimal_set_time(x, 719528 + now / DAY, now % DAY); /* Counted from the year 0. */
    br_ssl_engine_set_x509(e, &x->vtable);

    unsigned char seed[32];
    if (random_bytes(seed, sizeof seed)) br_ssl_engine_inject_entropy(e, seed, sizeof seed);
    br_ssl_engine_set_buffer(e, s->buffer, sizeof s->buffer, 0);
    br_ssl_client_reset(c, host, 0);
    br_sslio_init(&s->io, e, receive, s, transmit, s);
}

/* Sends the request and reads the whole answer. Returns BearSSL's error, or 0. */
static int exchange(Session *s, const br_x509_trust_anchor *roots, size_t count, const char *host, const char *request, Answer *answer) {
    s->began = GetTickCount();
    s->socket = dial(s, host);
    if (s->socket == INVALID_SOCKET) return BR_ERR_IO;
    set_up_tls(s, roots, count, host);
    size_t room = 6000, length = 0;
    char *text = take(room + 1);
    int error = BR_ERR_IO;
    if (text && !br_sslio_write_all(&s->io, request, strlen(request)) && !br_sslio_flush(&s->io)) {
        for (;;) {
            int got = br_sslio_read(&s->io, text + length, room - length);
            if (got > 0) length += (size_t)got;
            text[length] = 0;
            answer->status = http_answer(text, length, got < 0, &answer->body);
            if (answer->status || got < 0) break;
            if (length == room) {
                char *more = room < LARGEST ? HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, text, room * 2 + 1) : NULL;
                if (!more) break;
                text = more, room *= 2;
            }
        }
    }
    if (answer->status) error = 0, answer->memory = text;
    else {
        int tls = br_ssl_engine_last_error(&s->client.eng);
        if (tls) error = tls;
        give(text);
    }
    s->net.close(s->socket);
    return error;
}

static void add_dn(void *context, const void *part, size_t length) {
    Session *s = context;
    if (s->dn_length + length <= sizeof s->dn) memcpy(s->dn + s->dn_length, part, length);
    s->dn_length += length;
}

/* A second opinion: the authorities this PC trusts. A virus scanner that looks
   into secure connections puts itself there, and so may a company. */
static br_x509_trust_anchor *windows_roots(Session *s, size_t *count) {
    HMODULE dll = LoadLibraryW(L"crypt32.dll");
    if (!dll) return NULL;
    HCERTSTORE (WINAPI *open)(HCRYPTPROV, LPCWSTR) = (void *)GetProcAddress(dll, "CertOpenSystemStoreW");
    PCCERT_CONTEXT (WINAPI *step)(HCERTSTORE, PCCERT_CONTEXT) = (void *)GetProcAddress(dll, "CertEnumCertificatesInStore");
    BOOL (WINAPI *close)(HCERTSTORE, DWORD) = (void *)GetProcAddress(dll, "CertCloseStore");
    HCERTSTORE store = open && step && close ? open(0, L"ROOT") : NULL;
    enum { MOST = 400 };
    br_x509_trust_anchor *roots = store ? take(MOST * sizeof *roots) : NULL;
    br_x509_decoder_context *decoder = take(sizeof *decoder);
    if (roots && decoder) {
        for (PCCERT_CONTEXT cert = NULL; (cert = step(store, cert));) {
            s->dn_length = 0;
            br_x509_decoder_init(decoder, add_dn, s);
            br_x509_decoder_push(decoder, cert->pbCertEncoded, cert->cbCertEncoded);
            br_x509_pkey *key = br_x509_decoder_get_pkey(decoder);
            if (!key || !br_x509_decoder_isCA(decoder) || s->dn_length > sizeof s->dn || *count == MOST) continue;
            bool rsa = key->key_type == BR_KEYTYPE_RSA;
            const unsigned char *a = rsa ? key->key.rsa.n : key->key.ec.q;
            size_t a_length = rsa ? key->key.rsa.nlen : key->key.ec.qlen, b_length = rsa ? key->key.rsa.elen : 0;
            unsigned char *kept = take(s->dn_length + a_length + b_length);
            if (!kept) break;
            memcpy(kept, s->dn, s->dn_length);
            memcpy(kept + s->dn_length, a, a_length);
            if (rsa) memcpy(kept + s->dn_length + a_length, key->key.rsa.e, b_length);
            br_x509_trust_anchor *root = &roots[(*count)++];
            root->dn.data = kept;
            root->dn.len = s->dn_length;
            root->flags = BR_X509_TA_CA;
            root->pkey = *key;
            if (rsa) root->pkey.key.rsa.n = kept + s->dn_length, root->pkey.key.rsa.e = kept + s->dn_length + a_length;
            else root->pkey.key.ec.q = kept + s->dn_length;
        }
    }
    give(decoder);
    if (store) close(store, 0);
    FreeLibrary(dll);
    return roots;
}

static Answer fetch(const char *host, const char *path, const char *key) {
    Answer answer = { .problem = OFFLINE };
    Session *s = take(sizeof *s);
    if (!s) return answer;
    char request[1024];
    Out out = OUT(request);
    put(&out, "GET "), put(&out, path);
    put(&out, " HTTP/1.1\r\nHost: "), put(&out, host);
    put(&out, "\r\nUser-Agent: SubdioLite/" VERSION "\r\nAccept: application/json\r\nConnection: close\r\n");
    if (key) put(&out, "X-Zomato-Api-Key: "), put(&out, key), put(&out, "\r\n");
    put(&out, "\r\n");
    if (load_sockets(&s->net)) {
        int error = exchange(s, TAs, TAs_NUM, host, request, &answer);
        if (error == BR_ERR_X509_NOT_TRUSTED) {
            size_t count = 0;
            br_x509_trust_anchor *roots = windows_roots(s, &count);
            if (count) error = exchange(s, roots, count, host, request, &answer);
            for (size_t i = 0; i < count; i++) give(roots[i].dn.data);
            give(roots);
        }
        if (error == BR_ERR_X509_EXPIRED) answer.problem = CLOCK;
        else if (error >= BR_ERR_X509_OK && error < 64) answer.problem = UNTRUSTED;
        else if (!error) answer.problem = FINE;
    }
    unload_sockets(&s->net);
    give(s);
    return answer;
}
