// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

#include "../include/VesselShim.h"

#include <stdlib.h>
#include <string.h>

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/pkcs12.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

#include <opus/opus_multistream.h>

#define VS_P12_PASSWORD "vessel"

static char* bio_to_string(BIO* bio) {
    char* data = NULL;
    long len = BIO_get_mem_data(bio, &data);
    char* out = malloc((size_t)len + 1);
    if (!out) return NULL;
    memcpy(out, data, (size_t)len);
    out[len] = '\0';
    return out;
}

static int make_p12(X509* cert, EVP_PKEY* key, uint8_t** p12_out, size_t* p12_len) {
    PKCS12* p12 = PKCS12_create(VS_P12_PASSWORD, "Vessel", key, cert, NULL, 0, 0, 0, 0, 0);
    if (!p12) return -1;
    int len = i2d_PKCS12(p12, NULL);
    if (len <= 0) { PKCS12_free(p12); return -1; }
    uint8_t* buf = malloc((size_t)len);
    uint8_t* cursor = buf;
    i2d_PKCS12(p12, &cursor);
    PKCS12_free(p12);
    *p12_out = buf;
    *p12_len = (size_t)len;
    return 0;
}

int vs_identity_generate(const char* common_name, vs_identity* out) {
    memset(out, 0, sizeof(*out));
    int rc = -1;
    EVP_PKEY* key = EVP_RSA_gen(2048);
    X509* cert = X509_new();
    BIO* certBio = BIO_new(BIO_s_mem());
    BIO* keyBio = BIO_new(BIO_s_mem());
    if (!key || !cert || !certBio || !keyBio) goto done;

    X509_set_version(cert, 2);
    ASN1_INTEGER_set(X509_get_serialNumber(cert), 0);
    X509_gmtime_adj(X509_getm_notBefore(cert), 0);
    X509_gmtime_adj(X509_getm_notAfter(cert), 60L * 60 * 24 * 365 * 20);
    X509_set_pubkey(cert, key);
    X509_NAME* name = X509_get_subject_name(cert);
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, (const unsigned char*)common_name, -1, -1, 0);
    X509_set_issuer_name(cert, name);
    if (!X509_sign(cert, key, EVP_sha256())) goto done;

    PEM_write_bio_X509(certBio, cert);
    PEM_write_bio_PrivateKey(keyBio, key, NULL, NULL, 0, NULL, NULL);
    out->cert_pem = bio_to_string(certBio);
    out->key_pem = bio_to_string(keyBio);
    if (!out->cert_pem || !out->key_pem) goto done;
    rc = make_p12(cert, key, &out->p12, &out->p12_len);

done:
    BIO_free(certBio);
    BIO_free(keyBio);
    X509_free(cert);
    EVP_PKEY_free(key);
    if (rc != 0) vs_identity_free(out);
    return rc;
}

int vs_identity_p12_from_pem(const char* cert_pem, const char* key_pem, uint8_t** p12, size_t* p12_len) {
    BIO* cb = BIO_new_mem_buf(cert_pem, -1);
    BIO* kb = BIO_new_mem_buf(key_pem, -1);
    X509* cert = PEM_read_bio_X509(cb, NULL, NULL, NULL);
    EVP_PKEY* key = PEM_read_bio_PrivateKey(kb, NULL, NULL, NULL);
    int rc = (cert && key) ? make_p12(cert, key, p12, p12_len) : -1;
    X509_free(cert);
    EVP_PKEY_free(key);
    BIO_free(cb);
    BIO_free(kb);
    return rc;
}

int vs_pem_to_der(const char* pem, uint8_t** der, size_t* der_len) {
    BIO* b = BIO_new_mem_buf(pem, -1);
    X509* cert = PEM_read_bio_X509(b, NULL, NULL, NULL);
    BIO_free(b);
    if (!cert) return -1;
    int len = i2d_X509(cert, NULL);
    if (len <= 0) { X509_free(cert); return -1; }
    uint8_t* buf = malloc((size_t)len);
    uint8_t* cursor = buf;
    i2d_X509(cert, &cursor);
    X509_free(cert);
    *der = buf;
    *der_len = (size_t)len;
    return 0;
}

void vs_identity_free(vs_identity* id) {
    free(id->cert_pem);
    free(id->key_pem);
    free(id->p12);
    memset(id, 0, sizeof(*id));
}

void vs_free(void* p) { free(p); }

struct vs_opus {
    OpusMSDecoder* dec;
};

vs_opus* vs_opus_create(int sample_rate, int channels, int streams, int coupled_streams, const unsigned char* mapping) {
    int err = 0;
    OpusMSDecoder* d = opus_multistream_decoder_create(sample_rate, channels, streams, coupled_streams, mapping, &err);
    if (!d || err != OPUS_OK) return NULL;
    vs_opus* out = malloc(sizeof(*out));
    out->dec = d;
    return out;
}

int vs_opus_decode(vs_opus* dec, const unsigned char* data, int len, int16_t* pcm, int frame_size) {
    // A NULL packet asks libopus for packet-loss concealment, which is what
    // moonlight-common-c delivers for a lost audio frame.
    return opus_multistream_decode(dec->dec, data, len, pcm, frame_size, 0);
}

void vs_opus_destroy(vs_opus* dec) {
    if (!dec) return;
    opus_multistream_decoder_destroy(dec->dec);
    free(dec);
}

struct vs_opus_enc {
    OpusEncoder* enc;
};

vs_opus_enc* vs_opus_enc_create(int sample_rate, int channels, int bitrate_bps) {
    int err = 0;
    OpusEncoder* e = opus_encoder_create(sample_rate, channels, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
    if (!e || err != OPUS_OK) return NULL;
    opus_encoder_ctl(e, OPUS_SET_BITRATE(bitrate_bps));
    opus_encoder_ctl(e, OPUS_SET_VBR(0));
    vs_opus_enc* out = malloc(sizeof(*out));
    if (!out) { opus_encoder_destroy(e); return NULL; }
    out->enc = e;
    return out;
}

int vs_opus_enc_encode(vs_opus_enc* enc, const int16_t* pcm, int frame_size, uint8_t* out, int max_out) {
    return opus_encode(enc->enc, pcm, frame_size, out, max_out);
}

void vs_opus_enc_destroy(vs_opus_enc* enc) {
    if (!enc) return;
    opus_encoder_destroy(enc->enc);
    free(enc);
}
