/* GODS OF THE ABYSS - Fase 1: Reino dos Mortos (PS2SDK + gsKit) */
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <libpad.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <math.h>
#include <string.h>

#define MAXE 8
#define MAXP 160
#define ARENA 22.0f
#define RGB(r,g,b) GS_SETREG_RGBAQ(r,g,b,0x80,0)

static GSGLOBAL *gs;
static char padbuf[256] __attribute__((aligned(64)));
static float camx,camz,camyaw,cs,sn,shake;
static int tick;

/* ---------- render 3D (projecao por software) ---------- */
typedef struct { float x,y,z; } V;
static V view(V p){
    float dx=p.x-camx, dz=p.z-camz, dy=p.y-5.0f;
    float x=dx*cs-dz*sn, z=dx*sn+dz*cs;
    V o={x, dy*0.94f+z*0.34f, z*0.94f-dy*0.34f};
    return o;
}
/* recorta no plano proximo e desenha */
static void tri(V a,V b,V c,u64 col){
    V in[3]={view(a),view(b),view(c)}, out[4]; int i,n=0;
    for(i=0;i<3;i++){
        V p=in[i], q=in[(i+1)%3];
        if(p.z>=1) out[n++]=p;
        if((p.z>=1)!=(q.z>=1)){
            float t=(1-p.z)/(q.z-p.z);
            V m={p.x+(q.x-p.x)*t, p.y+(q.y-p.y)*t, 1};
            out[n++]=m;
        }
    }
    float sx[4],sy[4]; int iz[4];
    for(i=0;i<n;i++){
        sx[i]=320+out[i].x*480/out[i].z;
        sy[i]=224-out[i].y*440/out[i].z;
        iz[i]=(int)(60000/out[i].z);
    }
    for(i=1;i+1<n;i++)
        gsKit_prim_triangle_3d(gs,sx[0],sy[0],iz[0],sx[i],sy[i],iz[i],sx[i+1],sy[i+1],iz[i+1],col);
}
static void quad(V a,V b,V c,V d,u64 col){ tri(a,b,c,col); tri(a,c,d,col); }

/* caixa girada em yaw, com sombreamento por face; (ox,oz) = deslocamento local */
static void box(float x,float y,float z,float yaw,float ox,float oz,float w,float h,float d,int r,int g,int b){
    V v[8]; int i; float c=cosf(yaw), s=sinf(yaw);
    for(i=0;i<8;i++){
        float lx=ox+((i&1)?w:-w)/2, lz=oz+((i&4)?d:-d)/2;
        v[i].x=x+lx*c+lz*s; v[i].z=z-lx*s+lz*c; v[i].y=y+((i&2)?h:0);
    }
    #define F(a,b_,c_,d_,k) quad(v[a],v[b_],v[c_],v[d_],RGB(r*k/10,g*k/10,b*k/10))
    F(2,3,7,6,10); F(0,1,3,2,8); F(4,5,7,6,6); F(0,4,6,2,7); F(1,5,7,3,5);
    #undef F
}

/* ---------- fonte 3x5 e HUD ---------- */
static const unsigned short font[26]={0x2BED,0x6BAE,0x3923,0x6B6E,0x79A7,0x79A4,0x396B,0x5BED,0x7497,0x126A,0x5BAD,0x4927,0x5FED,
0x6B6D,0x2B6A,0x6BA4,0x2B73,0x6BAD,0x388E,0x7492,0x5B6F,0x5B6A,0x5BFD,0x5AAD,0x5A92,0x72A7};
static void rect(float x,float y,float w,float h,u64 c){ gsKit_prim_sprite(gs,x,y,x+w,y+h,65535,c); }
static void text(const char *s,float y,float k,u64 c){
    float x=320-strlen(s)*4*k/2; int i;
    for(;*s;s++,x+=4*k) if(*s>='A'&&*s<='Z')
        for(i=0;i<15;i++) if(font[*s-'A']&(1<<(14-i))) rect(x+(i%3)*k,y+(i/3)*k,k,k,c);
}

/* ---------- entidades ---------- */
typedef struct { float x,z,yaw,hp,max,t,cd; int alive,state,hit,boss; } E;
enum { IDLE, WIND, STRIKE, CHARGE, STUN };
static E en[MAXE];
static struct { float x,z,yaw,hp,mp,rage,fury,atk,dodge,inv; int combo,heavy,swing,block; float dmg,maxhp,regen; } P;
static struct { float x,y,z,vx,vy,vz,life; int r,g,b; } pt[MAXP];
static struct { float x,z,vx,vz,life; int id; } wave_p;
static float ringr,ringx,ringz; static int ringhit;
static int scene,wave,pn,swingid=1;
enum { TITLE, PLAY, UPGRADE, WIN, LOSE };

static float rnd(void){ static unsigned s=12345; s=s*1103515245+12345; return ((s>>16)&1023)/1023.0f; }
static void burst(float x,float y,float z,int n,int r,int g,int b){
    while(n--){ int i=pn++%MAXP;
        pt[i].x=x; pt[i].y=y; pt[i].z=z; pt[i].vx=(rnd()-.5f)*.2f; pt[i].vy=rnd()*.18f; pt[i].vz=(rnd()-.5f)*.2f;
        pt[i].life=20+rnd()*20; pt[i].r=r; pt[i].g=g; pt[i].b=b; }
}
static void spawn(void){
    int i,n = wave<3 ? wave+2 : 1;
    memset(en,0,sizeof(en));
    for(i=0;i<n;i++){ E *e=&en[i];
        e->alive=1; e->boss=(wave==3); e->x=(i-(n-1)/2.0f)*5; e->z=12; e->yaw=3.14f;
        e->hp=e->max= e->boss?900: 50+wave*20; e->cd=60+i*25; }
}
static void reset(void){
    memset(&P,0,sizeof(P)); P.z=-12; P.hp=P.maxhp=100; P.mp=50; P.dmg=1; P.regen=.04f;
    wave=0; camyaw=0; ringr=0; wave_p.life=0; spawn();
}
static void damage(E *e,float d){
    d*=P.dmg*(P.fury>0?2:1); e->hp-=d; P.rage+=d*.15f; if(P.rage>100)P.rage=100;
    burst(e->x,e->boss?2.5f:1.2f,e->z,8,255,120,20);
    if(!e->boss){ e->state=STUN; e->t=18; e->x+=sinf(P.yaw)*.6f; e->z+=cosf(P.yaw)*.6f; }
    if(e->hp<=0){ e->alive=0; P.hp=fminf(P.maxhp,P.hp+8); P.mp=fminf(100,P.mp+15); burst(e->x,1,e->z,40,150,40,255); }
}
static void hurt(float d){
    if(P.inv>0) return;
    if(P.block){ d*=.2f; burst(P.x,1.3f,P.z,6,200,200,255); }
    P.hp-=d; P.inv=30; shake=10; if(P.hp<=0) scene=LOSE;
}

/* ---------- logica ---------- */
static void player(struct padButtonStatus *pad,int held,int press){
    float mx=(pad->ljoy_h-128)/128.0f, mz=-(pad->ljoy_v-128)/128.0f;
    if(fabsf(mx)<.25f)mx=0; if(fabsf(mz)<.25f)mz=0;
    if(held&PAD_LEFT)mx=-1; if(held&PAD_RIGHT)mx=1; if(held&PAD_UP)mz=1; if(held&PAD_DOWN)mz=-1;
    float wx=mx*cs+mz*sn, wz=-mx*sn+mz*cs, m=sqrtf(wx*wx+wz*wz);
    if(m>1){wx/=m;wz/=m;}
    if(P.inv>0)P.inv--; if(P.atk>0)P.atk--; if(P.fury>0)P.fury--;
    P.mp=fminf(100,P.mp+P.regen);
    P.block=(held&PAD_L1) && P.dodge<=0 && P.atk<=0;
    if(m>.2f && P.atk<=0) P.yaw=atan2f(wx,wz);
    if(P.dodge>0){ P.dodge--; P.x+=sinf(P.yaw)*.35f; P.z+=cosf(P.yaw)*.35f; }
    else if(!P.block){ float v=P.atk>0?.03f:(P.fury>0?.2f:.14f); P.x+=wx*v; P.z+=wz*v; }

    if(held&PAD_R1){ /* poderes */
        if((press&PAD_SQUARE)&&P.mp>=20){ P.mp-=20; wave_p.x=P.x; wave_p.z=P.z; wave_p.vx=sinf(P.yaw)*.5f; wave_p.vz=cosf(P.yaw)*.5f; wave_p.life=45; wave_p.id=++swingid; }
        if((press&PAD_CIRCLE)&&P.mp>=35){ int i; P.mp-=35; P.inv=30; shake=12; burst(P.x,1,P.z,100,130,30,220);
            for(i=0;i<MAXE;i++) if(en[i].alive && hypotf(en[i].x-P.x,en[i].z-P.z)<7) damage(&en[i],45); }
        if((press&PAD_TRIANGLE)&&P.rage>=100){ P.rage=0; P.fury=480; burst(P.x,1,P.z,80,255,220,60); }
    } else {
        if((press&PAD_CIRCLE)&&P.dodge<=0){ P.dodge=14; P.inv=20; P.atk=0; }
        if((press&(PAD_SQUARE|PAD_TRIANGLE))&&P.atk<=6&&P.dodge<=0){
            P.heavy=(press&PAD_TRIANGLE)!=0;
            P.combo=(P.atk>0)?(P.combo+1)%3:0;
            P.swing=P.heavy?34:(P.combo==2?26:18); P.atk=P.swing; swingid++;
        }
    }
    if(P.atk>0 && (int)P.atk==P.swing/2){
        int i; float reach=P.heavy?4.2f:3.2f, d=P.heavy?28:(P.combo==2?22:12);
        for(i=0;i<MAXE;i++){ E *e=&en[i]; if(!e->alive)continue;
            float dx=e->x-P.x, dz=e->z-P.z, l=hypotf(dx,dz), r=reach+(e->boss?1.5f:0);
            if(l<r && (dx*sinf(P.yaw)+dz*cosf(P.yaw))>(P.combo==2||P.heavy?-.3f:.3f)*l) damage(e,d); }
    }
    if(hypotf(P.x,P.z)>ARENA){ float k=ARENA/hypotf(P.x,P.z); P.x*=k; P.z*=k; }
}
static void enemies(void){
    int i,j,alive=0;
    for(i=0;i<MAXE;i++){ E *e=&en[i]; if(!e->alive)continue; alive++;
        float dx=P.x-e->x, dz=P.z-e->z, d=hypotf(dx,dz)+.001f;
        int phase= !e->boss?0: e->hp>600?1: e->hp>300?2:3;
        float range=e->boss?4.0f:2.0f;
        if(e->state==IDLE){
            e->yaw=atan2f(dx,dz); e->cd--;
            if(d>range*.8f){ float v=e->boss?.05f+phase*.015f:.06f; e->x+=dx/d*v; e->z+=dz/d*v; }
            if(e->boss && phase>=2 && e->cd<=0 && d>7){ e->state=WIND; e->t=50; e->hit=1; }
            else if(e->cd<=0 && d<range){ e->state=WIND; e->t=e->boss?42-phase*6:32; e->hit=0; }
        } else if(--e->t<=0){
            if(e->state==WIND){
                if(e->hit){ e->state=CHARGE; e->t=45; e->hit=0; }
                else { e->state=STRIKE; e->t=20;
                    if(d<range+.8f) hurt(e->boss?14+phase*4:8);
                    if(e->boss && phase==3){ ringr=1; ringx=e->x; ringz=e->z; ringhit=0; shake=14; } }
            } else { e->cd=e->boss?80-phase*15:70+rnd()*50; e->state=IDLE; }
        }
        if(e->state==CHARGE){ e->x+=sinf(e->yaw)*.38f; e->z+=cosf(e->yaw)*.38f;
            if(d<2.5f&&!e->hit){ hurt(22); e->hit=1; }
            if(hypotf(e->x,e->z)>ARENA){ e->state=STUN; e->t=100; shake=15; burst(e->x,1,e->z,40,120,100,80); } }
        for(j=0;j<MAXE;j++) if(j!=i && en[j].alive){ float ax=e->x-en[j].x, az=e->z-en[j].z, l=hypotf(ax,az);
            if(l<1.6f&&l>.01f){ e->x+=ax/l*.04f; e->z+=az/l*.04f; } }
        if(hypotf(e->x,e->z)>ARENA){ float k=ARENA/hypotf(e->x,e->z); e->x*=k; e->z*=k; }
        if(wave_p.life>0 && e->hit!=-wave_p.id && hypotf(e->x-wave_p.x,e->z-wave_p.z)<2.5f){ damage(e,35); wave_p.life=0; }
    }
    if(wave_p.life>0){ wave_p.life--; wave_p.x+=wave_p.vx; wave_p.z+=wave_p.vz; burst(wave_p.x,1,wave_p.z,3,80,200,255); }
    if(ringr>0){ ringr+=.3f; burst(ringx+sinf(ringr*9)*ringr,.2f,ringz+cosf(ringr*9)*ringr,4,255,80,0);
        if(!ringhit && P.dodge<=0 && fabsf(hypotf(P.x-ringx,P.z-ringz)-ringr)<.6f){ hurt(15); ringhit=1; }
        if(ringr>16) ringr=0; }
    if(!alive && scene==PLAY) scene = wave==3 ? WIN : UPGRADE;
}

/* ---------- desenho ---------- */
static void humanoid(float x,float z,float yaw,float s,int r,int g,int b,float swing){
    float step=sinf(tick*.2f)*.15f*s;
    box(x,0,z,yaw,-.25f*s, step,.3f*s,.9f*s,.35f*s,r/2,g/2,b/2);
    box(x,0,z,yaw, .25f*s,-step,.3f*s,.9f*s,.35f*s,r/2,g/2,b/2);
    box(x,.9f*s,z,yaw,0,0,.9f*s,1.0f*s,.5f*s,r,g,b);
    box(x,1.95f*s,z,yaw,0,0,.5f*s,.5f*s,.5f*s,200,150,120);
    box(x,1.0f*s,z,yaw-swing,.65f*s,.1f,.25f*s,.8f*s,.25f*s,r,g,b);
}
static void draw_world(void){
    int i,j;
    for(i=-6;i<6;i++) for(j=-6;j<6;j++){ float x=i*4,z=j*4; int c=((i+j)&1)?46:34;
        V a={x,0,z},b={x+4,0,z},d={x+4,0,z+4},e={x,0,z+4}; quad(a,b,d,e,RGB(c,c-6,c+4)); }
}
static void draw(void){
    int i;
    float tx=P.x, tz=P.z;
    cs=cosf(camyaw); sn=sinf(camyaw);
    camx=tx-sn*11+(rnd()-.5f)*shake*.03f; camz=tz-cs*11;
    /* chao primeiro, sem Z, para evitar falhas em poligonos grandes */
    gsKit_set_test(gs,GS_ZTEST_OFF); draw_world(); gsKit_set_test(gs,GS_ZTEST_ON);
    for(i=0;i<12;i++){ float a=i*.5236f, x=sinf(a)*25, z=cosf(a)*25; /* colunas goticas */
        box(x,0,z,a,0,0,2.4f,.8f,2.4f,90,80,95);
        box(x,.8f,z,a,0,0,1.4f,(i%3)?8:4,1.4f,75,68,88);
        if(i%3) box(x,8.8f,z,a,0,0,2.2f,.7f,2.2f,110,30,40);
        box(x,(i%3)?9.5f:4.8f,z,tick*.05f,0,0,.5f,.6f+rnd()*.4f,.5f,255,120+(int)(rnd()*80),20); }
    humanoid(P.x,P.z,P.yaw,1, P.fury>0?255:110, P.fury>0?190:30, 40, P.atk>0?(P.atk/P.swing)*4-2:0);
    if(!((int)P.inv&4)){ /* espada infernal */
        float a=P.yaw+(P.atk>0?(P.atk/P.swing)*4.5f-2.2f:.5f);
        box(P.x,1.2f,P.z,a,.2f,P.heavy&&P.atk>0?2.2f:1.7f,.18f,.18f,P.heavy&&P.atk>0?2.8f:2.0f,255,140,30);
        if(P.atk>0) burst(P.x+sinf(a)*2.3f,1.3f,P.z+cosf(a)*2.3f,2,255,90,0);
    }
    if(P.block) box(P.x,.6f,P.z,P.yaw,0,.8f,1.4f,1.5f,.1f,90,130,255);
    for(i=0;i<MAXE;i++){ E *e=&en[i]; if(!e->alive)continue;
        int w=e->state==WIND && (tick&4);
        float s=e->boss?2.3f:1;
        humanoid(e->x,e->z,e->yaw,s, w?255:(e->boss?120:80), w?255:(e->boss?60:100), e->boss?30:75, e->state==STRIKE?1.8f:0);
        if(e->boss){ /* chifres e machado */
            box(e->x,5.5f,e->z,e->yaw,-.9f,0,.35f,1.2f,.35f,230,220,190);
            box(e->x,5.5f,e->z,e->yaw, .9f,0,.35f,1.2f,.35f,230,220,190);
            box(e->x,2.5f,e->z,e->yaw,1.9f,1.2f,.3f,.3f,3.2f,90,60,30);
            box(e->x,2.0f,e->z,e->yaw,1.9f,2.6f,.25f,1.6f,1.2f,170,170,180); }
    }
    for(i=0;i<MAXP;i++) if(pt[i].life>0){ pt[i].life--; pt[i].x+=pt[i].vx; pt[i].y+=pt[i].vy; pt[i].z+=pt[i].vz; pt[i].vy-=.006f;
        box(pt[i].x,pt[i].y,pt[i].z,camyaw,0,0,.14f,.14f,.02f,pt[i].r,pt[i].g,pt[i].b); }

    gsKit_set_test(gs,GS_ZTEST_OFF);
    if(scene!=TITLE){
        rect(30,24,P.maxhp*1.8f,12,RGB(40,10,10)); rect(30,24,fmaxf(0,P.hp)*1.8f,12,RGB(200,30,30));
        rect(30,40,P.mp*1.6f,8,RGB(40,90,220)); rect(30,52,P.rage*1.6f,8,P.rage>=100&&(tick&8)?RGB(255,255,255):RGB(220,170,20));
        if(wave==3&&en[0].alive){ text("MINOTAURO ANCESTRAL",390,3,RGB(230,200,160)); rect(100,412,en[0].hp*.49f,12,RGB(180,20,60)); }
    }
    if(scene==TITLE){ text("GODS OF THE ABYSS",110,7,RGB(230,60,30)); text("REINO DOS MORTOS",170,4,RGB(200,200,200)); text("APERTE START",340,4,RGB(255,220,80)); }
    if(scene==UPGRADE){ text("EVOLUA KAEL",100,6,RGB(255,220,80)); text("ESQUERDA  FORCA",170,4,RGB(255,120,80)); text("CIMA  VIDA",205,4,RGB(120,255,120)); text("DIREITA  MAGIA",240,4,RGB(100,160,255)); }
    if(scene==WIN){ text("VITORIA",150,9,RGB(255,220,80)); text("APERTE START",300,4,RGB(255,255,255)); }
    if(scene==LOSE){ text("VOCE CAIU",150,9,RGB(220,20,20)); text("APERTE START",300,4,RGB(255,255,255)); }
    gsKit_set_test(gs,GS_ZTEST_ON);
}

int main(void){
    struct padButtonStatus pad; int old=0,analog=0;
    SifInitRpc(0);
    SifLoadModule("rom0:SIO2MAN",0,NULL); SifLoadModule("rom0:PADMAN",0,NULL);
    padInit(0); padPortOpen(0,0,padbuf);
    gs=gsKit_init_global();
    gs->PSM=GS_PSM_CT24; gs->PSMZ=GS_PSMZ_16S; gs->ZBuffering=GS_SETTING_ON;
    dmaKit_init(D_CTRL_RELE_OFF,D_CTRL_MFD_OFF,D_CTRL_STS_UNSPEC,D_CTRL_STD_OFF,D_CTRL_RCYC_8,1<<DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs); gsKit_mode_switch(gs,GS_ONESHOT);
    reset(); scene=TITLE;
    for(;;){
        int state=padGetState(0,0), held=0, press;
        memset(&pad,0,sizeof(pad)); pad.ljoy_h=pad.ljoy_v=pad.rjoy_h=128;
        if(state==PAD_STATE_STABLE||state==PAD_STATE_FINDCTP1){
            if(!analog){ padSetMainMode(0,0,PAD_MMODE_DUALSHOCK,PAD_MMODE_LOCK); analog=1; }
            if(padRead(0,0,&pad)) held=0xffff^pad.btns;
        }
        press=held&~old; old=held; tick++;
        if(shake>0)shake--;
        if(scene==PLAY){
            float r=(pad.rjoy_h-128)/128.0f; if(fabsf(r)>.25f) camyaw+=r*.04f;
            cs=cosf(camyaw); sn=sinf(camyaw);
            player(&pad,held,press); enemies();
        } else if(scene==UPGRADE){
            int ok=1;
            if(press&PAD_LEFT) P.dmg+=.25f;
            else if(press&PAD_UP) P.maxhp+=30;
            else if(press&PAD_RIGHT) P.regen+=.05f;
            else ok=0;
            if(ok){ wave++; P.hp=P.maxhp; spawn(); scene=PLAY; }
        } else if(press&PAD_START){ reset(); scene=PLAY; }
        gsKit_clear(gs,RGB(22,6,14));
        draw();
        gsKit_queue_exec(gs); gsKit_sync_flip(gs);
    }
    return 0;
}
