/* xtfast.c: Xtensa LX7 interpreter for single functions of an ESP32-S3 image. Same idea as xtemu.py, about 300 times faster
 * and with more instructions. Built and wrapped by xtfast.py. Windowed calls are recursive; ROM soft-float is done natively.
 * madd.s/msub.s are fused (one rounding), as the Xtensa ISA defines them. An unknown instruction stops with an error. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
typedef uint32_t u32; typedef int32_t i32; typedef uint8_t u8;
#define RAM0 0x3fc80000u
#define RAMSZ 0x80000u
static u8 fw[4<<20], ram[RAMSZ]; static u32 fwlen; static struct{u32 va,off,len;} seg[32]; static int nseg;
static float f[16]; static u32 br, sar; char xt_err[256]; u32 xt_now_ms; uint64_t xt_count, xt_limit=50000000; static u32 cur;
static struct{u32 a,r;} stub[256]; static int nstub;
#define LOGN 256
static struct{u32 a, arg[6];} logc[LOGN]; int xt_ncalls;
#define FAIL(...) do{ if(!xt_err[0]) snprintf(xt_err,sizeof xt_err,__VA_ARGS__); return 0; }while(0)
static u8 *ptr(u32 a,int n,int w){
  if(a>=RAM0 && a+n<=RAM0+RAMSZ) return ram+(a-RAM0);
  if(!w) for(int i=0;i<nseg;i++) if(a>=seg[i].va && a+n<=seg[i].va+seg[i].len) return fw+seg[i].off+(a-seg[i].va);
  if(!xt_err[0]) snprintf(xt_err,sizeof xt_err,"bad %s %#x size %d at pc %#x",w?"write":"read",a,n,cur);
  static u8 dummy[8]; memset(dummy,0,8); return dummy; }
static u32 rd(u32 a,int n){ if(n>1&&a%n&&!xt_err[0]) snprintf(xt_err,sizeof xt_err,"unaligned read %#x at %#x",a,cur);
  u32 v=0; memcpy(&v,ptr(a,n,0),n); return v; }
static void wr(u32 a,u32 v,int n){ if(n>1&&a%n&&!xt_err[0]) snprintf(xt_err,sizeof xt_err,"unaligned write %#x at %#x",a,cur);
  memcpy(ptr(a,n,1),&v,n); }
static float bf(u32 b){ float x; memcpy(&x,&b,4); return x; }
static u32 fb(float x){ u32 b; if(x!=x) return 0x7fc00000; memcpy(&b,&x,4); return b; }
static double dd(u32 lo,u32 hi){ uint64_t v=(uint64_t)hi<<32|lo; double d; memcpy(&d,&v,8); return d; }
static void sd(u32*c,double d){ uint64_t v; if(d!=d) v=0x7ff8000000000000ull; else memcpy(&v,&d,8); c[10]=(u32)v; c[11]=v>>32; }
int xt_init(const u8*b,u32 n){ if(n>sizeof fw) return -1; memset(fw,0,sizeof fw); memcpy(fw,b,n); fwlen=n; nseg=fw[1]; u32 o=24;
  memset(ram,0,sizeof ram);
  for(int i=0;i<nseg;i++){ u32 va,l; memcpy(&va,fw+o,4); memcpy(&l,fw+o+4,4); o+=8; seg[i].va=va; seg[i].off=o; seg[i].len=l;
    if(va>=RAM0&&va+l<=RAM0+RAMSZ) memcpy(ram+(va-RAM0),fw+o,l); o+=l; }
  nstub=0; xt_err[0]=0; return 0; }
void xt_stub(u32 a,u32 r){ for(int i=0;i<nstub;i++) if(stub[i].a==a){stub[i].r=r;return;} stub[nstub].a=a; stub[nstub++].r=r; }
u32 xt_rd(u32 a,int n){ return rd(a,n); }
void xt_wr(u32 a,u32 v,int n){ wr(a,v,n); }
void xt_get(u32 a,u8*b,u32 n){ memcpy(b,ptr(a,n,0),n); }
void xt_put(u32 a,const u8*b,u32 n){ memcpy(ptr(a,n,1),b,n); }
void xt_call_log(int i,u32*o){ o[0]=logc[i].a; memcpy(o+1,logc[i].arg,24); }
static int native(u32 t,u32*a){          /* a[10..15] are the outgoing arguments, a[10],a[11] the result */
  switch(t){
  case 0x40377540: a[10]=xt_now_ms; return 1;                                  /* milliseconds since boot */
  case 0x4038a528: a[10]=xt_now_ms; return 1;                                  /* log timestamp */
  case 0x40002274: a[10]=fb(bf(a[10])/bf(a[11])); return 1;                    /* __divsf3 */
  case 0x400022a4: sd(a,(double)bf(a[10])); return 1;                          /* __extendsfdf2 */
  case 0x4000252c: a[10]=fb((float)dd(a[10],a[11])); return 1;                 /* __truncdfsf2 */
  case 0x40002184: sd(a,dd(a[10],a[11])+dd(a[12],a[13])); return 1;            /* __adddf3 */
  case 0x40002418: sd(a,dd(a[10],a[11])*dd(a[12],a[13])); return 1;            /* __muldf3 */
  case 0x40002250: sd(a,dd(a[10],a[11])/dd(a[12],a[13])); return 1;            /* __divdf3 */
  case 0x40002334: sd(a,(double)(i32)a[10]); return 1;                         /* __floatsidf */
  case 0x4000231c: { int64_t v=(int64_t)((uint64_t)a[11]<<32|a[10]); sd(a,(double)v); return 1; }   /* __floatdidf */
  case 0x400013f8: { u32 n=0; while(rd(a[10]+n,1)&&!xt_err[0]) n++; a[10]=n; return 1; }                            /* strlen */
  case 0x400023dc: { double x=dd(a[10],a[11]),y=dd(a[12],a[13]); a[10]= x!=x||y!=y?1: x<y?-1: x>y; return 1; }   /* __ltdf2 */
  case 0x400023b8: { double x=dd(a[10],a[11]),y=dd(a[12],a[13]); a[10]= x!=x||y!=y?1: x<y?-1: x>y; return 1; }   /* __ledf2 */
  case 0x400023a0: { double x=dd(a[10],a[11]),y=dd(a[12],a[13]); a[10]= x!=x||y!=y?-1: x<y?-1: x>y; return 1; }  /* __gtdf2 */
  case 0x4000258c: { double x=dd(a[10],a[11]),y=dd(a[12],a[13]); a[10]= x!=x||y!=y; return 1; }                  /* __unorddf2 */
  case 0x400011f4: { u32 n=a[12]; static u8 tmp[65536]; if(n>sizeof tmp) FAIL("memcpy too large"); memcpy(tmp,ptr(a[11],n,0),n); memcpy(ptr(a[10],n,1),tmp,n); return 1; }
  case 0x400011e8: memset(ptr(a[10],a[12],1),a[11],a[12]); return 1;
  case 0x42129dd8: a[10]=fb(sqrtf(bf(a[10]))); return 1;                       /* sqrtf (3.0.0): correctly rounded */
  }
  return 0; }
static const i32 b4c[16]={-1,1,2,3,4,5,6,7,8,10,12,16,32,64,128,256}; static const u32 b4u[16]={32768,65536,2,3,4,5,6,7,8,10,12,16,32,64,128,256};
static i32 sx(u32 v,int n){ return (i32)(v<<(32-n))>>(32-n); }
static u32 trunc32(double v,int uns){ if(v!=v) return uns?0xffffffffu:0x7fffffffu; v=trunc(v);
  if(uns) return v<0?(v<-2147483648.0?0x80000000u:(u32)(i32)v): v>4294967295.0?0xffffffffu:(u32)v;
  return v>2147483647.0?0x7fffffffu: v<-2147483648.0?0x80000000u:(u32)(i32)v; }
static int run(u32 pc,u32*a,int depth);
static int docall(u32 t,u32*a,int depth){
  for(int i=0;i<nstub;i++) if(stub[i].a==t){ if(xt_ncalls<LOGN){ logc[xt_ncalls].a=t; memcpy(logc[xt_ncalls].arg,a+10,24);} xt_ncalls++; a[10]=stub[i].r; return 1; }
  if(native(t,a)) return 1; if(xt_err[0]) return 0;
  if(depth>60) FAIL("call depth"); u32 c[16]; memset(c,0,sizeof c); c[1]=a[1]; memcpy(c+2,a+10,24);
  if(!run(t,c,depth+1)) return 0; memcpy(a+10,c+2,24); return 1; }
static int run(u32 pc,u32*a,int depth){
  u32 lbeg=0,lend=0,lcnt=0;
  for(;;){ cur=pc; if(xt_err[0]) return 0; if(++xt_count>xt_limit) FAIL("runaway at %#x",pc);
    u32 w=0; memcpy(&w,ptr(pc,3,0),3); int o=w&15,t=w>>4&15,s=w>>8&15,r=w>>12&15,o1=w>>16&15,o2=w>>20&15; u32 i8=w>>16&255; u32 n=pc+(o>=8?2:3);
    #define BAD FAIL("op %06x at %#x",w,pc)
    #define BRB(c) do{ if(c) n=pc+4+sx(i8,8); }while(0)
    switch(o){
    case 0: switch(o1){
      case 0: switch(o2){
        case 0: if(r==0){ int m=t>>2,nn=t&3; if(m==2&&nn==1) return 1; if(m==2&&nn==2){ n=a[s]; break; } if(m==3&&nn==2){ if(!docall(a[s],a,depth)) return 0; break; } BAD; }
                if(r==1){ a[t]=a[s]; break; } if(r==2) break; BAD;
        case 1:a[r]=a[s]&a[t];break; case 2:a[r]=a[s]|a[t];break; case 3:a[r]=a[s]^a[t];break;
        case 4: if(r==0) sar=a[s]&31; else if(r==1) sar=32-(a[s]&31); else if(r==2) sar=(a[s]&3)*8; else if(r==4) sar=s|(t&1)<<4;
                else if(r==15) a[t]=a[s]?__builtin_clz(a[s]):32; else BAD; break;
        case 6: if(s==0) a[r]=-a[t]; else if(s==1) a[r]=(i32)a[t]<0?-a[t]:a[t]; else BAD; break;
        case 8: case 9: case 10: case 11: a[r]=(a[s]<<(o2-8))+a[t]; break;
        case 12: case 13: case 14: case 15: a[r]=(a[s]<<(o2-12))-a[t]; break;
        default: BAD; } break;
      case 1: switch(o2){
        case 0: case 1: { int sa=32-(t|(o2&1)<<4); a[r]=sa==32?0:a[s]<<sa; break; }
        case 2: case 3: a[r]=(i32)a[t]>>(s|(o2&1)<<4); break; case 4: a[r]=a[t]>>s; break;
        case 8: a[r]=(u32)(((uint64_t)a[s]<<32|a[t])>>sar); break; case 9: a[r]=sar>=32?0:a[t]>>sar; break;
        case 10: a[r]=sar==0?0:(u32)(((uint64_t)a[s]<<32)>>sar); break; case 11: a[r]=(i32)a[t]>>(sar>31?31:sar); break;
        case 12: a[r]=(a[s]&0xffff)*(a[t]&0xffff); break; case 13: a[r]=(i32)(int16_t)a[s]*(i32)(int16_t)a[t]; break; default: BAD; } break;
      case 2: switch(o2){
        case 0: br=(br&~(1u<<r))|((br>>s&1)&(br>>t&1))<<r; break; case 2: br=(br&~(1u<<r))|((br>>s&1)|(br>>t&1))<<r; break;
        case 6:a[r]=a[s]<a[t];break; case 7:a[r]=(i32)a[s]<(i32)a[t];break; case 8:a[r]=a[s]*a[t];break;
        case 10:a[r]=(uint64_t)a[s]*a[t]>>32;break; case 11:a[r]=(int64_t)(i32)a[s]*(i32)a[t]>>32;break;
        case 12: if(!a[t]) FAIL("div by 0 at %#x",pc); a[r]=a[s]/a[t]; break; case 14: if(!a[t]) FAIL("div by 0 at %#x",pc); a[r]=a[s]%a[t]; break;
        case 13: if(!a[t]) FAIL("div by 0 at %#x",pc); a[r]=(i32)a[s]/(i32)a[t]; break; case 15: if(!a[t]) FAIL("div by 0 at %#x",pc); a[r]=(i32)a[s]%(i32)a[t]; break;
        default: BAD; } break;
      case 3: switch(o2){
        case 2:a[r]=sx(a[s]&((2u<<(t+7))-1),t+8);break; case 4:a[r]=(i32)a[s]<(i32)a[t]?a[s]:a[t];break; case 5:a[r]=(i32)a[s]>(i32)a[t]?a[s]:a[t];break;
        case 6:a[r]=a[s]<a[t]?a[s]:a[t];break; case 7:a[r]=a[s]>a[t]?a[s]:a[t];break; case 8:if(!a[t])a[r]=a[s];break; case 9:if(a[t])a[r]=a[s];break;
        case 10:if((i32)a[t]<0)a[r]=a[s];break; case 11:if((i32)a[t]>=0)a[r]=a[s];break; case 12:if(!(br>>t&1))a[r]=a[s];break; case 13:if(br>>t&1)a[r]=a[s];break;
        default: BAD; } break;
      case 4: case 5: a[r]=a[t]>>(s|(o1&1)<<4)&((2u<<o2)-1); break;
      case 10: switch(o2){
        case 0:f[r]=f[s]+f[t];break; case 1:f[r]=f[s]-f[t];break; case 2:f[r]=f[s]*f[t];break; case 4:f[r]=fmaf(f[s],f[t],f[r]);break; case 5:f[r]=fmaf(-f[s],f[t],f[r]);break;
        case 9:a[r]=trunc32(ldexp(f[s],t),0);break; case 14:a[r]=trunc32(ldexp(f[s],t),1);break;
        case 12:f[r]=ldexpf((float)(i32)a[s],-t);break; case 13:f[r]=ldexpf((float)a[s],-t);break;
        case 15: switch(t){ case 0:f[r]=f[s];break; case 1:f[r]=fabsf(f[s]);break; case 4:a[r]=fb(f[s]);break; case 5:f[r]=bf(a[s]);break; case 6:f[r]=-f[s];break; default:BAD; } break;
        default: BAD; } break;
      case 11: { float x=f[s],y=f[t]; int un=x!=x||y!=y,c;
        switch(o2){ case 1:c=un;break; case 2:c=!un&&x==y;break; case 3:c=un||x==y;break; case 4:c=!un&&x<y;break; case 5:c=un||x<y;break; case 6:c=!un&&x<=y;break; case 7:c=un||x<=y;break;
          case 8:if(!a[t])f[r]=x;goto done; case 9:if(a[t])f[r]=x;goto done; case 12:if(!(br>>t&1))f[r]=x;goto done; case 13:if(br>>t&1)f[r]=x;goto done; default:BAD; }
        br=(br&~(1u<<r))|(u32)c<<r; done: break; }
      default: BAD; } break;
    case 1: a[t]=rd(((pc+3)&~3u)+((0xffff0000u|w>>8)<<2),4); break;
    case 2: switch(r){ case 0:a[t]=rd(a[s]+i8,1);break; case 1:a[t]=rd(a[s]+i8*2,2);break; case 2:a[t]=rd(a[s]+i8*4,4);break; case 4:wr(a[s]+i8,a[t],1);break;
      case 5:wr(a[s]+i8*2,a[t],2);break; case 6:wr(a[s]+i8*4,a[t],4);break; case 9:a[t]=(i32)(int16_t)rd(a[s]+i8*2,2);break; case 10:a[t]=sx((u32)s<<8|i8,12);break;
      case 12:a[t]=a[s]+sx(i8,8);break; case 13:a[t]=a[s]+((u32)sx(i8,8)<<8);break; default:BAD; } break;
    case 3: if(r==0) f[t]=bf(rd(a[s]+i8*4,4)); else if(r==4) wr(a[s]+i8*4,fb(f[t]),4); else BAD; break;
    case 5: if((t&3)!=2) BAD; if(!docall((pc&~3u)+((u32)sx(w>>6,18)<<2)+4,a,depth)) return 0; break;
    case 6: { int k=t&3,m=t>>2; if(k==0){ n=pc+4+sx(w>>6,18); break; }
      if(k==1){ u32 v=a[s]; int c=m==0?v==0:m==1?v!=0:m==2?(i32)v<0:(i32)v>=0; if(c) n=pc+4+sx(w>>12,12); break; }
      if(k==2){ i32 v=a[s],y=b4c[r]; BRB(m==0?v==y:m==1?v!=y:m==2?v<y:v>=y); break; }
      if(m==0){ a[s]-=(w>>12)*8; break; }
      if(m==1){ if(r<2){ BRB((br>>s&1)==(u32)r); break; }
        if(r==8||r==9||r==10){ lbeg=n; lend=pc+4+i8; lcnt=a[s]-1; if((r==9&&a[s]==0)||(r==10&&(i32)a[s]<=0)) n=lend; break; } BAD; }
      BRB(m==2?a[s]<b4u[r]:a[s]>=b4u[r]); break; }
    case 7: { u32 x=a[s],y=a[t]; int c; switch(r){ case 0:c=!(x&y);break; case 1:c=x==y;break; case 2:c=(i32)x<(i32)y;break; case 3:c=x<y;break; case 4:c=(x&y)==y;break; case 5:c=!(x>>(y&31)&1);break;
        case 6: case 7: c=!(x>>((r&1)<<4|t)&1);break; case 8:c=(x&y)!=0;break; case 9:c=x!=y;break; case 10:c=(i32)x>=(i32)y;break; case 11:c=x>=y;break; case 12:c=(x&y)!=y;break;
        case 13:c=x>>(y&31)&1;break; default:c=x>>((r&1)<<4|t)&1; } BRB(c); break; }
    case 8: a[t]=rd(a[s]+r*4,4); break; case 9: wr(a[s]+r*4,a[t],4); break; case 10: a[r]=a[s]+a[t]; break; case 11: a[r]=a[s]+(t?t:-1); break;
    case 12: if(t&8){ if((a[s]==0)==!(t&4)) n=pc+4+((t&3)<<4|r); } else { int v=(t&7)<<4|r; a[s]=v>=96?v-128:v; } break;
    case 13: if(r==0) a[t]=a[s]; else if(r==15&&t==1) return 1; else if(r==15&&t==3) ; else BAD; break;
    default: BAD; }
    if(lcnt&&n==lend){ lcnt--; n=lbeg; }
    pc=n; } }
int xt_call(u32 pc,const u32*args,int na,u32*ret){ u32 a[16]; memset(a,0,sizeof a); xt_err[0]=0; xt_count=0; xt_ncalls=0;
  a[1]=RAM0+RAMSZ-0x400-(na>6?(na-6)*4:0); for(int i=0;i<na&&i<6;i++) a[2+i]=args[i]; for(int i=6;i<na;i++) wr(a[1]+(i-6)*4,args[i],4);
  u32 b[16]; memset(b,0,sizeof b); b[1]=a[1]; memcpy(b+10,a+2,24); if(!docall(pc,b,0)) return -1; if(xt_err[0]) return -1; ret[0]=b[10]; ret[1]=b[11]; return 0; }
