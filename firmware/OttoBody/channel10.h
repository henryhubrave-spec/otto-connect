#pragma once
// Numeric comparison. Web Crypto peer commits before seeing Otto's fresh public key.
// Only the derived comparison is rendered. Neither HTTP state nor USB carries it.
#include "channel9.h"
#include <mbedtls/ecdh.h>
#include <mbedtls/ecp.h>

struct Channel10 : Channel9 {
    using RNG=int(*)(void*,unsigned char*,size_t);
    bool owner=false,challenged=false,proved=false;
    uint8_t commitment[32]{},challenge[97]{};
    unsigned comparison=0;
    mbedtls_ecp_group group;
    mbedtls_mpi secret;
    Channel10(){mbedtls_ecp_group_init(&group);mbedtls_mpi_init(&secret);}
    ~Channel10(){clear();}
    void clear(){
        mbedtls_mpi_free(&secret);
        mbedtls_ecp_group_free(&group);
    }
    static bool hash(const uint8_t *p,size_t size,uint8_t *out){
        const auto *md=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
        return md&&!mbedtls_md(md,p,size,out);
    }
    bool start(const uint8_t* commit,RNG random){
        if(challenged)return false;
        memcpy(commitment,commit,32);
        mbedtls_ecp_point pub;mbedtls_ecp_point_init(&pub);
        size_t n=0;
        challenged=!mbedtls_ecp_group_load(&group,MBEDTLS_ECP_DP_SECP256R1)
            &&!mbedtls_ecdh_gen_public(&group,&secret,&pub,random,nullptr)
            &&!mbedtls_ecp_point_write_binary(&group,&pub,MBEDTLS_ECP_PF_UNCOMPRESSED,
                &n,challenge,65)&&n==65&&!random(nullptr,challenge+65,32);
        mbedtls_ecp_point_free(&pub);
        return challenged;
    }
    bool finish(const uint8_t *client,RNG random){
        uint8_t digest[32]{};
        if(!challenged||derived||client[0]!=4||!hash(client,97,digest)||memcmp(digest,commitment,32))return false;
        uint8_t transcript[204]{},salt[32]{},ikm[40]{},tag[4]{};
        memcpy(transcript,"OttoPair10",10);
        memcpy(transcript+10,client,97);
        memcpy(transcript+107,challenge,97);
        memcpy(ikm+32,"Otto/10!",8);
        mbedtls_mpi shared;mbedtls_mpi_init(&shared);
        mbedtls_ecp_point peer;mbedtls_ecp_point_init(&peer);
        const auto *md=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
        bool ok=md&&hash(transcript,sizeof transcript,salt)
            &&!mbedtls_ecp_point_read_binary(&group,&peer,client,65)
            &&!mbedtls_ecp_check_pubkey(&group,&peer)
            &&!mbedtls_ecdh_compute_shared(&group,&shared,&peer,&secret,random,nullptr)
            &&!mbedtls_mpi_write_binary(&shared,ikm,32)
            &&!mbedtls_hkdf(md,salt,32,ikm,40,(const uint8_t*)"Otto/10/check",13,tag,4)
            &&derive(ikm,salt);
        if(ok)comparison=((uint32_t(tag[0])<<24)|(uint32_t(tag[1])<<16)|(uint32_t(tag[2])<<8)|tag[3])%1000000;
        mbedtls_platform_zeroize(ikm,sizeof ikm);
        mbedtls_platform_zeroize(tag,sizeof tag);
        mbedtls_ecp_point_free(&peer);mbedtls_mpi_free(&shared);
        clear();challenged=false;
        return ok;
    }
};
