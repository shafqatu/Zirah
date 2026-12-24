// Zirah's helper, the professor: a figure in ink and watercolour, drawn here
// from scratch (signed distances, marched on the CPU; moves.h has his poses).
// Zirah's own drawing: no photograph or other picture goes in.
//
//   prof OUT STYLES COLS SIZE SAMPLES BACKGROUND MOVE*FRAMES | MOVE:T …
//
// writes OUT-STYLE.png, a sheet of COLS pictures a row. STYLES: ink (colour)
// and pen (pure black and white, for the Mono theme), or the older life, steel,
// plaster and engrave. HEAD=1 in the environment draws only his head. make.sh
// makes the files in branding/professor with it.
//
// DOCTOR=1 dresses him as Zirah Doctor's doctor: a white coat over a blue
// shirt, a stethoscope round his neck and a head mirror on a band; his face,
// hair and hands stay exactly as drawn (without it every picture is the same
// to the pixel). CAMY moves the camera up or down, HALF sets how much of him
// fits, INKW thickens the outline for small pictures. make-doctor.sh makes
// branding/professor/doctor with it.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include <zlib.h>
using namespace std;
typedef float F;
struct V { F x=0,y=0,z=0; };
static inline V v(F x,F y,F z){return {x,y,z};}
static inline V operator+(V a,V b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
static inline V operator-(V a,V b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
static inline V operator*(V a,F s){return {a.x*s,a.y*s,a.z*s};}
static inline V operator*(V a,V b){return {a.x*b.x,a.y*b.y,a.z*b.z};}
static inline F dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static inline F len(V a){return sqrtf(dot(a,a));}
static inline V norm(V a){F l=len(a);return l>0?a*(1/l):a;}
static inline V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static inline F cl(F x,F a=0,F b=1){return x<a?a:x>b?b:x;}
static inline F mix(F a,F b,F t){return a+(b-a)*t;}
static inline V mix(V a,V b,F t){return a+(b-a)*t;}
static inline F sm(F a,F b,F x){F t=cl((x-a)/(b-a));return t*t*(3-2*t);}
static inline F smin(F a,F b,F k){F h=max(k-fabsf(a-b),0.f)/k;return min(a,b)-h*h*k*.25f;}
static const F PI=3.14159265f;
static V rotX(V p,F a){F c=cosf(a),s=sinf(a);return {p.x,c*p.y-s*p.z,s*p.y+c*p.z};}
static V rotY(V p,F a){F c=cosf(a),s=sinf(a);return {c*p.x+s*p.z,p.y,-s*p.x+c*p.z};}
static V rotZ(V p,F a){F c=cosf(a),s=sinf(a);return {c*p.x-s*p.y,s*p.x+c*p.y,p.z};}
static inline F ell(V p,V r){F k0=len(v(p.x/r.x,p.y/r.y,p.z/r.z)),k1=len(v(p.x/(r.x*r.x),p.y/(r.y*r.y),p.z/(r.z*r.z)));return k1>1e-6f?k0*(k0-1)/k1:-min(r.x,min(r.y,r.z));}
static inline F caps(V p,V a,V b,F r){V pa=p-a,ba=b-a;F h=cl(dot(pa,ba)/dot(ba,ba));return len(pa-ba*h)-r;}
static inline F cone(V p,V a,V b,F r1,F r2,F*hh=nullptr){V pa=p-a,ba=b-a;F h=cl(dot(pa,ba)/dot(ba,ba));if(hh)*hh=h;return len(pa-ba*h)-mix(r1,r2,h);}
static inline F box(V p,V b,F r){V q=v(fabsf(p.x)-b.x+r,fabsf(p.y)-b.y+r,fabsf(p.z)-b.z+r);return len(v(max(q.x,0.f),max(q.y,0.f),max(q.z,0.f)))+min(max(q.x,max(q.y,q.z)),0.f)-r;}

static F rnd(int n){F s=sinf(n*127.1f+31.7f)*43758.5453f;return s-floorf(s);}
static F bez(V p,V A,V B,V C,F&tt){
    V a=B-A,b=A-B*2+C,c=a*2,d=A-p;F bb=dot(b,b);if(bb<1e-6f)bb=1e-6f;F kk=1/bb,kx=kk*dot(a,b),ky=kk*(2*dot(a,a)+dot(d,b))/3,kz=kk*dot(d,a);
    F q=ky-kx*kx,q3=q*q*q,r=kx*(2*kx*kx-3*ky)+kz,h=r*r+4*q3;auto at=[&](F t){V e=d+(c+b*t)*t;return dot(e,e);};
    if(h>=0){h=sqrtf(h);F x=(h-r)*.5f,y=(-h-r)*.5f;tt=cl(cbrtf(x)+cbrtf(y)-kx);return sqrtf(at(tt));}
    F z=sqrtf(-q),w=acosf(cl(r/(q*z*2),-1,1))/3,m=cosf(w),n=sinf(w)*1.732050808f;F t1=cl((m+m)*z-kx),t2=cl((-n-m)*z-kx);F d1=at(t1),d2=at(t2);tt=d1<d2?t1:t2;return sqrtf(min(d1,d2));}

static inline F smax(F a,F b,F k){return -smin(-a,-b,k);}
static F hsh(int x,int y,int z){unsigned n=x*374761393u+y*668265263u+z*2147483647u;n=(n^(n>>13))*1274126177u;return F((n^(n>>16))&0xffffff)/16777215.f;}
static F noise(V p){int i=floorf(p.x),j=floorf(p.y),k=floorf(p.z);F x=p.x-i,y=p.y-j,z=p.z-k;x=x*x*(3-2*x);y=y*y*(3-2*y);z=z*z*(3-2*z);
    auto l=[&](int a,int b){return mix(hsh(i,j+a,k+b),hsh(i+1,j+a,k+b),x);};return mix(mix(l(0,0),l(1,0),y),mix(l(0,1),l(1,1),y),z);}
static F fbm(V p){return noise(p)*.55f+noise(p*2.1f+v(3,1,7))*.28f+noise(p*4.3f+v(9,2,4))*.17f;}
enum M { NONE, SKIN, HAIR, EYE, RIM, JACKET, SHIRT, TIE, TEETH, INSIDE, TEAR, HANDM, BOOK, BRASS, GLASS, BULB, RAY,PENM,COVER,LEAF, DIAL, BAND, TUBE, STEELP, MIRR, EARTIP };
static bool DOC=false;
struct V;static std::vector<V> TR,TL;   // the stethoscope's tube, right and left, made once before drawing   // DOCTOR=1: white coat, stethoscope, head mirror (Zirah Doctor's icon)
static V MC=v(0,.86f,1.00f),MN=norm(v(0,.55f,.84f));const F MR=.27f;   // the head mirror: centre, facing, radius
struct HandP { F on=0;V at,f=v(0,1,0),n=v(0,0,1);F c[4]={0,0,0,0},spread=1,th=0,s=-1; };   // th: 0 out, 1 folded, 2 up
struct Pose { HandP hd[2];F watch=0,wind=0,wroll=0;V watchAt;F glass=0,sand=1,turn=0,books=0,sway=0,bulb=0,bulbOn=0;V bulbAt; F pen=0;V penA,penB;F read=0,readTilt=0;V readAt; F yaw=0,pitch=0,roll=0,lean=0,rise=0; F blinkL=0,blinkR=0,wide=0,joy=0,sad=0; F lookX=0,lookY=0,pupil=1; F browIn=0,browOut=0,frown=0; F smile=.25f,open=0,mouthW=1; F hair=0,hairUp=0; F tear=0; F light=0; };
struct Lock { V a,b,c; F r; V side; V m; F R; F ph; int id; F w; };   // w: how much it moves
static void bound(Lock&t){t.m=t.a*.3f+t.b*.4f+t.c*.3f;t.R=max(len(t.a-t.m),max(len(t.c-t.m),len((t.a+t.b*2+t.c)*.25f-t.m)))+t.r*1.1f+.015f;}
static vector<Lock> scalp;
static V flow(V p,F k,int o){return v(noise(p*k+v(o,0,3))-.5f,noise(p*k+v(7,o,1))-.5f,noise(p*k+v(2,5,o))-.5f);}
static void buildHair(){
    int id=0;const V C=v(0,.36f,-.18f),R=v(.80f,.85f,.97f);const int N=2300;
    for(int i=0;i<N;i++){
        F y=1-2*(i+.5f)/N,r=sqrtf(1-y*y),f=i*2.39996f;V n=v(cosf(f)*r,y,sinf(f)*r);V b=C+n*R*.97f;
        if(b.y<-.46f||b.z<-.80f)continue;F line=.40f+.60f*(b.y-.45f)-(fabsf(b.x)>.5f?.10f:0)+.07f*(noise(b*6.f)-.5f);if(b.y<.45f)line=.0f+.30f*max(0.f,b.y);if(b.z>line)continue;
        Lock t;t.id=id;t.ph=rnd(id+400)*6.28f;F L=(.46f+.52f*noise(b*2.6f+v(8,8,8))+.10f*rnd(id+50))*(b.y<0?.62f:1)*(b.z>.15f?.80f:1.f);
        V f1=flow(b,2.1f,11),f2=flow(b,2.7f,23),jit=v(rnd(id+1)-.5f,rnd(id+2)-.5f,rnd(id+3)-.5f);
        if(fabsf(n.x)>.6f)L*=.86f;V out=norm(v(n.x*1.0f,n.y*.75f+.22f,n.z*.45f-.22f)+f1*2.7f+jit*.20f);V side=norm(cross(out,v(0,.3f,1)));V wav=norm(f2*2.4f+v(n.x*.5f,-.42f,.10f)+jit*.35f);
        t.r=.030f+.018f*rnd(id+77);t.a=b;t.b=b+out*(L*.66f);t.c=b+out*(L*.72f)+wav*(L*.62f);t.w=.7f+.6f*noise(b*2.f);t.side=norm(cross(t.b-t.a,v(.3f,.2f,1)));(void)side;bound(t);scalp.push_back(t);id++;
    }
}
static thread_local V HT;       // the way the hair runs where it was last seen
struct Scene {
    Pose q; vector<Lock> hair,brow[2],tash; static const int GN=22;vector<vector<unsigned short>>grid;vector<F>far; V neck=v(0,-.95f,-.22f);
    static Lock mk(V a,V b,V c,F r,int id){Lock t;t.a=a;t.b=b;t.c=c;t.r=r;t.id=id;t.ph=rnd(id+400)*6.28f;t.w=0;t.side=norm(cross(b-a,v(.2f,.1f,1)));bound(t);return t;}
    void set(const Pose&p){
        q=p;hair=scalp;for(auto&t:hair){V o=norm(t.b-t.a);t.c=t.c+v(q.hair*t.w,-fabsf(q.hair)*.2f,0)+o*(q.hairUp*.22f);t.b=t.b+v(q.hair*t.w*.35f,0,0)+o*(q.hairUp*.08f);bound(t);}
        grid.assign(GN*GN*GN,{});far.assign(GN*GN*GN,9);const F cs=4.4f/GN,hd=cs*.867f;
        for(int z=0;z<GN;z++)for(int y=0;y<GN;y++)for(int x=0;x<GN;x++){V c=v(-2.2f+(x+.5f)*cs,-1.5f+(y+.5f)*cs,-2.4f+(z+.5f)*cs);int k=(z*GN+y)*GN+x;F g=9;for(size_t i=0;i<hair.size();i++){F e=len(c-hair[i].m)-hair[i].R-hd;if(e<.10f)grid[k].push_back(i);else g=min(g,e);}far[k]=g;}
        for(int s=0;s<2;s++){F g=s?1:-1;brow[s].clear();for(int i=0;i<15;i++){F u=i/14.f;int id=900+s*40+i;
            F x=.125f+.40f*u-.035f*q.frown*(1-u);F y=.265f+.055f*sinf(u*2.6f)+q.browIn*.085f*(1-u)*(1-u*.4f)+q.browOut*.085f*u-.05f*q.frown*(1-u);F z=.845f-.30f*u*u;
            V a=v(g*x,y-.012f,z);V d=v(g*(.10f+.03f*rnd(id)),(.055f-.06f*u)+.05f*(rnd(id+3)-.35f),.045f-.07f*u);brow[s].push_back(mk(a,a+d*.6f+v(0,.018f,.02f),a+d*(1.1f+.35f*rnd(id+7)),.030f+.010f*rnd(id+4),id));}}
        tash.clear();for(int s=0;s<2;s++){F g=s?1:-1;for(int k=0;k<2;k++)for(int i=0;i<11;i++){F u=i/10.f;int id=1000+s*60+k*30+i;V a=v(g*(.004f+.21f*u),-.455f-.02f*u-.022f*k,1.005f-.10f*u*u-.03f*k);
            F lift=.07f*q.smile*u;V c=v(g*(.030f+.46f*u+.05f*(rnd(id)-.5f)),-.645f-.02f*k-.035f*u+lift*1.2f+.04f*(rnd(id+2)-.5f)-.03f*q.open,.955f-.20f*u*u-.02f*k);V b=(a+c)*.5f+v(g*.03f,.02f,.065f);tash.push_back(mk(a,b,c,.042f+.012f*rnd(id+1),id));}}
    }
    V toBody(V p)const{V b=v(0,-2.6f,0);p.y-=q.rise*sm(-3.2f,-1.6f,p.y);return rotZ(p-b,-q.lean)+b;}
    V toHead(V p)const{p=p-neck;p=rotZ(p,-q.roll);p=rotX(p,-q.pitch);p=rotY(p,-q.yaw);return p+neck;}
    static inline void put(F&d,int&m,F e,int id){if(e<d){d=e;m=id;}}
    static void lock(const Lock&t,V h,F&d,int&m){
        F bd=len(h-t.m)-t.R;if(bd>d)return;if(bd>.16f){d=min(d,bd+.02f);return;}
        F u;F di=bez(h,t.a,t.b,t.c,u);F r=t.r*(.90f+.35f*sinf(u*2.4f))*(1-.90f*powf(u,2.2f));if(di-r>d)return;
        V pt=t.a*((1-u)*(1-u))+t.b*(2*u*(1-u))+t.c*(u*u),ax=norm((t.b-t.a)*(1-u)+(t.c-t.b)*u),o=h-pt,w=norm(cross(ax,t.side));F an=atan2f(dot(o,t.side),dot(o,w));
        F gr=r*(.16f*powf(.5f+.5f*cosf(an*4+t.ph+u*2),2.f)+.12f*(.5f+.5f*cosf(an*11+t.ph*3-u*3)));F e=(di-r+gr)*.72f;if(e<d){d=e;m=HAIR;HT=ax;}}
    static F hand(V p,const HandP&H){
        V y=norm(H.f),z=norm(H.n-y*dot(H.n,y)),x=cross(y,z),o=p-H.at;V l=v(dot(o,x),dot(o,y),dot(o,z));F bd=len(l-v(0,.34f,.05f))-.62f;if(bd>.25f)return bd;
        F d=box(l-v(0,.225f,0),v(.190f,.205f,.078f),.072f);d=smin(d,cone(l,v(0,-.14f,0),v(0,.12f,0),.108f,.125f),.08f);
        static const F L[4]={.165f,.185f,.172f,.135f};F fg=1e9f;for(int i=0;i<4;i++){F a=H.c[i],g=0;V b=v(-.141f+.094f*i,.395f-.016f*(i-1.4f)*(i-1.4f),0);if(H.s>0)b.x=-b.x;F sp=(H.s>0?-1:1)*(i-1.5f)*.13f*(1-a)*H.spread;F one=1e9f;F r=.051f;const F T[3]={1.42f,1.70f,1.0f},K[3]={1,.74f,.58f};
            for(int k=0;k<3;k++){g+=a*T[k]+.05f;V e=b+norm(v(sp,cosf(g),sinf(g)))*(L[i]*K[k]);one=min(one,cone(l,b,e,r,r*.93f));b=e;r*=.93f;}fg=i?smin(fg,one,.012f):one;}
        d=smin(d,fg,.035f);F s=H.s;V a=v(s*.135f,.10f,.03f),t1=H.th>1.5f?v(s*.97f,.22f,.06f):mix(v(s*.80f,.60f,.12f),v(s*.30f,.62f,.72f),cl(H.th)),t2=H.th>1.5f?v(s*1.f,-.06f,-.04f):mix(v(s*.50f,.85f,.06f),v(-s*.72f,.50f,.30f),cl(H.th));
        V m=a+norm(t1)*.200f,e=m+norm(t2)*.175f;return smin(d,min(cone(l,a,m,.082f,.060f),cone(l,m,e,.060f,.048f)),.045f);}
    V elbow(int i)const{const HandP&H=q.hd[i];F g=i?1:-1;V a=v(g*1.10f,-2.02f,-.28f),b=H.at-norm(H.f)*.1f,d=b-a;F l1=1.0f,l2=.95f,L=min(len(d),l1+l2-.01f);V n=norm(d);F x=(l1*l1-l2*l2+L*L)/(2*L),h=sqrtf(max(l1*l1-x*x,0.f));V hi=v(g*.75f,-1,.15f),s=norm(hi-n*dot(hi,n));return a+n*x+s*h;}
    V inWatch(V p)const{V o=p-q.watchAt;o=rotZ(o,-q.wroll);o=rotY(o,.16f);return o;}
    V inBook(V p)const{V o=p-q.readAt;o=rotZ(o,-q.readTilt);return rotX(o,-.20f);}
    V glassAt()const{return v(1.04f,-.985f+.16f*sinf(q.turn),.86f);}
    F skin(V h,V p)const{
        F jaw=.17f*q.open*(1-sm(-.95f,-.55f,h.y));h.y+=jaw;V c=v(fabsf(h.x),h.y,h.z);
        F s=ell(h-v(0,.36f,-.16f),v(.79f,.85f,.98f));s=smin(s,ell(h-v(0,-.30f,.10f),v(.585f,.80f,.70f)),.22f);
        s=smin(s,len(c-v(.395f,-.17f+.05f*q.joy,.49f+.02f*q.joy))-.245f,.20f);s=smin(s,ell(h-v(0,-.95f,.50f),v(.23f,.18f,.20f)),.18f);s=smin(s,len(c-v(.47f,-.56f,.08f))-.17f,.25f);
        s=smin(s,cone(c,v(.12f,.235f+.03f*q.browIn,.755f),v(.50f,.20f+.02f*q.browOut,.56f),.095f,.075f),.13f);
        s=smax(s,-ell(c-v(.315f,.045f,.97f),v(.215f,.15f,.25f)),.12f);
        F n=cone(h,v(0,.14f,.80f),v(0,-.27f,1.03f),.062f,.098f);n=smin(n,ell(h-v(0,-.315f,1.045f),v(.125f,.115f,.125f)),.07f);n=smin(n,ell(c-v(.125f,-.355f,.925f),v(.085f,.078f,.11f)),.055f);s=smin(s,n,.085f);
        s=smax(s,-ell(rotZ(c-v(.066f,-.425f,.985f),.3f),v(.038f,.03f,.06f)),.025f);
        {F g=caps(c,v(.185f,-.37f,.89f),v(.405f+.02f*q.smile,-.70f,.63f),.004f);s+=.030f*(1+.7f*max(0.f,q.smile))*expf(-g*g*320);}                 // from the nose to the mouth
        {F g=caps(c,v(.20f,-.145f,.80f),v(.47f,-.115f,.66f),.004f);s+=.014f*expf(-g*g*900);s-=.016f*expf(-(g-.045f)*(g-.045f)*700)*sm(-.17f,-.11f,c.y);}   // under the eyes
        if(h.z>.3f&&s<.08f){
            F up=.35f+.65f*cl(max(q.browIn,q.browOut));F x=h.x;F mk=sm(.40f,.46f,h.y)*(1-sm(.82f,.90f,h.y))*(1-sm(.36f,.58f,c.x));
            for(int i=0;i<4;i++){F y0=.475f+.088f*i+.02f*sinf(x*5+i*1.7f)-.06f*x*x;F g=(h.y-y0);s+=.0115f*up*mk*expf(-g*g*5200)*(.7f+.5f*noise(v(x*6,i*3.f,1)));}
            F fr=.4f+.9f*cl(q.frown);for(int i=-1;i<=1;i+=2){F g=h.x-i*(.048f+.1f*(h.y-.25f));s+=.009f*fr*expf(-g*g*5500)*sm(.17f,.22f,h.y)*(1-sm(.34f,.42f,h.y));}
            V o=c-v(.50f,.045f,.62f);F a=atan2f(o.y,o.x),rr=len(v(o.x,o.y,0));if(o.x>-.02f){F k=sm(.04f,.09f,rr)*(1-sm(.15f,.26f,rr))*(1-sm(.5f,1.f,fabsf(a)));s+=.008f*(.45f+q.joy)*k*powf(.5f+.5f*cosf(a*8),5.f);}
            s-=.0032f*fbm(h*16);}
        // mouth: lower lip, then the opening
        {F w=.215f*q.mouthW;F x=cl(c.x/w);V lp=v(min(c.x,w),-.715f+.055f*q.smile*x*x,.845f-.11f*x*x);s=smin(s,len((c-lp)*v(1,1,.9f))-mix(.052f,.014f,x*x),.045f);}
        {F w=.235f*q.mouthW,x=c.x/w;F y0=-.655f+.055f*q.smile*x*x;F op=.012f+.0f;V o=v(c.x,(h.y-jaw)-(y0-.075f*q.open),h.z-.80f);(void)op;F hole=ell(o,v(w,.018f+.085f*q.open,.22f));s=smax(s,-hole,.02f);}
        {V k=mix(p,h,sm(-1.62f,-1.0f,p.y));s=smin(s,cone(k,v(0,-.75f,-.22f),v(0,-1.75f,-.30f),.40f,.45f),.14f);}
        {V e=rotY(rotX(c-v(.785f,-.03f,-.12f),-.12f),-.42f);F er=ell(e,v(.085f,.235f,.145f));er=smax(er,-ell(e-v(.075f,.02f,.03f),v(.06f,.15f,.085f)),.04f);s=smin(s,er,.04f);}
        return s;
    }
    F eyes(V h,F&lid)const{ // returns the ball; lid: the lids' skin
        lid=1e9f;F ball=1e9f;for(int i=-1;i<=1;i+=2){V l=h-v(i*.315f,.045f,.60f);F r=len(l);if(r>.5f){ball=min(ball,r-.19f);lid=min(lid,r-.21f);continue;}ball=min(ball,r-.190f);
            V w=l*(1/max(r,.001f));F a=w.x*i;F b=i<0?q.blinkL:q.blinkR;F arch=1-powf(fabsf(a-.02f)/.80f,2.2f);F up=mix(.36f+.16f*q.wide-.06f*q.joy,-.20f,b)*arch-.16f*a*q.sad-.03f*a+.02f,lo=mix(-.30f-.06f*q.wide+.24f*q.joy,-.22f,b)*arch;
            F ap=min(up-w.y,w.y-lo)*.19f;F sh=r-.2085f;if(w.y>up){F f=(w.y-up);sh+=.010f*expf(-(f-.20f)*(f-.20f)*260);}lid=min(lid,smax(sh,ap*.9f,.008f));}
        return ball;}
    // The stethoscope round his neck: a tube through these points (Catmull-Rom), the ear pieces on his right, the chest piece on his left
    static const vector<V>&tubeR(){static vector<V> P={v(0,-1.42f,-.80f),v(.36f,-1.32f,-.72f),v(.55f,-1.25f,-.40f),v(.58f,-1.33f,-.05f),v(.53f,-1.62f,.15f),v(.47f,-1.85f,.27f),v(.44f,-2.05f,.42f),v(.43f,-2.17f,.49f)};return P;}
    static vector<V> curve(const vector<V>&K,int n){vector<V>o;for(size_t i=0;i+1<K.size();i++){V p0=K[i?i-1:0],p1=K[i],p2=K[i+1],p3=K[min(i+2,K.size()-1)];for(int k=0;k<n;k++){F t=F(k)/n,t2=t*t,t3=t2*t;o.push_back((p1*2+(p2-p0)*t+(p0*2-p1*5+p2*4-p3)*t2+(p1*3-p0-p2*3+p3)*t3)*.5f);}}o.push_back(K.back());return o;}
    static void steth(V p,F&d,int&m){
        const vector<V>&R=TR,&L=TL;
        if(len(p-v(0,-1.75f,-.10f))-1.15f>d)return;
        F t=1e9f;for(auto*C:{&R,&L})for(size_t i=0;i+1<C->size();i++)t=min(t,caps(p,(*C)[i],(*C)[i+1],.036f));Scene::put(d,m,t,TUBE);
        // the chest piece: a short stem, a round head
        V a=R.back(),b=v(.43f,-2.25f,.53f);Scene::put(d,m,caps(p,a,b,.028f),STEELP);V cn=norm(v(.10f,.30f,.95f));V o=p-v(.43f,-2.33f,.56f);F z=dot(o,cn);F r=len(o-cn*z);
        Scene::put(d,m,max(r-.125f,fabsf(z)-.030f)-.012f,STEELP);
        // the ear pieces: a yoke and two metal tubes ending in soft tips
        V y=L.back();V e1=v(-.54f,-2.36f,.50f),e2=v(-.31f,-2.38f,.55f);Scene::put(d,m,len(p-y)-.045f,STEELP);
        Scene::put(d,m,smin(caps(p,y,e1,.021f),caps(p,y,e2,.021f),.02f),STEELP);Scene::put(d,m,min(len(p-e1)-.045f,len(p-e2)-.045f),EARTIP);
    }
    F map(V pw,int&m)const{
        V p=toBody(pw);F d=1e9f;m=NONE;V h=toHead(p);F hb=len(h-v(0,.15f,-.1f))-1.95f;
        if(hb<.3f){
            F s=skin(h,p);F lid;F b=eyes(h,lid);if(lid<.3f)s=smin(s,lid,.028f);put(d,m,s,SKIN);put(d,m,b,EYE);
            if(q.open>.12f){V o=h-v(0,-.655f,.64f);F te=max(ell(o-v(0,.015f,0),v(.20f,.055f,.17f)),o.y-.02f);put(d,m,te,TEETH);put(d,m,ell(h-v(0,-.72f-.05f*q.open,.46f),v(.26f,.18f,.30f)),INSIDE);}
            for(int i=-1;i<=1;i+=2){V g=h-v(i*.325f,.02f,.965f);g=rotY(g,-i*.14f);g=rotX(g,.06f);F ring=len(v(g.x,g.y*1.04f,0));put(d,m,len(v(ring-.262f,g.z,0))-.0155f,RIM);put(d,m,caps(h,v(i*.585f,.06f,.925f),v(i*.79f,.05f,-.02f),.0125f),RIM);}
            {V g=h-v(0,.075f,1.005f);put(d,m,max(len(v(len(v(g.x,g.y+.035f,0))-.068f,g.z,0))-.0145f,-(g.y+.035f)),RIM);}
            for(int s2=0;s2<2;s2++){if(len(h-v(s2?.33f:-.33f,.32f,.78f))-.42f<d)for(auto&t:brow[s2])lock(t,h,d,m);}
            if(len(h-v(0,-.56f,.90f))-.62f<d)for(auto&t:tash)lock(t,h,d,m);
            F cap=ell(h-v(0,.37f,-.22f),v(.835f,.870f,.965f));F cut=(h.z-.36f-.60f*(h.y-.45f));if(h.y<.45f)cut=h.z+.03f-.30f*max(0.f,h.y);cap=max(cap,max(cut*.7f,-(h.y+.40f)))+.02f*noise(v(h.x*9,h.y*4,h.z*9));if(cap<d){d=cap;m=HAIR;HT=norm(v(h.x,h.y-.3f,h.z+.3f));}
            {const F cs=4.4f/GN;int x=(h.x+2.2f)/cs,y=(h.y+1.5f)/cs,z=(h.z+2.4f)/cs;if(h.x>-2.2f&&h.y>-1.5f&&h.z>-2.4f&&x<GN&&y<GN&&z<GN){int k=(z*GN+y)*GN+x;for(unsigned short i:grid[k])lock(hair[i],h,d,m);d=min(d,far[k]);}}
            if(q.tear>0&&q.tear<1){F k=q.tear;V t=v(.40f+.045f*k,-.16f-.55f*k,.755f-.04f*k);F r=.040f*sm(0,.15f,k);V o=h-t;put(d,m,smin(len(o)-r,cone(o,v(0,0,0),v(-.01f,.11f,.02f),r*.8f,.004f),.02f),TEAR);}
            if(DOC){F zc=-.17f,rx=.835f,rz=.965f;F el=len(v(h.x/rx,0,(h.z-zc)/rz));F dr=(el-1)*min(rx,rz);F yb=.60f+.07f*cl((h.z-zc)/rz);
                put(d,m,max(fabsf(dr)-.016f,fabsf(h.y-yb)-.046f)-.006f,BAND);
                V o=h-MC;F a=dot(o,MN);V pl=o-MN*a;F r=len(pl);put(d,m,max(r-(MR-.012f),fabsf(a+.006f)-.016f)-.004f,MIRR);
                put(d,m,len(v(r-MR,a,0))-.016f,RIM);
                put(d,m,caps(h,v(0,.665f,.80f),MC-MN*.03f,.026f),STEELP);put(d,m,len(h-v(0,.67f,.815f))-.042f,STEELP);}
        }else d=hb;
        F bb=p.y+.95f;if(bb<d){ // shoulders, jacket, shirt, tie
            F t=ell(p-v(0,-2.62f,-.30f),v(1.62f,.98f,.78f));t=smin(t,cone(v(fabsf(p.x),p.y,p.z),v(.30f,-1.62f,-.34f),v(1.12f,-2.02f,-.32f),.34f,.40f),.25f);
            F op=fabsf(p.x)-(.03f+.40f*(p.y+2.75f));op*=.9f;put(d,m,t+.01f,SHIRT);
            F jk=smax(t-.055f,-op,.03f);jk+=.004f*noise(v(p.x*26,p.y*26,p.z*26));put(d,m,jk,JACKET);
            F lw=.20f+.10f*sm(-2.35f,-1.95f,p.y);F lap=smax(smax(t-.095f,-op+.0f,.02f),op-lw+.12f*fabsf(sinf((p.y+2.02f)*2.f))*0,.02f);F notch=caps(v(fabsf(p.x),p.y,0),v(.40f,-1.96f,0),v(.80f,-1.90f,0),.012f);lap=smax(lap,-notch,.02f);put(d,m,lap,JACKET);
            V c=v(fabsf(p.x),p.y,p.z);F co=1e9f;{V o=p-v(0,-1.50f,-.20f);F rr=len(v(o.x,0,o.z));F y=o.y+.20f*o.z;co=max(fabsf(rr-.462f+.10f*y)-.018f,fabsf(y+.10f)-.105f);}
            F leaf=cone(c,v(.07f,-1.71f,.33f),v(.30f,-1.83f,.36f),.045f,.02f);(void)leaf;put(d,m,co,SHIRT);
            F kn=ell(p-v(0,-1.745f,.335f),v(.105f,.095f,.085f));F bl=max(ell(p-v(0,-2.45f,.40f),v(.20f,.75f,.14f)),p.y+1.80f);put(d,m,min(kn,bl),TIE);
            if(DOC)steth(p,d,m);
        }
        for(int i=0;i<2;i++)if(q.hd[i].on>0){const HandP&H=q.hd[i];F g=i?1:-1;V a=v(g*1.10f,-2.02f,-.28f),e=elbow(i),w=H.at,f=norm(w-e);
            F ar=smin(cone(p,a,e,.36f,.275f),cone(p,e,w-f*.17f,.275f,.205f),.08f);ar=max(ar,dot(p-(w-f*.15f),f));put(d,m,ar+.004f*noise(p*26.f),JACKET);put(d,m,max(caps(p,w-f*.24f,w,.160f),max(dot(p-(w-f*.050f),f),-dot(p-(w-f*.20f),f))),SHIRT);put(d,m,hand(p,H),HANDM);}
        if(q.glass>0){V o=rotZ(p-glassAt(),-q.turn);F b2=len(o)-.66f;if(b2>.2f)d=min(d,b2);else{F r=len(v(o.x,0,o.z)),y=fabsf(o.y);put(d,m,max((r-(.035f+.205f*sm(.02f,.25f,y)*(1-.22f*sm(.30f,.42f,y))))*.7f,y-.42f),GLASS);put(d,m,max(r-.285f,fabsf(y-.455f)-.032f)-.012f,BRASS);for(int k=0;k<3;k++){F a=k*2.094f+.45f;put(d,m,caps(o,v(cosf(a)*.245f,-.44f,sinf(a)*.245f),v(cosf(a)*.245f,.44f,sinf(a)*.245f),.021f),BRASS);}}}
        if(q.watch>0){V o=inWatch(p);F b2=len(o-v(0,.10f,0))-.66f;if(b2>.2f)d=min(d,b2);else{F r=len(v(o.x,o.y,0));put(d,m,max(r-.385f,fabsf(o.z-.02f)-.055f)-.012f,DIAL);{F u=r-.405f;put(d,m,len(v(u,o.z*.75f,0))-.062f,BRASS);}
            put(d,m,max(len(v(o.x,0,o.z))-.058f-.006f*sinf(atan2f(o.z,o.x)*14),fabsf(o.y-.515f)-.045f)-.010f,BRASS);{V k=o-v(0,.640f,0);F rr=len(v(k.x,k.y,0))-.105f;put(d,m,len(v(rr,k.z,0))-.024f,BRASS);}}}
        if(q.books>0){V c=p-v(0,-1.7f,1.02f);F b2=len(c)-1.15f;if(b2>.2f)d=min(d,b2);else for(int k=0;k<5;k++)put(d,m,book(p,k),BOOK);}
        if(q.pen>0){V u=norm(q.penB-q.penA);F L=len(q.penB-q.penA);V o=p-q.penA;F b2=len(p-(q.penA+q.penB)*.5f)-L*.5f-.2f;if(b2>.2f)d=min(d,b2);else{
            put(d,m,cone(p,q.penA,q.penA+u*(L*.70f),.050f,.062f),PENM);put(d,m,cone(p,q.penA+u*(L*.70f),q.penA+u*(L*.80f),.060f,.042f),PENM);put(d,m,cone(p,q.penA+u*(L*.79f),q.penB,.040f,.006f),BRASS);
            {F a=dot(o,u);F r=len(o-u*a);put(d,m,max(r-.070f,fabsf(a-L*.30f)-.022f)-.004f,BRASS);}}}
        if(q.read>0){V o=inBook(p);F b2=len(o)-1.12f;if(b2>.2f)d=min(d,b2);else{V c=v(fabsf(o.x),o.y,o.z);V e=rotY(c,-.42f);   // two halves, folded towards him at the edges
            F cv=box(e-v(.43f,0,0),v(.43f,.50f,.030f),.018f);put(d,m,smin(cv,max(len(v(o.x,0,o.z+.02f))-.075f,fabsf(o.y)-.50f),.03f),COVER);
            put(d,m,box(e-v(.405f,.015f,-.085f),v(.395f,.475f,.055f),.02f),LEAF);}}
        if(q.bulb>0){F s=q.bulb;V o=(p-q.bulbAt)*(1/s);F b2=len(o)-.62f;if(b2>.2f)d=min(d,b2*s);else{F r=len(v(o.x,0,o.z));put(d,m,smin(len(o-v(0,.10f,0))-.235f,cone(o,v(0,0,0),v(0,-.19f,0),.15f,.10f),.10f)*s,BULB);put(d,m,(max(r-.105f-.012f*sinf(o.y*80),fabsf(o.y+.265f)-.085f)-.008f)*.8f*s,BRASS);
            if(q.bulbOn>.3f)for(int k=0;k<7;k++){F a=(-30+k*40)*PI/180;V u=v(cosf(a),sinf(a),0);F l=.43f+.10f*q.bulbOn;put(d,m,caps(o-v(0,.10f,0),u*.36f,u*l,.0155f)*s,RAY);}}}
        return d;
    }
    F book(V p,int k)const{static const F W[5]={.80f,.70f,.76f,.62f,.68f},H[5]={.135f,.095f,.120f,.085f,.100f},Y[5]={-2.20f,-1.965f,-1.745f,-1.535f,-1.345f},R[5]={.02f,-.06f,.08f,-.12f,.14f};F w=q.sway*(k*.28f);V o=p-v(w*.30f+(k%2?.05f:-.04f),Y[k]-(1-q.books)*1.4f,1.02f);o=rotZ(o,-w*.16f);o=rotY(o,R[k]);
        F cover=box(o,v(W[k],H[k],.36f),.02f);F gap=box(o-v(W[k]*.10f,0,0),v(W[k],H[k]-.028f,.40f),.004f);(void)gap;return cover;}
    F dist(V p)const{int m;return map(p,m);}
};
static V lin(int hex){auto c=[&](int s){F x=((hex>>s)&255)/255.f;return powf(x,2.2f);};return v(c(16),c(8),c(0));}
static V sky(V r){F up=r.y*.5f+.5f;V c=mix(v(.16f,.17f,.20f),v(.62f,.70f,.82f),up*up);F a=sm(.62f,.90f,dot(r,norm(v(-.65f,.50f,.58f))));F b=sm(.90f,.97f,dot(r,norm(v(.92f,.18f,.30f))));F h=expf(-fabsf(r.y+.05f)*9);return c+v(2.6f,2.5f,2.3f)*a+v(1.2f,1.3f,1.5f)*b+v(.10f,.10f,.12f)*h;}
enum Style { LIFE, STEEL, PLASTER, ENGRAVE, INK, PEN };
struct Out{V c;F a;int m;V n;F t;F lum;F ph;};
static F tone(F x){x*=.92f;F y=x*(1+x*.10f)/(1+x*.46f);return powf(cl(y),1/2.2f);}
struct Hit{V p,n,ht,rd,b,h;int m=0;F t=99,sh=0,ao=1;};
static const V KL=norm(v(-.62f,.55f,.56f));
static bool cast(const Scene&S,V ro,V rd,Hit&H){
    F t=6.0f;int m=0;bool hit=false;for(int i=0;i<190;i++){V p=ro+rd*t;F d=S.map(p,m);if(d<.0009f){hit=true;break;}t+=d*.88f;if(t>14)break;}if(!hit)return false;
    V p=ro+rd*t;H.ht=HT;const F e=.0016f;V n=norm(v(S.dist(p+v(e,0,0))-S.dist(p-v(e,0,0)),S.dist(p+v(0,e,0))-S.dist(p-v(0,e,0)),S.dist(p+v(0,0,e))-S.dist(p-v(0,0,e))));
    H.p=p;H.n=n;H.m=m;H.t=t;H.rd=rd;H.b=S.toBody(p);H.h=S.toHead(H.b);
    if(dot(n,KL)>-.35f){F r=1,s=.025f;for(int i=0;i<30&&s<2.6f;i++){F d=S.dist(p+n*.01f+KL*s);if(d<.0008f){r=0;break;}r=min(r,7*d/s);s+=cl(d,.02f,.22f);}H.sh=cl(r);}
    F ao=0,w=1;for(int i=1;i<=5;i++){F s=.045f*i*i*.55f+.012f;ao+=w*(s-min(S.dist(p+n*s),s))/s*.30f;w*=.72f;}ao=cl(1-ao);H.ao=.16f+.84f*ao;return true;}
static Out shade(const Scene&S,const Hit&X,Style st){
    const V p=X.p,n=X.n,ht=X.ht,rd=X.rd,b=X.b,h=X.h;const int m=X.m;const F t=X.t,sh=X.sh,ao=X.ao;
const Pose&q=S.q;V alb=v(.7f,.7f,.7f),emit=v(0,0,0);F gl=.2f,rough=.5f,sss=0,metal=0;F pupil=0,iris=0,white=0;F lipm=0;
    auto g3=[&](V c,F k){V o=v(fabsf(h.x),h.y,h.z)-c;return expf(-dot(o,o)*k);};
    switch(m){
    case SKIN:{alb=lin(0xD9A382);F red=.75f*g3(v(0,-.30f,1.08f),26)+.55f*g3(v(.42f,-.20f,.66f),11)+.45f*g3(v(.80f,0,-.1f),9);alb=mix(alb,lin(0xC56A52),cl(red)*.62f);alb=mix(alb,lin(0xA87560),.45f*g3(v(.33f,-.06f,.76f),26));alb=mix(alb,lin(0xE6BC9C),.5f*sm(.35f,.75f,h.y)*(h.z>0?1:0));
        F jawl=sm(-.55f,-.80f,h.y)*(h.y>-1.15f?1:0);alb=mix(alb,lin(0xB79583),.32f*jawl);F f=fbm(h*5.f+v(4,4,4));alb=alb*(.90f+.20f*f);F sp=sm(.74f,.80f,noise(h*9.f+v(1,5,2)));alb=mix(alb,lin(0xA9714F),sp*.30f*sm(.2f,.6f,h.y));
        if(h.z>.55f){F w=.215f*q.mouthW;F x=fabsf(h.x)/w;F y=h.y+.17f*q.open*(1-sm(-.95f,-.55f,h.y));F yy=-.715f+.055f*q.smile*x*x;lipm=(1-sm(.035f,.062f,fabsf(y-yy)))*(1-sm(.8f,1.f,x));alb=mix(alb,lin(0xB4625A),.7f*lipm);}
        sss=1;gl=.34f;rough=.42f;}break;
    case HAIR:{F id=noise(h*9.f);alb=mix(lin(0xCFCCC6),lin(0xF3F1EC),cl(.15f+id));F root=len(v(h.x/.84f,(h.y-.37f)/.87f,(h.z+.2f)/.97f));if(h.z<.6f)alb=alb*(.62f+.38f*sm(1.0f,1.22f,root));gl=.1f;rough=.5f;}break;
    case EYE:{int i=h.x<0?-1:1;V l=norm(h-v(i*.315f,.045f,.60f));V g=norm(v(q.lookX*.50f-i*.035f,q.lookY*.42f,1));F a=acosf(cl(dot(l,g),-1,1));white=1;alb=mix(lin(0xE9E2DA),lin(0xD9A79C),.35f*sm(.55f,.95f,fabsf(l.x)));F ir=.47f;
        if(a<ir){F rr=a/ir;V o=l-g*dot(l,g);F an=atan2f(o.y,o.x);F st2=.5f+.5f*sinf(an*31+3*sinf(an*7));iris=1;alb=mix(lin(0x9A8463),lin(0x5E7F8E),sm(.40f,.62f,rr));alb=alb*(.65f+.6f*st2*sm(.4f,.9f,rr));alb=mix(alb,lin(0x1C2A33),sm(.78f,1.f,rr));F pu=.40f*q.pupil;F k=1-sm(pu-.05f,pu+.05f,rr);alb=mix(alb,lin(0x050506),k);pupil=k;}
        V hl=norm(v(g.x-.30f,g.y+.34f,1));emit=v(1,1,1)*(1-sm(.055f,.095f,acosf(cl(dot(l,hl),-1,1))))*.9f;F lidsh=sm(.02f,.34f,(.36f+.16f*q.wide)-l.y);alb=alb*(.45f+.55f*lidsh);gl=.5f;rough=.06f;}break;
    case RIM:alb=lin(0xC9A45A);metal=1;gl=1;rough=.18f;break;
    case JACKET:{F w=noise(v(b.x*34,b.y*34,b.z*34));F hb2=fmodf(fabsf(b.x*9+ (fmodf(fabsf(b.y*9),2.f)<1?b.y*9:-b.y*9)),1.f);alb=mix(lin(0x3B4A5E),lin(0x66768C),.25f+.45f*w);alb=alb*(.86f+.20f*hb2);gl=.03f;rough=.95f;sss=.1f;}break;
    case SHIRT:alb=lin(0xE9E7E1);gl=.05f;rough=.8f;sss=.2f;break;
    case TIE:alb=lin(0x7C2E2B)*(.85f+.3f*(.5f+.5f*sinf((b.x+b.y)*60)));gl=.15f;rough=.6f;break;
    case HANDM:alb=lin(0xDCA988)*(.94f+.12f*fbm(b*6.f));sss=1;gl=.25f;rough=.5f;break;case BOOK:alb=lin(0xB8B0A4);gl=.05f;rough=.8f;break;case BRASS:alb=lin(0xD8AE5A);gl=.5f;rough=.3f;break;case DIAL:alb=lin(0xF6F1E2);gl=.35f;rough=.2f;break;case GLASS:case BULB:alb=lin(0xE8F0F4);gl=.6f;rough=.1f;break;case RAY:alb=v(0,0,0);break;case PENM:alb=lin(0x24503F);gl=.7f;rough=.15f;break;case COVER:alb=lin(0x8E2F2A);gl=.1f;rough=.6f;break;case LEAF:alb=lin(0xEFE7D2);gl=.02f;rough=.9f;break;
    case TEETH:alb=lin(0xDCD2BE);gl=.4f;rough=.2f;break;
    case INSIDE:alb=lin(0x4A1C1C);gl=.1f;break;
    case TEAR:alb=lin(0xC8DDE8);gl=.9f;rough=.04f;emit=v(.10f,.14f,.17f);break;
    case BAND:alb=lin(0x34383E);gl=.15f;rough=.6f;break;case TUBE:alb=lin(0x23272D);gl=.45f;rough=.28f;break;case EARTIP:alb=lin(0x1C1D21);gl=.2f;rough=.5f;break;
    case STEELP:alb=lin(0xC9D2DA);metal=1;gl=.9f;rough=.22f;break;case MIRR:alb=lin(0xDCE5EC);metal=1;gl=1;rough=.06f;break;}
    if(DOC&&m==JACKET){alb=lin(0xEEF0F1);gl=.05f;rough=.85f;sss=.15f;}if(DOC&&m==SHIRT){alb=lin(0xA9C4DF);}
    if(st==STEEL){metal=1;gl=1;rough=.30f;alb=lin(0x8FA0B4);emit=v(0,0,0);
        if(m==SKIN){alb=lin(0x93A5BA);rough=.34f+.10f*noise(v(h.x*3,h.y*60,h.z*3));}if(m==HAIR){alb=lin(0xC6D3E2);rough=.22f;}if(m==EYE){alb=pupil>.5f?lin(0x14181D):iris>0?lin(0x4E6A88):lin(0xDCE4EC);rough=.20f;}
        if(m==RIM){alb=lin(0xF0BE55);rough=.10f;}if(m==JACKET){alb=lin(0x2F3F56);rough=.62f;gl=.7f;}if(m==SHIRT){alb=lin(0xAFBCCB);rough=.30f;}if(m==TIE){alb=lin(0xE0AC48);rough=.25f;}if(m==INSIDE)alb=lin(0x10151C);if(m==TEAR){alb=lin(0xF7D98C);rough=.08f;}}
    if(st==PLASTER){metal=0;sss=.35f;gl=.12f;rough=.5f;alb=lin(0xEDEBE7);emit=v(0,0,0);if(m==EYE)alb=pupil>.4f?lin(0x6F6C68):alb*(iris>0?.80f:1.f);if(m==RIM){alb=lin(0x20242A);gl=.7f;rough=.2f;}if(m==INSIDE)alb=lin(0x8A8680);if(m==HAIR)alb=lin(0xF4F3F0);if(m==TEAR){alb=lin(0x9CC7E2);gl=.8f;rough=.05f;}}
    V K=norm(v(-.62f,.55f,.56f)),L2=norm(v(.80f,.05f,.60f)),R=norm(v(.62f,.42f,-.66f));F nk=dot(n,K);V kcol=v(2.55f,2.36f,2.10f);F dif=max(nk,0.f);
    V lit;if(m==HAIR&&st!=STEEL){auto kk=[&](V l,F pw2){V H=norm(l-rd);F c=dot(ht,H);return powf(max(0.f,1-c*c),pw2);};F sd=sqrtf(max(0.f,1-dot(ht,K)*dot(ht,K)));F wr=cl((nk+.45f)/1.45f);lit=kcol*(sd*wr*(.25f+.75f*sh)*.72f);V c0=alb*(lit+(mix(v(.30f,.27f,.26f),v(.62f,.70f,.84f),n.y*.5f+.5f)*ao*.72f));F fr0=powf(cl(1+dot(n,rd)),2.f);
            V c=c0+v(1,.98f,.94f)*(kk(K,60)*.30f*sh*wr)+v(.9f,.96f,1.1f)*(max(0.f,dot(n,R)+.3f)*fr0*.9f*ao);c=c*(.55f+.45f*ao);Out o{c,1,m,n,t,0,0};V z=v(tone(c.x),tone(c.y),tone(c.z));o.lum=dot(z,v(.3f,.59f,.11f));o.ph=0;return o;}
    if(sss>.5f){V wr=v(cl((nk+.36f)/1.36f),cl((nk+.16f)/1.16f),cl((nk+.10f)/1.10f));F s2=.12f+.88f*sh;lit=kcol*v(wr.x*mix(1.f,s2,.86f),wr.y*s2,wr.z*s2);}else lit=kcol*(dif*sh*(1-sss)+sss*cl((nk+.3f)/1.3f)*(.2f+.8f*sh));
    lit=lit+v(.34f,.40f,.52f)*max(dot(n,L2),0.f)*ao;lit=lit+mix(v(.34f,.27f,.25f),v(.52f,.60f,.74f),n.y*.5f+.5f)*ao*.62f;F fr=powf(cl(1+dot(n,rd)),4);
    V c=alb*lit*(1-metal)*.86f;V r=rd-n*(2*dot(rd,n));V H=norm(K-rd);F sp=powf(max(dot(n,H),0.f),mix(300.f,14.f,sqrtf(rough)))*mix(3.2f,.40f,sqrtf(rough));c=c+kcol*sp*gl*sh*.5f;
    V env=sky(r);if(rough>.15f){V r2=norm(r+v(.16f,.10f,0)*rough*2),r3=norm(r-v(.16f,.10f,0)*rough*2);env=env*.4f+sky(r2)*.3f+sky(r3)*.3f;}F occ=metal?cl(ao*1.15f):ao;F f0=metal?1:.035f;F ref=(f0+(1-f0)*fr*.6f)*gl*(1-rough*(metal?.25f:.8f));c=c+(metal?alb*env:env)*ref*occ*(metal?1.05f:.55f);if(metal)c=c+alb*lit*(st==STEEL?.30f:.2f);
    F rimk=max(0.f,dot(n,R)+.15f)*powf(cl(1+dot(n,rd)),2.4f);c=c+v(.85f,.95f,1.15f)*rimk*(sss>.5f?.55f:.8f)*ao;c=c+emit*(st==LIFE?1:0);
    Out o{c,1,m,n,t,0,0};V z=v(tone(c.x),tone(c.y),tone(c.z));o.lum=dot(z,v(.3f,.59f,.11f));return o;
}
#include "moves.h"
static void writePng(const string&f,int w,int h,const vector<unsigned char>&px){
    auto be=[](unsigned x){string s(4,0);for(int i=0;i<4;i++)s[i]=char(x>>(24-8*i));return s;};
    string raw;raw.reserve((w*4+1)*h);for(int y=0;y<h;y++){raw+=char(0);raw.append((const char*)&px[y*w*4],w*4);}
    uLongf n=compressBound(raw.size());string z(n,0);compress2((Bytef*)&z[0],&n,(const Bytef*)raw.data(),raw.size(),6);z.resize(n);
    FILE*o=fopen(f.c_str(),"wb");fwrite("\x89PNG\r\n\x1a\n",1,8,o);auto ch=[&](string t,string d){string s=t+d;string l=be(d.size()),c=be(crc32(0,(const Bytef*)s.data(),s.size()));fwrite(l.data(),1,4,o);fwrite(s.data(),1,s.size(),o);fwrite(c.data(),1,4,o);};
    ch("IHDR",be(w)+be(h)+string("\x08\x06\x00\x00\x00",5));ch("IDAT",z);ch("IEND","");fclose(o);
}

int main(int c,char**a){
    if(c<8)return 2;string out=a[1],sn=string(a[2])+",";int cols=atoi(a[3]),sz=atoi(a[4]),ss=atoi(a[5]);bool bg=string(a[6])!="none";int bh=bg?strtol(a[6],0,16):0;
    vector<string>SN;for(size_t i=0,j;(j=sn.find(',',i))!=string::npos;i=j+1)SN.push_back(sn.substr(i,j-i));
    vector<pair<string,F>>L;for(int i=7;i<c;i++){string q=a[i];size_t k=q.find('*');if(k!=string::npos){int n=atoi(q.c_str()+k+1);for(int f=0;f<n;f++)L.push_back({q.substr(0,k),F(f)/n});}else{k=q.find(':');L.push_back({q.substr(0,k),k==string::npos?0:atof(q.c_str()+k+1)});}}
    buildHair();DOC=getenv("DOCTOR")!=nullptr;{vector<V>k=Scene::tubeR();TR=Scene::curve(k,8);vector<V>kl=k;kl.back()=v(.43f,-2.10f,.45f);for(auto&q:kl)q.x=-q.x;TL=Scene::curve(kl,8);}bool head=getenv("HEAD")!=nullptr;F half=head?.142f:.184f;V ro=v(0,head?.12f:-.24f,11.2f);if(getenv("HALF"))half=atof(getenv("HALF"));if(getenv("CAMY"))ro.y=atof(getenv("CAMY"));F inkw=getenv("INKW")?atof(getenv("INKW")):1;int rows=(L.size()+cols-1)/cols,W=cols*sz,H=rows*sz,n2=sz*ss;
    vector<vector<unsigned char>>px(SN.size(),vector<unsigned char>(size_t(W)*H*4));if(bg)for(auto&P:px)for(size_t i=0;i<P.size();i+=4){P[i]=bh>>16;P[i+1]=bh>>8;P[i+2]=bh;P[i+3]=255;}
    int nt=max(2u,thread::hardware_concurrency()-1);auto par=[&](int n,auto f){atomic<int>j{0};vector<thread>T;for(int i=0;i<nt;i++)T.emplace_back([&]{for(int k;(k=j++)<n;)f(k);});for(auto&t:T)t.join();};
    const F scale=sz/360.f*ss;
    for(size_t f=0;f<L.size();f++){Scene S;S.set(moodOf(L[f].first,L[f].second));vector<Hit>B(n2*n2);int ox=(f%cols)*sz,oy=(f/cols)*sz;
        par(n2,[&](int y){for(int x=0;x<n2;x++){F u=((x+.5f)/n2*2-1)*half,w=(1-(y+.5f)/n2*2)*half;cast(S,ro,norm(v(u,w,-1)),B[y*n2+x]);}});
        for(size_t z=0;z<SN.size();z++){Style st=SN[z]=="steel"?STEEL:SN[z]=="plaster"?PLASTER:SN[z]=="engrave"?ENGRAVE:SN[z]=="ink"?INK:SN[z]=="pen"?PEN:LIFE;vector<V>C(n2*n2);vector<F>A(n2*n2,0.f);
            par(n2,[&](int y){for(int x=0;x<n2;x++){const Hit&X=B[y*n2+x];
                auto at=[&](int i,int j)->const Hit&{return B[cl(y+j,0,n2-1)*n2+(int)cl(x+i,0,n2-1)];};(void)at;
                if(st<=PLASTER){if(X.m){Out o=shade(S,X,st);C[y*n2+x]=v(tone(o.c.x),tone(o.c.y),tone(o.c.z));A[y*n2+x]=1;}continue;}
                // pen and burin: lines from the light, the form and the edges
                F edge=0;{int r=max(1,(int)lroundf(scale*inkw*(st>=INK?1.05f:.75f)));for(int k=0;k<8;k++){int i=(int)lroundf(cosf(k*.7854f)*r),j=(int)lroundf(sinf(k*.7854f)*r);int xx=min(max(x+i,0),n2-1),yy=min(max(y+j,0),n2-1);const Hit&O=B[yy*n2+xx];
                    bool both=O.m==HAIR&&X.m==HAIR;F dz=O.m&&X.m?fabsf(O.t-X.t):9;if(O.m!=X.m&&(O.m==0||X.m==0||dz>.03f||O.m==RIM||X.m==RIM||O.m==EYE||X.m==EYE))edge=1;if(X.m&&O.m&&dz>(both?.16f:.085f))edge=1;if(X.m&&O.m&&!both&&dot(O.n,X.n)<(st>=INK?.80f:.70f))edge=max(edge,X.m==JACKET||X.m==SHIRT?.9f:.75f);}}
                F ink=edge;V wash=v(1,1,1);F wa=0;
                if(X.m){Out o=shade(S,X,st==ENGRAVE?PLASTER:LIFE);F l=o.lum;const V&h=X.h;F px1=2*half*11.2f/n2;
                    auto line=[&](F ph,F per,F duty){F u=fabsf(ph/per-floorf(ph/per)-.5f)*2;F aa=2*px1/per*1.1f;return sm(1-duty-aa,1-duty+aa,u);};
                    if(X.m==EYE){V lc=v(tone(o.c.x),tone(o.c.y),tone(o.c.z));(void)lc;Out e2=shade(S,X,LIFE);F d=e2.lum;ink=max(ink,d<.34f?1.f:d<.62f?line(h.x+h.y,.016f,.5f):0.f);if(d>.93f)ink=edge*.3f;}
                    else if(st==ENGRAVE){F D=cl((.90f-l)*1.18f);
                        if(X.m==HAIR){F g=.5f+.5f*dot(X.n,norm(cross(X.ht,v(.2f,.2f,1))));D=cl((.80f-l)*1.75f);ink=max(ink,sm(.30f,.46f,D*(.55f+.75f*g)));}
                        else if(X.m==SKIN){F ph=dot(h,v(.10f,1,-.52f))+.012f*sinf(h.x*7);ink=max(ink,line(ph,.0415f,D*.86f));if(D>.50f)ink=max(ink,line(h.x*.8f+h.y*.75f-h.z*.2f,.040f,(D-.50f)*1.3f));}
                        else if(X.m==JACKET){D=cl(D+.28f);ink=max(ink,line(X.b.x+X.b.y*.9f,.047f,D*.80f));if(D>.45f)ink=max(ink,line(X.b.x-X.b.y*.9f,.047f,(D-.40f)*1.0f));}
                        else if(X.m==RIM)ink=max(ink,l<.80f?1.f:0.f);else if(X.m==TIE)ink=max(ink,line(X.b.x+X.b.y,.030f,cl(D+.45f)));else ink=max(ink,line(X.b.y+X.b.z*.4f,.042f,D*.7f));}
                    else{const bool onHead=X.m==SKIN||X.m==HAIR;const V wp=onHead?X.h:X.b;F n1=noise(wp*3.1f),n3=fbm(wp*11.f);V w0;F k=0;F hz=noise(wp*1.4f+v(3,3,3));
                        if(X.m==SKIN){w0=lin(0xE9B48E);k=.30f+.55f*sm(.30f,.02f,l-.42f+.12f*n1);V o2=v(fabsf(h.x),h.y,h.z)-v(.43f,-.20f,.64f),o3=h-v(0,-.30f,1.05f);F rr=expf(-dot(o2,o2)*9)+expf(-dot(o3,o3)*22);w0=mix(w0,lin(0xDB7A5E),cl(rr)*.75f);k+=.25f*cl(rr);}
                        else if(X.m==HAIR){w0=lin(0x8FA3B8);k=.55f*sm(.50f,.12f,l-.28f+.15f*n1);ink=max(ink,sm(.40f,.30f,l)*.75f);}
                        else if(X.m==JACKET&&!DOC){w0=mix(lin(0x3F5F86),lin(0x5E86A8),hz);k=.62f+.30f*sm(.45f,.2f,l+.1f*n1);}
                        else if(X.m==HANDM){w0=mix(lin(0xE9B48E),lin(0xDB8A6C),.45f*n1);k=.34f+.50f*sm(.34f,.05f,l-.40f+.10f*n1);}
                        else if(X.m==BOOK){int kb=0;F bd=9;for(int i=0;i<5;i++){F e=S.book(X.b,i);if(e<bd){bd=e;kb=i;}}static const int BC[5]={0xA8392E,0x2F6A73,0xC98A2B,0x4B5E93,0x5F7F4A};w0=lin(BC[kb]);k=.80f+.15f*sm(.45f,.2f,l);F bx=fabsf(X.b.x);if(X.n.z>.5f&&fabsf(bx-.42f)<.022f){w0=lin(0xF3E2B0);k=.9f;}}
                        else if(X.m==BRASS){w0=lin(0xD39B33);k=.80f;}
                        else if(X.m==GLASS){V o=rotZ(X.b-S.glassAt(),-S.q.turn);F f=S.q.sand;bool sd=o.y>0?o.y<.03f+.33f*f:o.y<-.40f+.32f*(1-f)-.30f*len(v(o.x,0,o.z));if(f>.02f&&fabsf(o.x)<.016f&&o.y<.04f)sd=true;if(sd){w0=lin(0xE2A23C);k=.92f;}else{w0=lin(0xA9CFE0);k=.30f;}}
                        else if(X.m==DIAL){w0=lin(0xF7EFD8);k=.55f;V o=S.inWatch(X.b);if(o.z>.03f){F r=len(v(o.x,o.y,0)),a=atan2f(o.x,o.y);F ti=a/(PI/6);ti=fabsf(ti-roundf(ti))*(PI/6)*r;bool q4=fabsf(a/(PI/2)-roundf(a/(PI/2)))<.05f;if(r>(q4?.255f:.290f)&&r<.345f&&ti<(q4?.020f:.012f))ink=1;
                            auto hnd=[&](F an,F l1,F wd){V u=v(sinf(an),cosf(an),0);F al=dot(o,u),ac=fabsf(o.x*u.y-o.y*u.x);return al>-.05f&&al<l1&&ac<wd*(1-.55f*al/l1);};if(hnd(S.q.wind,.285f,.026f)||hnd(S.q.wind*.25f+.9f,.185f,.036f)||r<.034f)ink=1;
                            F sw=S.q.wind-a;sw=sw-2*PI*floorf(sw/(2*PI));if(st==INK&&r<.245f&&r>.05f){F tr=(2*PI-sw);(void)tr;if(sw>2*PI-1.5f){w0=lin(0x7FA7CE);k=.75f*(sw-(2*PI-1.5f))/1.5f+.1f;}}}}
                        else if(X.m==BULB){w0=mix(lin(0xB9CBD6),lin(0xFFC629),S.q.bulbOn);k=mix(.3f,.85f,S.q.bulbOn)*(1-.55f*sm(.80f,.97f,l));}
                        else if(X.m==RAY){ink=1;}
                        else if(X.m==PENM){w0=lin(0x2C6A50);k=.95f*(1-.5f*sm(.62f,.85f,l));}
                        else if(X.m==LEAF){w0=lin(0xE9DDBF);k=.45f;V o=S.inBook(X.b);if(X.n.y>.5f)ink=max(ink,line(o.z,.020f,.3f)*.5f);}
                        else if(X.m==COVER){w0=lin(0xB03A2E);k=.86f;V o=S.inBook(X.b);V e=rotY(v(fabsf(o.x),o.y,o.z),-.42f);F ex=e.x-.40f,ey=e.y;F gold=0;
                            if(fabsf(max(fabsf(ex-.04f)-.350f,fabsf(ey)-.415f))<.012f)gold=1;
                            if(o.x>0){V c=v(ex,ey-.115f,0);F a=atan2f(c.y,c.x);F rr=len(c);F dd=9;if(a>-PI*.5f||a<-PI*.97f+.0f){dd=fabsf(rr-.135f);}V g1=v(0,-.135f,0);if(!(a>-PI*.5f||a<-PI*.97f))dd=min(len(c-v(-.135f,0,0)),len(c-g1));dd=min(dd,caps(c,v(0,-.135f,0),v(0,-.225f,0),.0f));if(dd<.036f||len(c-v(0,-.335f,0))<.043f)gold=1;}
                            if(gold>0){w0=lin(0xF0C658);k=.95f;}}
                        else if(DOC&&X.m==JACKET){F sh2=sm(.66f,.22f,l+.06f*n1);w0=mix(lin(0xF1F4F6),lin(0x8FA3B8),sh2);k=.10f+.62f*sh2;
                            V c=v(fabsf(X.b.x),X.b.y,X.b.z);if(X.b.x>0&&X.n.z>.2f){F top=fabsf(c.y+2.06f),side=min(fabsf(c.x-.50f),fabsf(c.x-.86f));if((top<.012f&&c.x>.50f&&c.x<.86f)||(side<.012f&&c.y<-2.06f))ink=max(ink,.85f);}}
                        else if(DOC&&X.m==SHIRT){w0=lin(0x8FB4DA);k=.55f+.25f*sm(.6f,.3f,l);}
                        else if(X.m==BAND||X.m==EARTIP){w0=lin(0x2E333A);k=.92f*(1-.45f*sm(.55f,.85f,l));}
                        else if(X.m==TUBE){w0=lin(0x263241);k=.95f*(1-.55f*sm(.50f,.80f,l));}
                        else if(X.m==STEELP){w0=mix(lin(0xE3E9EE),lin(0x7D8E9F),sm(.75f,.30f,l));k=.35f+.45f*sm(.70f,.30f,l);}
                        else if(X.m==MIRR){V o=X.h-MC;F a=dot(o,MN);F r=len(o-MN*a);w0=mix(lin(0xEAF2F7),lin(0x93B4CF),sm(.05f,.22f,r)*.8f);k=.55f;F hl=fabsf(dot(o,norm(v(1,.9f,-.68f))));if(hl<.035f&&r<MR*.8f)k=.05f;if(r<.032f)ink=1;else if(fabsf(r-.075f)<.006f)ink=max(ink,.45f);}
                        else if(X.m==TIE){w0=lin(0xB23A2C);k=.85f;}else if(X.m==RIM){ink=1;}else if(X.m==INSIDE){w0=lin(0x7A2A28);k=.9f;}else if(X.m==TEAR){w0=lin(0x4AA3DA);k=.8f;}else{w0=lin(0xB9C4CE);k=.35f*sm(.75f,.4f,l);}
                        k*=.82f+.36f*n3;wash=w0;wa=cl(k);F hatch=X.m==SKIN||X.m==HANDM?sm(.46f,.36f,l):0;if(hatch>0)ink=max(ink,hatch*.55f*line(wp.x*.9f+wp.y*.6f,.036f,.36f));if(st==PEN){wa=0;if(DOC&&X.m==JACKET)ink=max(ink,l<.48f?line(X.b.x-X.b.y*.8f,.060f,cl((.52f-l)*1.6f)*.5f):0.f);else if(DOC&&X.m==SHIRT)ink=max(edge,line(X.b.x*.7f+X.b.y,.050f,.22f));else if(X.m==TUBE||X.m==BAND||X.m==EARTIP)ink=1;else if(X.m==STEELP)ink=max(edge,l<.45f?line(X.b.x+X.b.y,.045f,.35f):0.f);else if(X.m==MIRR)ink=max(ink,0.f);else if(X.m==JACKET)ink=1-edge*.95f;else if(X.m==TIE)ink=max(edge,line(X.b.x+X.b.y,.085f,.5f));else if(X.m==HAIR)ink=max(edge,sm(.44f,.34f,l));else if(X.m==BOOK){int kb=0;F bd=9;for(int i=0;i<5;i++){F e=S.book(X.b,i);if(e<bd){bd=e;kb=i;}}ink=kb%2?edge:max(edge,line(X.b.x+X.b.y,.07f,kb==2?.35f:.6f));}else if(X.m==GLASS)ink=max(edge,k>.85f?line(X.b.x+X.b.y,.05f,.6f):0.f);else if(X.m==BRASS)ink=max(edge,.0f);else if(X.m==PENM)ink=1-edge*.95f;else if(X.m==LEAF)ink=max(edge,ink);else if(X.m==COVER){bool gold=tone(w0.y)>.6f;ink=gold?0.f:1-edge*.95f;if(gold)ink=0;}else if((X.m==SKIN||X.m==HANDM)&&l<.52f)ink=max(ink,line(wp.x*.9f+wp.y*.6f,.050f,cl((.56f-l)*2.2f)*.6f));}}
                }
                V ic=st==ENGRAVE?v(.13f,.17f,.21f):v(.11f,.12f,.16f);F pa=X.m?1:0;V paper=st==PEN?v(1,1,1):st==ENGRAVE?v(.965f,.955f,.925f):v(.985f,.980f,.965f);if(st==PEN)ic=v(0,0,0);V w1=v(tone(wash.x),tone(wash.y),tone(wash.z));V base=X.m?mix(paper,w1,wa):paper;F al=max(pa,ink);C[y*n2+x]=mix(base,ic,al>0?ink:0);A[y*n2+x]=al;}});
            par(sz,[&](int y){for(int x=0;x<sz;x++){V q;F al=0;for(int j=0;j<ss;j++)for(int i=0;i<ss;i++){int k=(y*ss+j)*n2+x*ss+i;q=q+C[k]*A[k];al+=A[k];}if(al<=0)continue;q=q*(1/al);al/=ss*ss;unsigned char*w=&px[z][(size_t(oy+y)*W+ox+x)*4];F cc[3]={q.x*255,q.y*255,q.z*255};for(int i=0;i<3;i++)w[i]=(unsigned char)(bg?mix((F)w[i],cc[i],al):cc[i]+.5f);w[3]=bg?255:(unsigned char)(al*255+.5f);}});
        }}
    for(size_t z=0;z<SN.size();z++)writePng(out+"-"+SN[z]+".png",W,H,px[z]);
}
