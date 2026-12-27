#pragma once
// One connection per fresh device code. All PCM and acknowledgements are AEAD-protected.
// HTTP task owns the cipher contexts. No keys are exposed through HTTP, USB or logs.
#include <mbedtls/gcm.h>
#include <mbedtls/hkdf.h>
#include <mbedtls/platform_util.h>

struct Channel9 {
    mbedtls_gcm_context down,up;
    uint32_t seq=0;
    unsigned generation=0;
    bool derived=false;
    Channel9(){mbedtls_gcm_init(&down);mbedtls_gcm_init(&up);}
    ~Channel9(){mbedtls_gcm_free(&down);mbedtls_gcm_free(&up);}
    Channel9(const Channel9&)=delete;
    Channel9& operator=(const Channel9&)=delete;
    bool derive(const uint8_t* code,const uint8_t* salt){
        if(derived)return false;
        const auto *md=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
        if(!md)return false;
        auto part=[&](mbedtls_gcm_context &ctx,const char *label){
            uint8_t raw[16]{};
            bool ok=!mbedtls_hkdf(md,salt,32,code,40,(const uint8_t*)label,strlen(label),raw,sizeof raw)
                 &&!mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,raw,128);
            mbedtls_platform_zeroize(raw,sizeof raw);return ok;
        };
        derived=part(down,"Otto/9/down")&&part(up,"Otto/9/up");
        return derived;
    }
    void iv(uint8_t* v){
        memset(v,0,12);
        for(int i=0;i<4;i++)v[11-i]=uint8_t(seq>>(8*i));
    }
    bool open(const uint8_t *data,size_t n,uint8_t *out){
        uint8_t v[12];iv(v);
        if(!derived||seq>360000||n!=(seq?336u:20u))return false;
        return !mbedtls_gcm_auth_decrypt(&down,n-16,v,12,nullptr,0,data+n-16,16,data,out);
    }
    bool seal(const uint8_t *data,size_t n,uint8_t *out){
        if(!derived||seq>360000||n!=(seq?320u:4u))return false;
        uint8_t v[12];iv(v);
        bool ok=!mbedtls_gcm_crypt_and_tag(&up,MBEDTLS_GCM_ENCRYPT,n,v,12,nullptr,0,data,out,16,out+n);
        ++seq;return ok;
    }
};
