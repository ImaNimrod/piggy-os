#ifndef LIBSHA2_H
#define LIBSHA2_H

#include <stddef.h>
#include <stdint.h>

#define SHA256_DIGEST_SIZE  32
#define SHA512_DIGEST_SIZE  64

#define SHA256_BLOCK_SIZE   64
#define SHA512_BLOCK_SIZE   128

#ifdef __cplusplus
extern "C" {
#endif

struct sha256_ctx {
    uint32_t state[8];
    uint64_t bit_count;
    uint8_t buffer[SHA256_BLOCK_SIZE];
    size_t buffer_len;
};

struct sha512_ctx {
    uint64_t state[8];
    uint64_t bit_count_hi;
    uint64_t bit_count_lo;
    uint8_t buffer[SHA512_BLOCK_SIZE];
    size_t buffer_len;
};

void sha256_init(struct sha256_ctx* ctx);
void sha256_update(struct sha256_ctx* ctx, const void* data, size_t len);
void sha256_final(struct sha256_ctx* ctx, uint8_t digest[SHA256_DIGEST_SIZE]);

void sha512_init(struct sha512_ctx* ctx);
void sha512_update(struct sha512_ctx* ctx, const void* data, size_t len);
void sha512_final(struct sha512_ctx* ctx, uint8_t digest[SHA512_DIGEST_SIZE]);

#ifdef __cplusplus
}
#endif

#endif /* LIBSHA2_H */
