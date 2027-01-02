/* Recovered bounded menu text, independent of process locale. */
#include "mom_text.h"
#include <stddef.h>
#include <string.h>
static char pool[262144];
static size_t offsets[2048],count,used;
static const char *(*shared_intern)(const char *);
void mom_text_intern_with(const char *(*fn)(const char *)){shared_intern=fn;}
void mom_external_text_reset(void){count=used=0;}
static const char *intern(const char *s){
    if(shared_intern)return shared_intern(s);
    for(size_t i=0;i<count;i++)if(!strcmp(pool+offsets[i],s))return pool+offsets[i];
    size_t n=strlen(s)+1;if(count>=2048||n>sizeof(pool)-used)return "?";
    char *p=pool+used;memcpy(p,s,n);offsets[count++]=used;used+=n;return p;
}
static size_t decode(const unsigned char *p,size_t n,uint32_t *cp){
    unsigned a=p[0];if(a<128){*cp=a;return 1;}
    unsigned k=(a>=194&&a<=223)?2:(a>=224&&a<=239)?3:(a>=240&&a<=244)?4:0;
    if(!k||n<k)return 0;
    unsigned low=a==224?160:a==240?144:128,hi=a==237?159:a==244?143:191;
    if(p[1]<low||p[1]>hi)return 0;
    unsigned v=a&((1u<<(7-k))-1);
    for(unsigned j=1;j<k;j++){if((p[j]&192)!=128)return 0;v=v*64+(p[j]&63);}
    *cp=v;return k;
}
const char *mom_text(const char *in,unsigned max_characters){
    if(!in)return NULL;
    const unsigned char *s=(const unsigned char*)in;size_t n=strlen(in);if(n>1663)return NULL;
    char out[1664];size_t j=0;unsigned count_chars=0;
    for(size_t i=0;i<n;){uint32_t cp;size_t k=decode(s+i,n-i,&cp);
        if(!k||++count_chars>max_characters||(cp>=128&&cp<=159))return NULL;
        if(cp<=32||cp==127){if(j)out[j++]=' ';}else{memcpy(out+j,s+i,k);j+=k;}i+=k;
    }
    while(j&&out[j-1]==' ')--j;
    out[j]=0;return j?intern(out):NULL;
}
static uint32_t upper(uint32_t c){
    if(c<128)return c>='a'&&c<='z'?c-32:c;
    if(c>=224&&c<255&&c!=247)return c-32;
    if(c==255)return 376;
    if(c>=256&&c<384){
        if(c==305)return 'I';
        if(c==383)return 'S';
        if((c>=313&&c<329)||c>=377)return c+(c&1)-1;
        return (c&375)==304||c==329?c:c&382;
    }
    if(c>=945&&c<=971)return c==962?931:c-32;
    if(c==940)return 902;
    if(c>=941&&c<=943)return c-37;
    if(c==972)return 908;
    if(c>=973&&c<=974)return c-63;
    if(c>=1072&&c<1104)return c-32;
    if(c>=1104&&c<1120)return c-80;
    return c==1169?1168:c;
}
const char *mom_upper(const char *s){
    unsigned char out[1664];size_t n=strlen(s),j=0;
    for(size_t i=0;i<n;){
        uint32_t cp;size_t k=decode((const unsigned char*)s+i,n-i,&cp);
        if(!k)return NULL; /* callers have already validated */
        i+=k;cp=upper(cp);
        if(cp<128){out[j++]=(unsigned char)cp;}
        else if(cp<2048){out[j++]=192|(cp>>6);out[j++]=128|(cp&63);}
        else if(cp<65536){out[j++]=224|(cp>>12);out[j++]=128|((cp>>6)&63);out[j++]=128|(cp&63);}
        else {out[j++]=240|(cp>>18);out[j++]=128|((cp>>12)&63);out[j++]=128|((cp>>6)&63);out[j++]=128|(cp&63);}
    }
    out[j]=0;return intern((const char*)out);
}
static const struct {const char *s;uint32_t id;} ids[]={
    {"OFF",0xa090be2e},
    {"ON",0x13dc1da2},
    {"NO",0xef21c0c2},
    {"YES",0x30dbdb29},
    {"LOW",0xe1f9ab36},
    {"MEDIUM",0x3134d1fe},
    {"HIGH",0x208f9597},
    {"ULTRA",0x99ffb498},
    {"DEFAULT",0x38e6b4e4},
    {"CUSTOM",0x2acf00b1},
    {"NORMAL",0xf3222616},
    {"INVERTED",0x05478062},
    {"WEAK",0xe7b8332e},
    {"STRONG",0xd9709682},
    {"BASIC",0xaab9e5da},
    {"ADVANCED",0xe0b81607},
    {"FULL",0x3ba052b7},
    {"PERFORMANCE",0x5097df8c},
    {"BALANCED",0xe2135504},
    {"QUALITY",0x61f69557},
    {"GLOBAL",0x1d256a7b},
    {"ALWAYS",0xeccb0c50},
    {"DISABLED",0xe480cc2b},
    {"HIDDEN",0xaae829ed},
    {"VISIBLE",0xbcab6809},
    {"SMALL",0x818d7022},
    {"LARGE",0xf8c59d6a},
    {"SHORT",0xb008f033},
    {"DYNAMIC",0xf54d4908},
    {"HOLD",0x639ee7c1},
    {"PRESS",0x91b91dd3},
    {"TAP",0x26603652},
};
uint32_t mom_choice_id(const char *name){
    for(size_t i=0;i<sizeof(ids)/sizeof(*ids);i++)if(!strcmp(name,ids[i].s))return ids[i].id;
    return 0xc67c7faf;
}
