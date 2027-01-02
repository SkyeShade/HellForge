#ifndef VPM_LEGACY_BINDING_MAP_H
#define VPM_LEGACY_BINDING_MAP_H
#include <stdint.h>
#include <string.h>
/* The original importer used this mapping for single pad buttons. */
static inline unsigned vpm_legacy_mapping_words(const char *p,uint32_t out[16][5])
{
    static const uint8_t pad[16]={4,5,6,7,8,9,12,15,10,13,11,14,0,1,2,3};
    unsigned count=0;
    if(!p || !*p) return 0;
    for(;;){
        if(count==16 || p[0]==0 || p[1]!=':') return 0;
        char device=*p; p+=2;
        if(*p<'0'||*p>'9') return 0;
        unsigned index=0;
        while(*p>='0'&&*p<='9'){
            index=index*10u+(unsigned)(*p++-'0');
            if(index>255) return 0;
        }
        if(*p++!='@')return 0;
        const char *end=strchr(p,'|');
        size_t len=end?(size_t)(end-p):strlen(p);
        unsigned trigger;
        if(len==5 && !memcmp(p,"press",5))trigger=0;
        else if(len==7 && !memcmp(p,"release",7))trigger=1;
        else if(len==4 && !memcmp(p,"hold",4))trigger=2;
        else return 0;
        unsigned flags,code;
        if(device=='k'&&index>=8){flags=0xff43;code=index+49;}
        else if(device=='m'&&index<5){flags=0xff44;code=index|32;}
        else if(device=='p'&&index<16){flags=0xff42;code=pad[index]+16;}
        else return 0;
        out[count][0]=flags|(index<<20)|(trigger<<16);
        out[count][1]=code;out[count][2]=trigger;out[count][3]=0;out[count][4]=0;
        ++count;
        if(!end)return count;
        p=end+1;
    }
}
#endif
