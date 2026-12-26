// Seals and opens saved games with the encryption that comes with macOS (CommonCrypto), because Blood's own is young and was never checked by
// outsiders. Nothing here is invented: AES-256 in counter mode, then HMAC-SHA-256 over everything (encrypt, then authenticate), keys from
// HKDF-SHA-256 (RFC 5869), passwords through PBKDF2-HMAC-SHA-256.
#define __STDC_WANT_LIB_EXT1__ 1
#include <CommonCrypto/CommonCryptor.h>
#include <CommonCrypto/CommonHMAC.h>
#include <CommonCrypto/CommonKeyDerivation.h>
#include <Security/SecRandom.h>
#include <stdint.h>
#include <string.h>

enum { KEY = 32, SALT = 32, TAG = 32, WORD = 16 };

// So slow that trying out passwords costs somebody years. It is what OWASP asks for with SHA-256.
static const unsigned ROUNDS = 600000;

uint32_t keep_random(uint8_t *out, size_t n) { return SecRandomCopyBytes(kSecRandomDefault, n, out) == errSecSuccess; }

uint32_t keep_password(const uint8_t *word, size_t n, const uint8_t *salt, size_t salt_n, uint8_t *out, size_t out_n) {
    if (salt_n != WORD || out_n != KEY) return 0;
    return CCKeyDerivationPBKDF(kCCPBKDF2, (const char *)word, n, salt, salt_n, kCCPRFHmacAlgSHA256, ROUNDS, out, out_n) == kCCSuccess;
}

typedef struct { uint8_t lock[KEY], stamp[KEY], start[kCCBlockSizeAES128]; } Keys;

// Three keys for this one file, from the master key, the file's own random number and what the file is.
static void keys_for(Keys *k, const uint8_t *master, const uint8_t *salt, const uint8_t *about, size_t about_n) {
    uint8_t root[KEY], last[KEY], all[3 * KEY];
    CCHmac(kCCHmacAlgSHA256, salt, SALT, master, KEY, root);
    for (uint8_t i = 1; i <= 3; i++) {
        CCHmacContext h;
        CCHmacInit(&h, kCCHmacAlgSHA256, root, KEY);
        if (i > 1) CCHmacUpdate(&h, last, KEY);
        CCHmacUpdate(&h, about, about_n);
        CCHmacUpdate(&h, &i, 1);
        CCHmacFinal(&h, last);
        memcpy(all + (i - 1) * KEY, last, KEY);
    }
    memcpy(k->lock, all, KEY);
    memcpy(k->stamp, all + KEY, KEY);
    memcpy(k->start, all + 2 * KEY, sizeof k->start);
    memset_s(root, sizeof root, 0, sizeof root);
    memset_s(last, sizeof last, 0, sizeof last);
    memset_s(all, sizeof all, 0, sizeof all);
}

// Encrypts and decrypts, which is the same in counter mode.
static int run(const Keys *k, const uint8_t *in, size_t n, uint8_t *out) {
    CCCryptorRef c = NULL;
    if (CCCryptorCreateWithMode(kCCEncrypt, kCCModeCTR, kCCAlgorithmAES, ccNoPadding, k->start, k->lock, KEY, NULL, 0, 0, 0, &c) != kCCSuccess) return 0;
    size_t moved = 0;
    int good = CCCryptorUpdate(c, in, n, out, n, &moved) == kCCSuccess && moved == n;
    CCCryptorRelease(c);
    return good;
}

// The lengths go in too, so that nothing can wander from one part to the other.
static void stamp(const Keys *k, const uint8_t *about, size_t about_n, const uint8_t *in, size_t n, uint8_t *tag) {
    uint64_t sizes[2] = { about_n, n };
    CCHmacContext h;
    CCHmacInit(&h, kCCHmacAlgSHA256, k->stamp, KEY);
    CCHmacUpdate(&h, sizes, sizeof sizes);
    CCHmacUpdate(&h, about, about_n);
    CCHmacUpdate(&h, in, n);
    CCHmacFinal(&h, tag);
}

uint32_t keep_seal(const uint8_t *master, size_t master_n, const uint8_t *salt, size_t salt_n, const uint8_t *about, size_t about_n,
    const uint8_t *in, size_t n, uint8_t *out, size_t out_n) {
    if (master_n != KEY || salt_n != SALT || out_n != n + TAG) return 0;
    Keys k;
    keys_for(&k, master, salt, about, about_n);
    int good = run(&k, in, n, out);
    if (good) stamp(&k, about, about_n, out, n, out + n);
    memset_s(&k, sizeof k, 0, sizeof k);
    return good;
}

// Nothing is decrypted before the stamp was found to be right.
uint32_t keep_open(const uint8_t *master, size_t master_n, const uint8_t *salt, size_t salt_n, const uint8_t *about, size_t about_n,
    const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n) {
    if (master_n != KEY || salt_n != SALT || in_n != out_n + TAG) return 0;
    Keys k;
    uint8_t tag[TAG];
    keys_for(&k, master, salt, about, about_n);
    stamp(&k, about, about_n, in, out_n, tag);
    int good = timingsafe_bcmp(tag, in + out_n, TAG) == 0 && run(&k, in, out_n, out);
    memset_s(&k, sizeof k, 0, sizeof k);
    return good;
}

void keep_forget(uint8_t *bytes, size_t n) { memset_s(bytes, n, 0, n); }
