// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/* The reviewed stock periodic-hit contract for build 25480438. Inputs come
 * only from the admitted receiver and captured native field provenance. */
typedef struct HfnPulseCredit { uint32_t source,owner; uint64_t peer; } HfnPulseCredit;
typedef struct HfnPulsePlayer { uint64_t peer; uint32_t player,avatar; } HfnPulsePlayer;

/* Initial admission requires the original avatar. Continuation follows only
 * the same native roster player and peer, not their replacement avatar. */
static int HfnPulsePlayerMatches(const HfnPulseCredit* credit,uint32_t retained,const HfnPulsePlayer* live)
{
    return credit->peer && live->peer==credit->peer && live->player && live->player!=UINT32_MAX &&
        (retained ? live->player==retained : live->avatar==credit->owner);
}
typedef struct HfnPulseActor
{
    float position[3];
    uint32_t unit;
    float direction[3];
    uint32_t actor,material,damage,flags;
} HfnPulseActor;
typedef struct HfnPulsePose { float position[3],direction[3]; } HfnPulsePose;

_Static_assert(sizeof(HfnPulseCredit)==16 && offsetof(HfnPulseCredit,peer)==8,"Win64 native attribution");
_Static_assert(sizeof(HfnPulseActor)==44 && offsetof(HfnPulseActor,unit)==0xc &&
    offsetof(HfnPulseActor,actor)==0x1c && offsetof(HfnPulseActor,damage)==0x24,"Win64 native actor input");
_Static_assert(sizeof(HfnPulsePose)==24,"Win64 native pose input");

typedef struct HfnPulseInput
{
    HfnPulseCredit credit;
    uint32_t target,unit,material,actor,damage,emptyEntity,detached,soloZero;
    float scale, position[3], rotation[4];
} HfnPulseInput;

typedef struct HfnPulseWork
{
    int (*current)(void*);
    int (*room)(void*);
    void (*init)(uint64_t,void*,uint32_t,uint32_t,uint64_t,void*,uint64_t);
    float* (*values)(uint64_t,float*,void*);
    void (*produce)(uint64_t,float*,void*,uint32_t);
} HfnPulseWork;

static uint32_t HfnPulseU32(const void* p,size_t off) { uint32_t v; memcpy(&v,(const char*)p+off,4); return v; }
static uint64_t HfnPulseU64(const void* p,size_t off) { uint64_t v; memcpy(&v,(const char*)p+off,8); return v; }
static float HfnPulseF32(const void* p,size_t off) { float v; memcpy(&v,(const char*)p+off,4); return v; }
static void HfnPulseSetU32(void* p,size_t off,uint32_t v) { memcpy((char*)p+off,&v,4); }
static void HfnPulseSetF32(void* p,size_t off,float v) { memcpy((char*)p+off,&v,4); }

static int HfnPulseDirection(const HfnPulseInput* in,HfnPulseActor* src)
{
    for (unsigned i=0;i<3;++i) if (!isfinite(in->position[i])) return 0;
    memcpy(src->position,in->position,sizeof src->position);
    src->direction[2]=-1.f; /* reviewed stock no-zone direction */
    if (in->actor==UINT32_MAX) return 1;
    const float x=in->rotation[0],y=in->rotation[1],z=in->rotation[2],w=in->rotation[3];
    const float norm=x*x+y*y+z*z+w*w;
    if (!isfinite(norm) || norm<.99f || norm>1.01f) return 0;
    src->direction[0]=2.f*(x*y-w*z);
    src->direction[1]=w*w-x*x+y*y-z*z;
    src->direction[2]=2.f*(y*z+w*x);
    return 1;
}

static int HfnPulseHit(uint64_t queues,const HfnPulseWork* op,const HfnPulseInput* in,unsigned char* hit)
{
    HfnPulseActor src={.unit=in->unit,.actor=in->actor,.material=in->material,.damage=in->damage};
    if (!HfnPulseDirection(in,&src)) return 0;
    HfnPulsePose pose;
    memcpy(pose.position,src.position,sizeof pose.position);
    memcpy(pose.direction,src.direction,sizeof pose.direction);
    op->init(queues,hit,2,0,(uintptr_t)&in->credit,&src,(uintptr_t)&pose);
    if (HfnPulseU32(hit,0)!=2 || HfnPulseU32(hit,4)!=0 || HfnPulseU32(hit,0x20)!=in->target ||
        HfnPulseU32(hit,0x80)!=in->credit.source || HfnPulseU32(hit,0x100)!=in->credit.owner ||
        HfnPulseU64(hit,0x110)!=in->credit.peer ||
        ((in->detached&1u) && HfnPulseU32(hit,0x84)!=0x7fffu) ||
        ((in->detached&2u) && (HfnPulseU32(hit,0x104)!=0x7fffu || hit[0x108]))) return 0;
    const float damage=HfnPulseF32(hit,0x98)*in->scale;
    if (!isfinite(damage) || damage<=0.f || damage>=2147483648.f) return 0;
    HfnPulseSetU32(hit,8,1);
    hit[0x14]=1; /* native periodic event; ConsumeDamageEvent routes to target owner */
    HfnPulseSetF32(hit,0x94,1.f);
    HfnPulseSetF32(hit,0x98,damage);
    HfnPulseSetU32(hit,0xb8,0);
    HfnPulseSetF32(hit,0xbc,1.f);
    HfnPulseSetF32(hit,0xf8,.25f);
    return 1;
}

static int HfnPulseCreditEntity(uint32_t entity,unsigned detached,uint32_t empty)
{
    return detached ? entity==empty : entity && entity!=UINT32_MAX;
}

static int HfnPulseProduce(uint64_t queues,const HfnPulseWork* op,void* scope,const HfnPulseInput* in,float* carry)
{
    /* An admitted native solo hit keeps the native owner and peer zero. A
     * legitimately absent source keeps the normal no-source marker; never
     * emit it with no owner. */
    if (!queues || in->detached>3 ||
        (in->credit.peer ? in->soloZero!=0 : in->soloZero!=1 || (in->detached&2u)) ||
        !HfnPulseCreditEntity(in->credit.source,in->detached&1u,in->emptyEntity) ||
        !HfnPulseCreditEntity(in->credit.owner,in->detached&2u,in->emptyEntity) || !in->target || in->target==UINT32_MAX ||
        !in->unit || in->unit==UINT32_MAX || !isfinite(in->scale) || in->scale<=0.f ||
        !isfinite(*carry) || *carry<0.f || *carry>=1.f || !op->current(scope) || !op->room(scope)) return 0;
    _Alignas(16) unsigned char hit[0x118]={0};
    _Alignas(16) float values[9]={0};
    if (!HfnPulseHit(queues,op,in,hit) || op->values(0,values,hit)!=values || !isfinite(values[0]) ||
        values[0]<0.f || !isfinite(values[1]) || values[1]<0.f || !op->current(scope) || !op->room(scope)) return 0;
    const float total=values[0]+*carry;
    if (!isfinite(total) || total>=2147483648.f) return 0;
    *carry=total-floorf(total);
    if (total<1.f) return 0;
    values[0]=total;
    op->produce(queues,values,hit,0);
    return 1;
}
