#pragma once
// PC version: SHA-256 through Windows (bcrypt), same calls as mbedTLS 2.x.
#include <cstddef>
#include <cstdint>
typedef struct {
  void *alg, *hash;
  uint8_t obj[1024];
} mbedtls_sha256_context;
void mbedtls_sha256_init(mbedtls_sha256_context *c);
int mbedtls_sha256_starts_ret(mbedtls_sha256_context *c, int is224);
int mbedtls_sha256_update_ret(mbedtls_sha256_context *c, const unsigned char *in, size_t n);
int mbedtls_sha256_finish_ret(mbedtls_sha256_context *c, unsigned char out[32]);
void mbedtls_sha256_free(mbedtls_sha256_context *c);
