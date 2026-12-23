// The "Ultra" filter: the contours of pixel art redrawn by rules. Pixel shaders,
// integer texel loads. PASS 1 and 3..8 run at the picture's own size, PASS 9
// once a pixel of the window; with colour.hlsl only 3..7 are used. Compiled by
// tools/ultra-shaders.py, which puts common.hlsl first.
#ifdef HALF
#define fp min16float
#define fp2 min16float2
#define fp3 min16float3
#define fp4 min16float4
#else
#define fp float
#define fp2 float2
#define fp3 float3
#define fp4 float4
#endif
#define N 16
#define RD(t,x,y) t.Load(int3(clamp(int2(x,y), 0, SZ-1), 0))
static int2 SZ;
float SIM(float3 a, float3 b) { return dot(abs(a-b), float3(.4,.5,.3))*255; }
struct VO { float4 p:SV_Position; float2 uv:TEXCOORD0; };
float3 lab(float3 c) { c *= 255; float y = dot(c, float3(.299,.587,.114)); return float3(y, (c.b-y)*.3384, (c.r-y)*.4278); }
float D(float3 a, float3 b) { a = abs(a-b); return a.x+a.y+a.z; }

#if PASS == 1            // ---- the dithering melted, the artist's own antialiasing undone
Texture2D<float4> src : register(t0);
float4 main(VO i) : SV_Target {
  SZ = int2(src_size); int2 q = int2(i.p.xy);
  static const int2 O[8] = { int2(0,-1),int2(1,0),int2(0,1),int2(-1,0),int2(-1,-1),int2(1,-1),int2(1,1),int2(-1,1) };
  float3 C = RD(src,q.x,q.y).rgb, m[8]; int k;
  [unroll] for (k=0;k<8;k++) m[k] = RD(src,q.x+O[k].x,q.y+O[k].y).rgb;
#define Q(a,b) (all(a==b)?1:0)
  #define U m[0]
  #define R m[1]
  #define B m[2]
  #define L m[3]
  #define ul m[4]
  #define ur m[5]
  #define dr m[6]
  #define dl m[7]
  int eL=Q(L,C), eR=Q(R,C), eU=Q(U,C), eB=Q(B,C), e0=Q(ul,C), e1=Q(ur,C), e2=Q(dr,C), e3=Q(dl,C);
  [branch] if (eL+eR+eU+eB+e0+e1+e2+e3 == 8) return float4(C,1);              // flat
  float3 c = lab(C), l[8]; float d[8];
  [unroll] for (k=0;k<8;k++) { l[k]=lab(m[k]); d[k]=D(c,l[k]); }
  float con = max(max(max(d[0],d[1]),max(d[2],d[3])),max(max(d[4],d[5]),max(d[6],d[7])));
  int LR = Q(L,R), UB = Q(U,B), LU = Q(L,U), s1 = Q(ul,dr), s2 = Q(ur,dl), s3 = Q(ul,ur);
  int sym = LR+UB+s1+s2+s3;
  [branch] if (sym >= 4 || LR*UB*LU) {
    float3 L2=RD(src,q.x-2,q.y).rgb, R2=RD(src,q.x+2,q.y).rgb, U2=RD(src,q.x,q.y-2).rgb, B2=RD(src,q.x,q.y+2).rgb;
    int gL=Q(C,L2), gR=Q(C,R2), gU=Q(C,U2), gB=Q(C,B2), far = gL+gR+gU+gB;
    int dx = 1-eL*eR, dy = 1-eU*eB, dd = 1-e0*e2, one = dx ^ dy;
    bool chk = dx && dy && LU, btw = one && (!dd || sym==5), ctr = !dx && !dy && dd, stripe = one && !e0;
    if (con < 100 && far >= 3 && sym >= 4 && (chk||btw||ctr) && !stripe)
      return float4((4*C + 2*(L+R+U+B) + ul+ur+dl+dr)/16, 1);
    // the strict patterns of hd_scale.c, strong contrasts only in a wide checkerboard: they are letters
    if ((con < 100 || (LU && far == 4)) && all(q >= 2) && all(q < SZ-2)) {
      int diag = s1*s2*s3;
      if (LR*UB*LU*(1-eL)) { if ((e0||e2) && (e1||e3)) return float4((C+L)/2,1); }
      else if (LR*(1-eL)*eU*eB*gL*gR*diag*Q(ul,L)) return float4((C+L)/2,1);
      else if (UB*(1-eU)*eL*eR*gU*gB*diag*Q(ul,U)) return float4((C+U)/2,1);
    }
  }
  float3 o = C; float best = 0;
  [branch] if (min(min(d[0],d[1]),min(d[2],d[3])) > 12) {
    float4 dn[8]; [unroll] for (k=0;k<8;k++) dn[k] = float4(D(l[k],l[0]),D(l[k],l[1]),D(l[k],l[2]),D(l[k],l[3]));
    [unroll] for (int a=0;a<4;a++) [unroll] for (int b=a+1;b<4;b++) {
      float ab = dn[a][b];
      [flatten] if (ab > 45 && d[a]+d[b] < ab*1.12+3 && min(d[a],d[b]) > .12*ab && ab > best) {
        float t = .22*ab, na=0, nb=0, bad=0;
        [unroll] for (k=0;k<8;k++) { float la = dn[k][a] < t, lb = (1-la)*(dn[k][b] < t); na += la; nb += lb; bad += (d[k] < .5*t) + (k<4)*(1-la-lb); }
        if (bad == 0 && na+nb >= 5 && na >= 2 && nb >= 2) { best = ab; o = d[a] <= d[b] ? m[a] : m[b]; }
      }
    }
  }
  return float4(o, 1);
}
#elif PASS == 3          // ---- the vertices: which way each contour goes on. bits: E F H I turned, straight across, straight down, E|H differ, E|F differ
Texture2D<float4> src : register(t0);
float4 main(VO i) : SV_Target {
  SZ = int2(src_size); int2 q = int2(i.p.xy);
#define P(a_,b_) lab(RD(src,q.x+(a_),q.y+(b_)).rgb)
  const float K=1.6, K2=1.1;
  float3 E=P(0,0), F=P(1,0), H=P(0,1), I=P(1,1);
  float ef=D(E,F), hi=D(H,I), eh=D(E,H), fi=D(F,I), ei=D(E,I), fh=D(F,H);
  [branch] if (ef+hi+eh+fi == 0) return 0;
  bool cE = fh*K+1 < min(ef,eh) || min(ef,eh) > K2*max(hi,fi)+1;
  bool cI = fh*K+1 < min(fi,hi) || min(hi,fi) > K2*max(ef,eh)+1;
  bool cF = ei*K+1 < min(ef,fi) || min(ef,fi) > K2*max(eh,hi)+1;
  bool cH = ei*K+1 < min(eh,hi) || min(eh,hi) > K2*max(ef,fi)+1;
  [branch] if ((cE||cI) && (cF||cH)) {
    float3 B=P(0,-1), C=P(1,-1), Dd=P(-1,0), G=P(-1,1), F4=P(2,0), I4=P(2,1), H5=P(0,2), I5=P(1,2);
    float al = D(E,C)+D(E,G)+D(I,H5)+D(I,F4)+4*fh, ac = D(H,Dd)+D(H,I5)+D(F,I4)+D(F,B)+4*ei, m = .06*(al+ac);
    bool w1 = al+m < ac, w2 = ac+m < al;
    cE = cE && w1; cI = cI && w1; cF = cF && w2; cH = cH && w2;
  }
  bool sH = min(ef,hi)*K+1 < min(eh,fi), sV = min(eh,fi)*K+1 < min(ef,hi);
  return (cE*1 + cF*2 + cH*4 + cI*8 + sH*16 + sV*32 + (eh>0)*64 + (ef>0)*128) / 255.0;
}
#elif PASS == 4          // ---- the runs: cells to each end (0..16) + 32 * (kind of end + 1); rg across, ba down
Texture2D<float> vt : register(t0);
uint V(int2 q, bool T) { q = T ? q.yx : q; if (any(q < 0)) return 0; return uint(RD(vt,q.x,q.y)*255+.5); }
// (transposed: F and H change places)
int run(int2 q, int s, bool T) {
  int upb = s > 0 ? 1 : (T ? 4 : 2), dnb = s > 0 ? (T ? 2 : 4) : 8, go = T ? 32 : 16, n = 0; uint b;
  if (s < 0) q.x--;
  int lim = (T ? SZ.y : SZ.x) - 1;
  [loop] for (n = 0; n <= N; n++) {
    b = V(q, T);
    if ((b & 15) || !(b & go) || (s > 0 && q.x >= lim)) break;
    q.x += s;
  }
  int t = (b & upb) ? 2 : (b & dnb) ? 0 : 1;
  if (n > N) { n = N; t = 1; }
  return n + 32*t;
}
float4 main(VO i) : SV_Target { SZ = int2(src_size); int2 q = int2(i.p.xy);
  uint b = V(q,false); float4 r = 32;                    // (32: nothing here)
  [branch] if (b & 64) r.xy = float2(run(q,1,false), run(q,-1,false));
  [branch] if (b & 128) r.zw = float2(run(q.yx,1,true), run(q.yx,-1,true));
  return r / 255.0; }
#elif PASS == 5          // ---- what follows each end: 128 * kind + 2 * the length that counts of the next run
Texture2D<float4> rt : register(t0); Texture2D<float> vt : register(t1);
uint V(int2 q, bool T) { q = T ? q.yx : q; if (any(q < 0)) return 0; return uint(RD(vt,q.x,q.y)*255+.5); }
int2 R(int2 q, bool T) { q = T ? q.yx : q; float4 v = RD(rt,q.x,q.y)*255+.5; return T ? int2(v.ba) : int2(v.rg); }
float Le(int2 r) { int L = (r.x&31)+(r.y&31)+1, a = r.x>>5, b = r.y>>5; return a==b && a!=1 ? L : 2*L; }   // twice
float2 link(int2 q, bool T) {
  int2 r = R(q,T), sz = T ? SZ.yx : SZ; float me = Le(r); float2 o;
  uint F_ = T ? 4 : 2, H_ = T ? 2 : 4;
  [unroll] for (int e = 0; e < 2; e++) {
    int n = (e ? r.y : r.x) & 31, t = (e ? r.y : r.x) >> 5, k = 0; float l = me;
    [branch] if (t != 1) {
      bool up = t == 2; int vy = up ? q.y-1 : q.y+1, xe = e ? q.x-n-1 : q.x+n;
      k = 2;
      if (vy >= 0 && vy < sz.y && xe >= 0 && xe < sz.x-1) {
        uint b = V(int2(xe,vy),T);
        uint st = e ? (up ? H_ : 1) : (up ? 8 : F_), tp = e ? (up ? 8 : F_) : (up ? H_ : 1);
        if (b & st) { k = 1; l = Le(R(int2(e ? xe : xe+1, vy), T)); } else if (b & tp) k = 3;
      }
    }
    if (e) o.y = k*128+l; else o.x = k*128+l;
  }
  return o;
}
float4 main(VO i) : SV_Target { SZ = int2(src_size); int2 q = int2(i.p.xy); return float4(link(q,false), link(q.yx,true)); }
#elif PASS == 6          // ---- where the contour crosses each step
Texture2D<float4> rt : register(t0); Texture2D<float4> lt : register(t1);
int2 R(int2 q, bool T) { q = T ? q.yx : q; float4 v = RD(rt,q.x,q.y)*255+.5; return T ? int2(v.ba) : int2(v.rg); }
int2 link_at(int2 q, bool T) { q = T ? q.yx : q; float4 v = RD(lt,q.x,q.y); return T ? int2(v.ba) : int2(v.rg); }
float Le(int2 r) { int L = (r.x&31)+(r.y&31)+1, a = r.x>>5, b = r.y>>5; return a==b && a!=1 ? .5*L : L; }
float cross_(float p, float a, float b, float n) { float s = clamp((2*(b-a)-(a-p)-(n-b))/16, -.5, .5); return .5 - s/(min(a,b)+abs(s)); }
float2 cr(int2 q, bool T) {
  int2 r = R(q,T), k = link_at(q,T); float me = Le(r), nr = (k.x&127)*.5, nl = (k.y&127)*.5;
  float a = .5, b = .5;
  [branch] if ((k.x>>7) == 1) a = cross_(nl, me, nr, (link_at(int2(q.x+(r.x&31)+1, q.y+((r.x>>5)==2 ? -1 : 1)), T).x&127)*.5);
  [branch] if ((k.y>>7) == 1) b = cross_(nr, me, nl, (link_at(int2(q.x-(r.y&31)-1, q.y+((r.y>>5)==2 ? -1 : 1)), T).y&127)*.5);
  return float2(a,b);
}
float4 main(VO i) : SV_Target { SZ = int2(src_size); int2 q = int2(i.p.xy); return float4(cr(q,false), cr(q.yx,true)); }
#elif PASS == 7          // ---- the contour's height over each cell: at the left, at the middle one, at the right; where the middle is
Texture2D<float4> rt : register(t0); Texture2D<float4> lt : register(t1); Texture2D<float4> ct : register(t2); Texture2D<float4> src : register(t3);
int2 R(int2 q, bool T) { q = T ? q.yx : q; float4 v = RD(rt,q.x,q.y)*255+.5; return T ? int2(v.ba) : int2(v.rg); }
int2 link_at(int2 q, bool T) { q = T ? q.yx : q; float4 v = RD(lt,q.x,q.y); return T ? int2(v.ba) : int2(v.rg); }
float2 X(int2 q, bool T) { q = T ? q.yx : q; float4 v = RD(ct,q.x,q.y); return T ? v.ba : v.rg; }
float4 height(int2 q, bool T) {
  const float RE=1.5, R0=1, sink=.2, cap=.4, dot_=.3;
  int2 r = R(q,T), k = link_at(q,T); int dr = r.x&31, dl = r.y&31, tr = (r.x>>5)-1, tl = (r.y>>5)-1, kr = k.x>>7, kl = k.y>>7;
  [branch] if (kr+kl == 0) return float4(0,0,0,.5);
  float L = dl+dr+1, Le = tl==tr && tr ? L/2 : L, br = (k.x&127)*.5, bl = (k.y&127)*.5;
  float mr = 2/(min(Le,RE*br+R0)+min(br,RE*Le+R0)), ml = 2/(min(Le,RE*bl+R0)+min(bl,RE*Le+R0));
  bool sr = kr==1, sl = kl==1, z = sr && sl && tr==-tl, hill = sr && sl && tr==tl;
  float2 cx = X(q,T); float er = sr ? tr*cx.x : 0, el = sl ? tl*cx.y : 0;
  float rmax = sr && sl ? L/2 : L, rr = min(rmax,1/mr), rl = min(rmax,1/ml);
  bool full = hill ? L*(mr+ml)/8-.5 < cap : z && 1/mr >= L/2 && 1/ml >= L/2;
  float lift = hill ? max(1, (.5-sink)*8/(L*(mr+ml))) : 1;
  float gr = (tr>0 ? mr : -mr)*lift, gl = (tl>0 ? -ml : ml)*lift, u0 = .5, kink = .5;
  bool one = dl+dr == 0 && (sr != sl);
  if (one) {      // the vertical run standing at the step says where they meet
    int t = sr ? tr : tl, x = sr ? q.x : q.x-1; float2 c = X(int2(t>0 ? q.y : q.y+1, x), !T);
    u0 = clamp(t>0 ? c.x : c.y, .2, .8); kink = sr ? 1-u0 : u0;
  }
  float3 o;
  [unroll] for (int i=0;i<3;i++) {
    float a = dl + (i==0 ? 0 : i==1 ? kink : 1), b = L-a, t = a/L, t2 = t*t, t3 = t2*t, h;
    if (one) h = er*saturate(1-b/u0) + el*saturate(1-a/u0);
    else if (full) h = (2*t3-3*t2+1)*el + (t3-2*t2+t)*L*gl + (3*t2-2*t3)*er + (t3-t2)*L*gr;
    else { float p = saturate(1-b/rr), s = saturate(1-a/rl); h = er*p*p + el*s*s; }
    o[i] = h;
  }
  if (dl+dr == 0) { if (kr==3) o.z = tr*dot_; if (kl==3) o.x = tl*dot_; }
  return float4(o, kink);
}
struct O2 { float4 a:SV_Target0; float4 b:SV_Target1; float4 c:SV_Target2; };
O2 main(VO i) { SZ = int2(src_size); int2 q = int2(i.p.xy); O2 o;
  o.a = height(q,false)*.5+.5; o.b = height(q.yx,true)*.5+.5;             // -1..1 in rgba8
  if (q.y == SZ.y-1) o.a = float4(.5,.5,.5,.75); if (q.x == SZ.x-1) o.b = float4(.5,.5,.5,.75);
  float3 C = RD(src,q.x,q.y).rgb; float near = 0;                         // a similar, not equal, colour around: to be smoothed
  [unroll] for (int y=-1;y<2;y++) [unroll] for (int x=-1;x<2;x++) if (x||y) { float s = SIM(C,RD(src,q.x+x,q.y+y).rgb); near += s > 0 && s < 60; }
  o.c = float4(C, (near > 0)*128/255.0); return o; }
#elif PASS == 8          // ---- the mask of each pixel: which sides are cut (1 below, 2 above, 4 right, 8 left), 128 smooth
Texture2D<float4> src : register(t0); Texture2D<float4> hb : register(t1); Texture2D<float4> vr : register(t2);
float hi(float4 h) { return max(h.x,max(h.y,h.z)) > .505; } float lo(float4 h) { return min(h.x,min(h.y,h.z)) < .495; }
float4 main(VO i) : SV_Target { int2 q = int2(i.p.xy); float4 c = src.Load(int3(q,0));
  c.a += (hi(hb.Load(int3(q,0))) + 4*hi(vr.Load(int3(q,0))) + (q.y ? 2*lo(hb.Load(int3(q.x,q.y-1,0))) : 0) + (q.x ? 8*lo(vr.Load(int3(q.x-1,q.y,0))) : 0))/255;
  return c; }
#else                    // ---- the light, once per output pixel: the side of the contour, then the colour there
Texture2D<fp4> src : register(t0); Texture2D<float4> hb : register(t1); Texture2D<float4> vr : register(t2);
static float2 SC;     // output pixels a pixel
float cov(float4 H, float s_, float t, float d, float2 SC) {     // SC: across the contour, along it
  float m = H.w*2-1; H.xyz = (H.xyz-128/255.0)*s_;
  float s = t < m ? (H.y-H.x)/m : (H.z-H.y)/(1-m);
  float r = s*SC.x/SC.y;
  return saturate((H.y+(t-m)*s-d)*SC.x*rsqrt(1+r*r)+.5);
}
fp3 smooth(fp3 X, fp4 w, fp3 c0, fp3 c1, fp3 c2, fp3 c3) {
  const fp3 W = fp3(.4,.5,.3)*5.1;
  fp4 a = w*saturate(1.2 - fp4(dot(abs(X-c0),W),dot(abs(X-c1),W),dot(abs(X-c2),W),dot(abs(X-c3),W)));
  fp s = a.x+a.y+a.z+a.w;
  return s > .001 ? (a.x*c0+a.y*c1+a.z*c2+a.w*c3)/s : X;
}
float4 main(VO i) : SV_Target {
  SZ = int2(src_size); SC = out_size/src_size;
  float2 g = (i.p.xy-out_pos)/SC; int2 q = int2(g); float2 f = g-q;
  fp4 e = src.Load(int3(q,0)); uint k = uint(e.a*255+.5);
  [branch] if (k == 0) return e;
  float m = 0; int2 o = 0; fp3 E = e.rgb; fp4 A = e;
  [branch] if (k & 1) { m = cov(hb.Load(int3(q,0)), 2, f.x, 1-f.y, SC.yx); o = int2(0,1); }
  [branch] if (k & 2) { float v = cov(hb.Load(int3(q.x,q.y-1,0)), -2, f.x, f.y, SC.yx); if (v > m) { m = v; o = int2(0,-1); } }
  [branch] if (k & 4) { float v = cov(vr.Load(int3(q,0)), 2, f.y, 1-f.x, SC); if (v > m) { m = v; o = int2(1,0); } }
  [branch] if (k & 8) { float v = cov(vr.Load(int3(q.x-1,q.y,0)), -2, f.y, f.x, SC); if (v > m) { m = v; o = int2(-1,0); } }
  [branch] if (m > 0) A = src.Load(int3(q+o,0));
  bool sa = m > 0 && A.a > .4;
  [branch] if (k >= 128 || sa) {
    int2 d = f < .5 ? -1 : 1; fp2 w = abs(f-.5);
    int2 p = clamp(q+d,0,SZ-1);
    fp3 c1 = src.Load(int3(p.x,q.y,0)).rgb, c2 = src.Load(int3(q.x,p.y,0)).rgb, c3 = src.Load(int3(p,0)).rgb;
    fp4 W = fp4((1-w.x)*(1-w.y), w.x*(1-w.y), (1-w.x)*w.y, w.x*w.y); fp3 e0 = E;
    if (k >= 128) E = smooth(e0,W,e0,c1,c2,c3);
    if (sa) A.rgb = smooth(A.rgb,W,e0,c1,c2,c3);
  }
  return float4(lerp(E,A.rgb,(fp)m),1);
}
#endif
