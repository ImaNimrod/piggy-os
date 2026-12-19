#include <endian.h>
#include <string.h>

#include <sha2.h>

#define ROTR64(x, n) (((x) >> (n)) | ((x) << (64 - (n))))

#define CH(x, y, z)  (((x) & (y)) ^ (~(x) & (z)))
#define MAJ(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))

#define SIGMA0(x) (ROTR64(x, 28) ^ ROTR64(x, 34) ^ ROTR64(x, 39))
#define SIGMA1(x) (ROTR64(x, 14) ^ ROTR64(x, 18) ^ ROTR64(x, 41))

#define sigma0(x) (ROTR64(x, 1) ^ ROTR64(x, 8) ^ ((x) >> 7))
#define sigma1(x) (ROTR64(x, 19) ^ ROTR64(x, 61) ^ ((x) >> 6))

static const uint64_t K[80] = {
    0x428a2f98d728ae22, 0x7137449123ef65cd,
    0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc,
    0x3956c25bf348b538, 0x59f111f1b605d019,
    0x923f82a4af194f9b, 0xab1c5ed5da6d8118,
    0xd807aa98a3030242, 0x12835b0145706fbe,
    0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2,
    0x72be5d74f27b896f, 0x80deb1fe3b1696b1,
    0x9bdc06a725c71235, 0xc19bf174cf692694,
    0xe49b69c19ef14ad2, 0xefbe4786384f25e3,
    0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65,
    0x2de92c6f592b0275, 0x4a7484aa6ea6e483,
    0x5cb0a9dcbd41fbd4, 0x76f988da831153b5,
    0x983e5152ee66dfab, 0xa831c66d2db43210,
    0xb00327c898fb213f, 0xbf597fc7beef0ee4,
    0xc6e00bf33da88fc2, 0xd5a79147930aa725,
    0x06ca6351e003826f, 0x142929670a0e6e70,
    0x27b70a8546d22ffc, 0x2e1b21385c26c926,
    0x4d2c6dfc5ac42aed, 0x53380d139d95b3df,
    0x650a73548baf63de, 0x766a0abb3c77b2a8,
    0x81c2c92e47edaee6, 0x92722c851482353b,
    0xa2bfe8a14cf10364, 0xa81a664bbc423001,
    0xc24b8b70d0f89791, 0xc76c51a30654be30,
    0xd192e819d6ef5218, 0xd69906245565a910,
    0xf40e35855771202a, 0x106aa07032bbd1b8,
    0x19a4c116b8d2d0c8, 0x1e376c085141ab53,
    0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8,
    0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb,
    0x5b9cca4f7763e373, 0x682e6ff3d6b2b8a3,
    0x748f82ee5defb2fc, 0x78a5636f43172f60,
    0x84c87814a1f0ab72, 0x8cc702081a6439ec,
    0x90befffa23631e28, 0xa4506cebde82bde9,
    0xbef9a3f7b2c67915, 0xc67178f2e372532b,
    0xca273eceea26619c, 0xd186b8c721c0c207,
    0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178,
    0x06f067aa72176fba, 0x0a637dc5a2c898a6,
    0x113f9804bef90dae, 0x1b710b35131c471b,
    0x28db77f523047d84, 0x32caab7b40c72493,
    0x3c9ebe0a15c9bebc, 0x431d67c49c100d4c,
    0x4cc5d4becb3e42b6, 0x597f299cfc657e2a,
    0x5fcb6fab3ad6faec, 0x6c44198c4a475817,
};

static inline uint64_t load_be64(const void* ptr) {
    uint64_t value;
    memcpy(&value, ptr, sizeof(value));
    return be64toh(value);
}

static inline void store_be64(void* ptr, uint64_t value) {
    value = htobe64(value);
    memcpy(ptr, &value, sizeof(value));
}

static void sha512_transform(struct sha512_ctx* ctx, const uint8_t block[128]) {
    uint64_t w[80];

    for (unsigned i = 0; i < 16; i++) {
        w[i] = load_be64(block + i * 8);
    }

    for (unsigned i = 16; i < 80; i++) {
        w[i] = sigma1(w[i - 2]) + w[i - 7] + sigma0(w[i - 15]) + w[i - 16];
    }

    uint64_t a = ctx->state[0];
    uint64_t b = ctx->state[1];
    uint64_t c = ctx->state[2];
    uint64_t d = ctx->state[3];
    uint64_t e = ctx->state[4];
    uint64_t f = ctx->state[5];
    uint64_t g = ctx->state[6];
    uint64_t h = ctx->state[7];

    for (unsigned i = 0; i < 80; i++) {
        uint64_t t1 = h + SIGMA1(e) + CH(e, f, g) + K[i] + w[i];
        uint64_t t2 = SIGMA0(a) + MAJ(a, b, c);

        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

void sha512_init(struct sha512_ctx* ctx) {
    static const uint64_t initial_state[8] = {
        0x6a09e667f3bcc908,
        0xbb67ae8584caa73b,
        0x3c6ef372fe94f82b,
        0xa54ff53a5f1d36f1,
        0x510e527fade682d1,
        0x9b05688c2b3e6c1f,
        0x1f83d9abfb41bd6b,
        0x5be0cd19137e2179,
    };

    memcpy(ctx->state, initial_state, sizeof(initial_state));

    ctx->bit_count_hi = 0;
    ctx->bit_count_lo = 0;
    ctx->buffer_len = 0;
}


void sha512_update(struct sha512_ctx* ctx, const void* data, size_t len) {
    const uint8_t* input = data;

    uint64_t bits = (uint64_t) len << 3;
    uint64_t old = ctx->bit_count_lo;

    ctx->bit_count_lo += bits;
    ctx->bit_count_hi += ((uint64_t) len >> 61) + (ctx->bit_count_lo < old);

    if (ctx->buffer_len != 0) {
        size_t n = SHA512_BLOCK_SIZE - ctx->buffer_len;
        if (n > len) {
            n = len;
        }

        memcpy(ctx->buffer + ctx->buffer_len, input, n);

        ctx->buffer_len += n;
        input += n;
        len -= n;

        if (ctx->buffer_len == SHA512_BLOCK_SIZE) {
            sha512_transform(ctx, ctx->buffer);
            ctx->buffer_len = 0;
        }
    }

    while (len >= SHA512_BLOCK_SIZE) {
        sha512_transform(ctx, input);

        input += SHA512_BLOCK_SIZE;
        len -= SHA512_BLOCK_SIZE;
    }

    if (len != 0) {
        memcpy(ctx->buffer, input, len);
        ctx->buffer_len = len;
    }
}

void sha512_final(struct sha512_ctx* ctx, uint8_t digest[SHA512_DIGEST_SIZE]) {
    uint64_t bit_count_hi = ctx->bit_count_hi;
    uint64_t bit_count_lo = ctx->bit_count_lo;

    ctx->buffer[ctx->buffer_len++] = 0x80;

    if (ctx->buffer_len > 112) {
        memset(ctx->buffer + ctx->buffer_len, 0, SHA512_BLOCK_SIZE - ctx->buffer_len);

        sha512_transform(ctx, ctx->buffer);
        ctx->buffer_len = 0;
    }

    memset(ctx->buffer + ctx->buffer_len, 0, 112 - ctx->buffer_len);

    store_be64(ctx->buffer + 112, bit_count_hi);
    store_be64(ctx->buffer + 120, bit_count_lo);

    sha512_transform(ctx, ctx->buffer);

    for (unsigned i = 0; i < 8; i++) {
        store_be64(digest + i * 8, ctx->state[i]);
    }

    memset(ctx, 0, sizeof(struct sha512_ctx));
}
