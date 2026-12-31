/* Saves as the PSP writes them: decrypts SAVEDATA files with the key the game passes, and checks the result against the hash in
 * PARAM.SFO. The method follows PPSSPP's sceChnnlsv.cpp and SavedataParam.cpp (GPL-2.0-or-later), on the recomp's libkirk. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kirk_engine.h"

static KirkState s_k; static int s_up;
static const uint8_t K198C[16] = {0xFA,0xAA,0x50,0xEC,0x2F,0xDE,0x54,0x93,0xAD,0x14,0xB2,0xCE,0xA5,0x30,0x05,0xDF}, K19BC[16] = {0xCB,0x15,0xF4,0x07,0xF9,0x6A,0x52,0x3C,0x04,0xB9,0xB2,0xEE,0x5C,0x53,0xFA,0x86},
    K19CC[16] = {0x70,0x44,0xA3,0xAE,0xEF,0x5D,0xA5,0xF2,0x85,0x7F,0xF2,0xD6,0x94,0xF5,0x36,0x3B}, K19DC[16] = {0xEC,0x6D,0x29,0x59,0x26,0x35,0xA5,0x7F,0x97,0x2A,0x0D,0xBC,0xA3,0x26,0x33,0x00},
    K199C[16] = {0x36,0xA5,0x3E,0xAC,0xC5,0x26,0x9E,0xA3,0x83,0xD9,0xEC,0x25,0x6C,0x48,0x48,0x72}, K19AC[16] = {0xD8,0xC0,0xB0,0xF3,0x3E,0x6B,0x76,0x85,0xFD,0xFB,0x4D,0x7D,0x45,0x1E,0x92,0x03};
static void xor16(uint8_t *d, const uint8_t *s) { for (int i = 0; i < 16; i++) d[i] ^= s[i]; }

/* AES-CBC with one of the chip's keys, in place, the first IV zero; b: 20 bytes of header, then the data */
static int aes(uint8_t *b, int n, int key, int enc) {
    int h[5] = { enc ? KIRK_MODE_ENCRYPT_CBC : KIRK_MODE_DECRYPT_CBC, 0, 0, key, n }; memcpy(b, h, 20);
    static uint8_t o[2048 + 40]; if (kirk_sceUtilsBufferCopyWithRange(&s_k, o, n + 20, b, n + 20, enc ? KIRK_CMD_ENCRYPT_IV_0 : KIRK_CMD_DECRYPT_IV_0)) return -1;
    memcpy(enc ? b + 20 : b, enc ? o + 20 : o, (size_t)n); return 0; }
static int mac_step(uint8_t *b, int n, uint8_t *r, int key) { xor16(b + 20, r); if (aes(b, n, key, 1)) return -1; memcpy(r, b + 20 + n - 16, 16); return 0; }
static void dbl(uint8_t *a) { const int c = a[0] & 0x80 ? 135 : 0; for (int i = 0; i < 15; i++) a[i] = (uint8_t)(a[i] << 1 | a[i + 1] >> 7); a[15] = (uint8_t)(a[15] << 1 ^ c); }
/* a CMAC over the whole file, tied to the game's key; n a multiple of 16 */
static int mac(int mode, const uint8_t *d, int n, const uint8_t *key, uint8_t *out) {
    const int k = mode == 1 ? 3 : mode == 3 ? 12 : 16; uint8_t b[2048 + 40], r[16] = { 0 }, sub[16]; int at = 0;
    while (n - at > 16) { int m = n - at - 16; if (m > 2048) m = 2048; memcpy(b + 20, d + at, (size_t)m); if (mac_step(b, m, r, k)) return -1; at += m; }
    memset(b + 20, 0, 16); if (aes(b, 16, k, 1)) return -1; memcpy(sub, b + 20, 16); dbl(sub);
    memcpy(b + 20, d + at, 16); xor16(b + 20, sub); if (mac_step(b, 16, r, k)) return -1;
    if (mode == 3) xor16(r, K198C); else if (mode == 5) xor16(r, K19BC);
    if (key) { xor16(r, key); memcpy(b + 20, r, 16); if (aes(b, 16, k, 1)) return -1; memcpy(r, b + 20, 16); }
    memcpy(out, r, 16); return 0; }
/* counter mode: the stream is the decryption of (seed, 1), (seed, 2)...; d: the data after the 16-byte start value iv */
static int cipher(int mode, const uint8_t *iv, uint8_t *d, int n, const uint8_t *key) {
    const int type = mode == 1 ? 83 : mode == 3 ? 87 : 100, k = mode == 1 ? 4 : mode == 3 ? 14 : 18; uint8_t b[2048 + 40], seed[16]; uint32_t c = 1;
    memcpy(b + 20, iv, 16); if (key) xor16(b + 20, key); if (type == 87) xor16(b + 20, K19AC); else if (type == 100) xor16(b + 20, K19DC);
    if (aes(b, 16, k, 0)) return -1; memcpy(seed, b, 16); if (type == 87) xor16(seed, K199C); else if (type == 100) xor16(seed, K19CC);
    for (int at = 0; at < n;) { int m = n - at; if (m > 2048) m = 2048; uint8_t prev[16] = { 0 }; if (c > 1) { const uint32_t p = c - 1; memcpy(prev, seed, 12); memcpy(prev + 12, &p, 4); }
        for (int i = 0; i < m; i += 16, c++) { memcpy(b + 20 + i, seed, 12); memcpy(b + 32 + i, &c, 4); }
        if (aes(b, m, type, 0)) return -1; xor16(b, prev); for (int i = 0; i < m; i++) d[at + i] ^= b[i]; at += m; }
    return 0; }
/* the file's hash in PARAM.SFO (SAVEDATA_FILE_LIST: 13 bytes of name, 16 of hash, 3 empty) */
static int sfo_hash(const char *sfo, const char *name, uint8_t *h) {
    uint8_t b[8192]; FILE *f = fopen(sfo, "rb"); if (!f) return 0; const size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0; if (n < 20) return 0;
    uint32_t ks, vs, c; memcpy(&ks, b + 8, 4); memcpy(&vs, b + 12, 4); memcpy(&c, b + 16, 4);
    for (uint32_t i = 0; i < c && 36 + 16 * i <= n; i++) { uint16_t ko; uint32_t len, vo; memcpy(&ko, b + 20 + 16 * i, 2); memcpy(&len, b + 24 + 16 * i, 4); memcpy(&vo, b + 32 + 16 * i, 4);
        if ((uint64_t)ks + ko >= n || strcmp((char *)b + ks + ko, "SAVEDATA_FILE_LIST")) continue;
        for (uint32_t o = 0; o + 32 <= len && (uint64_t)vs + vo + o + 32 <= n; o += 32) if (!strncmp((char *)b + vs + vo + o, name, 13)) { memcpy(h, b + vs + vo + o + 13, 16); for (int j = 0; j < 16; j++) if (h[j]) return 1; return 0; } }
    return 0; }
/* d: a whole save file, decrypted in place. Returns the plain size; 0: not encrypted (no hash); -1: encrypted, but neither key nor method fits */
long save_decrypt(const char *sfo, const char *name, uint8_t *d, long n, const uint8_t *key) {
    uint8_t want[16], got[16]; if (!sfo_hash(sfo, name, want)) return 0; if (n <= 16 || n % 16) return -1;
    if (!s_up) { kirk_init(&s_k); s_up = 1; }
    static const int modes[] = { 5, 3, 1 }; for (int i = 0; i < 3; i++) for (int nokey = 0; nokey < 2; nokey++) { const uint8_t *k = nokey ? NULL : key;
        if (mac(modes[i], d, (int)n, k, got) || memcmp(got, want, 16)) continue; uint8_t iv[16]; memcpy(iv, d, 16);
        if (cipher(modes[i], iv, d + 16, (int)n - 16, k)) return -1; memmove(d, d + 16, (size_t)n - 16); fprintf(stderr, "save: %s decrypted, checksum right (method %d%s)\n", name, modes[i], nokey ? ", no key" : ""); 
            { const char *m = getenv("YS7_SAVEMAP"); float x[4] = { 0, 0, 0, 1 }; const int np = m && strlen(m) >= 7 ? sscanf(m + 7, ":%f,%f,%f", x, x + 1, x + 2) : -1; if (np >= 0) for (long i = 0; i + 40 < n; i++) if (!memcmp(d + i, "map/mp_", 7) && d[i + 11] == '/') { memcpy(d + i + 4, m, 7); memcpy(d + i + 12, m, 7); if (np == 3 && i >= 0x67f4) for (int k = 0; k < 3; k++) memcpy(d + i - 0x67f4 + 0x1054 + 16 * k, x, 16); }
              if (m) { const long e = n - 24; uint32_t t = 0, u = 0, w; for (long i = 0; i < e; i += 4) { memcpy(&w, d + i, 4); t += w; u += ~w; } memcpy(d + e, &t, 4); memcpy(d + e + 4, &u, 4); } }     /* the game's own checksum: sum of all words, sum of their inverses */
                /* YS7_SAVEMAP=mp_1101:<x>,<y>,<z>: a test starts in this map, at this place */
            { const char *o = getenv("YS7_SAVEOUT"); FILE *q = o ? fopen(o, "wb") : NULL; if (q) { fwrite(d, 1, (size_t)n - 16, q); fclose(q); } } return n - 16; }     /* YS7_SAVEOUT=<file>: the plain save, for tests */
    return -1; }
