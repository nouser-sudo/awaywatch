#pragma once
// PC version: AES-128 encryption of single blocks (recognising the paired
// phone's private addresses), in plain C++.
#include <cstdint>
#define MBEDTLS_AES_ENCRYPT 1
#define MBEDTLS_AES_DECRYPT 0
typedef struct {
  uint32_t rk[44];
} mbedtls_aes_context;
void mbedtls_aes_init(mbedtls_aes_context *c);
int mbedtls_aes_setkey_enc(mbedtls_aes_context *c, const unsigned char *key, unsigned keybits);
int mbedtls_aes_crypt_ecb(mbedtls_aes_context *c, int mode, const unsigned char in[16], unsigned char out[16]);
