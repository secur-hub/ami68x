// The "Ultra" filter: dithering, bands, tone, light and fine detail around the
// contours of contour.hlsl. One entry point a pass: pixel shaders over the
// whole target. All is decided at the picture's own size, only the last pass
// (qOne) runs once a pixel of the window. Compiled by tools/ultra-shaders.py,
// which puts common.hlsl first, into ultra_d3d11.inc.
Texture2D<float4> t0:register(t0);
Texture2D<float4> t1:register(t1);
Texture2D<float4> t2:register(t2);
Texture2D<float4> t3:register(t3);
Texture2D<float4> t4:register(t4);
Texture2D<float4> t5:register(t5);
Texture2D<float4> t6:register(t6);
#define TAP(t,p) t.Load(int3(clamp(int2(p),0,int2(sz)-1),0))
#define S8(v) (((v)-128/255.0)*(255/127.0))
static const float3 LW=float3(.30,.55,.15);
float lum(float3 a){return dot(a,LW);}
// 0..1: half luma, half the strongest channel
float dst(float3 a,float3 b){float3 d=a-b;float3 e=abs(d);return .5*(abs(dot(d,LW))+max(e.r,max(e.g,e.b)));}
struct Two{float4 a:SV_Target0;float4 b:SV_Target1;float4 c:SV_Target2;};
float dc(float3 a,float3 b){float3 d=a-b;float y=dot(d,float3(.301,.586,.113));return abs(y)*48+abs(d.b-y)*3.9+abs(d.r-y)*5.4;}
float seed(int2 q){ int2 n=q>>1; int2 b=q&1; float4 h=t2.Load(int3(clamp(n,0,int2(src_size)-1),0)); return b.y?(b.x?h.a:h.b):(b.x?h.g:h.r); }
float seed5(int2 q){ int2 b=q&1; float4 h=t5.Load(int3(clamp(q>>1,0,int2(src_size)-1),0)); return b.y?(b.x?h.a:h.b):(b.x?h.g:h.r); }
// SC: output pixels a pixel, across the contour (x) and along it (y)
float cutAt(float4 H,float sg,float t,float d,float2 SC){ float m=H.w*2-1; H.xyz=(H.xyz-128/255.0)*sg;
  float s=t<m?(H.y-H.x)/m:(H.z-H.y)/(1-m); float r=s*SC.x/SC.y; return saturate((H.y+(t-m)*s-d)*SC.x*rsqrt(1+r*r)+.5); }
float3 lab(float3 c){ c*=255; float y=dot(c,float3(.299,.587,.114)); return float3(y,(c.b-y)*.3384,(c.r-y)*.4278); }
float D1(float3 a,float3 b){ a=abs(a-b); return a.x+a.y+a.z; }
float ss(float a,float b,float x){return smoothstep(a,b,x);}

// ------------------------------------------------------------------ 1. dithering: which pixels are extreme
// out: r = lone dot (signed, by 0.5), g = contrast, b/a = extreme across / down (0, .5, 1)
float4 pFeat(float4 p:SV_Position):SV_Target{
  float2 sz=in_size; int2 i=p.xy;
  float3 c=TAP(t0,i).rgb,l=TAP(t0,i+int2(-1,0)).rgb,r=TAP(t0,i+int2(1,0)).rgb,u=TAP(t0,i+int2(0,-1)).rgb,d=TAP(t0,i+int2(0,1)).rgb;
  float C=lum(c); float2 A=float2(lum(l),lum(u))-C,B=float2(lum(r),lum(d))-C; const float e=.8/255;
  float2 x=(A<-e&&B<-e)?1:((A>e&&B>e)?-1:0);
  float dh=max(dst(c,l),dst(c,r)),dv=max(dst(c,u),dst(c,d)),k=max(dh,dv);
  float P=(x.x*x.y>0)?x.x*(1-ss(.275,.49,k)):0;
  return float4(P*.4980+.50196,k,x*.4980+.50196);   // 128 = zero, exactly, on every GPU
}
// out: r = this pixel is part of a dither, g = its contrast.  t0 = source, t1 = feat
float4 pDith(float4 p:SV_Position):SV_Target{
  float2 sz=in_size; int2 i=p.xy;
  float4 f=TAP(t1,i); float3 c=TAP(t0,i).rgb; float P=S8(f.r); float m=0;
  [branch] if(abs(P)>.05){
    float s=0;
    [unroll] for(int y=-2;y<=2;y++)[unroll] for(int x=-2;x<=2;x++){
      int a=abs(x)+abs(y); if(a<2) continue;           // the 4 neighbours cannot be dots of the same sign
      float w=(a==2)?1:.5; int2 q=i+int2(x,y);
      s+=(S8(TAP(t1,q).r)*P>.004&&dst(c,TAP(t0,q).rgb)<.055)?w:0; }
    [unroll] for(int k=0;k<4;k++){ int2 q=i+int2(k<2?k*8-4:0,k<2?0:k*8-20);
      s+=(S8(TAP(t1,q).r)*P>.004&&dst(c,TAP(t0,q).rgb)<.055)?.7:0; }
    m=abs(P)*ss(.9,2.1,s);
  }
  float2 e=round(S8(f.ba));
  // alternate lines: extreme one way only, nine in a row, with their opposites beside
  [branch] if((e.x==0)!=(e.y==0)&&f.g<.235){
    int2 al=e.y!=0?int2(1,0):int2(0,1),ac=al.yx; float v=e.x+e.y; bool run=true;
    [unroll] for(int k=1;k<=4;k++){ float2 a=round(S8(TAP(t1,i+al*k).ba)),b=round(S8(TAP(t1,i-al*k).ba));
      run=run&&dot(a,ac)==v&&dot(b,ac)==v; }
    if(run){ float n=0;
      [unroll] for(int j=1;j<=2;j++){ float w=j==1?-v:v;
        n+=dot(round(S8(TAP(t1,i+ac*j).ba)),ac)==w; n+=dot(round(S8(TAP(t1,i-ac*j).ba)),ac)==w; }
      m=max(m,ss(1.5,3,n)); }
  }
  return float4(m,m*min(f.g,.49),0,1);
}
// the intermediate tone.  t0 = source, t1 = pDith.  a = how much was melted
float4 pMelt(float4 p:SV_Position):SV_Target{
  float2 sz=in_size; int2 i=p.xy; float3 c=TAP(t0,i).rgb;
  float any5=0; [unroll] for(int e=0;e<9;e++) any5+=t1.SampleLevel(smp_linear,(p.xy+float2(e%3,e/3)*1.99-1.99)/sz,0).r;
  [branch] if(any5<.004) return float4(c,0);
  float con=0,mx=0; float ml[25];
  [unroll] for(int y=-2;y<=2;y++)[unroll] for(int x=-2;x<=2;x++){
    float2 d=TAP(t1,i+int2(x,y)).rg; ml[(y+2)*5+x+2]=d.r; mx=max(mx,d.r);
    if(abs(x)<2&&abs(y)<2) con=max(con,d.g); }
  [branch] if(mx<.01) return float4(c,0);
  float sm=0,tw=0; float3 acc=0; const float k1[5]={1,2,2,2,1}; const float fall[5]={1,1,.95,.75,.6};
  [unroll] for(int y2=-2;y2<=2;y2++)[unroll] for(int x2=-2;x2<=2;x2++){
    float3 t=TAP(t0,i+int2(x2,y2)).rgb; float d=dst(c,t),m=ml[(y2+2)*5+x2+2];
    sm=max(sm,fall[abs(x2)+abs(y2)]*m*(1-ss(.275,.49,d)));
    float w=k1[x2+2]*k1[y2+2]*(1-ss(1.1,1.6,d/(con+.031)))*(.15+m);
    acc+=w*t*t; tw+=w; }
  return float4(lerp(c,sqrt(acc/tw),sm),sm);
}
// ------------------------------------------------------------------ 2. banding
// how flat it is here (1 = only a few small steps within 7x7): a band of a gradient, not a texture.
// also the seed of the grain: how the pixel compares with its neighbours (never the colours, never the place)
float4 pBand(float4 p:SV_Position):SV_Target{
  float2 sz=in_size; int2 i=p.xy; float4 c=TAP(t0,i); [branch] if(c.a<.02) return c;
  int st=K[0].x; float3 acc=c.rgb*4; float tw=4;
  [unroll] for(int y=-1;y<=1;y++)[unroll] for(int x=-1;x<=1;x++){ if(x==0&&y==0) continue;
    float4 q=TAP(t0,i+int2(x,y)*st); float w=(x==0||y==0?2:1)*q.a*(1-ss(.05,.065,dst(c.rgb,q.rgb))); acc+=w*q.rgb; tw+=w; }
  float3 o=TAP(t1,i).rgb,n=acc/tw; n=clamp(n,o-.04,o+.04);
  return float4(lerp(c.rgb,n,c.a),c.a);
}
// a picture stretched to the size it takes in the window
float4 pLinear(float4 p:SV_Position):SV_Target{return float4(t0.SampleLevel(smp_linear,(p.xy-out_pos)/out_size,0).rgb,1);}
// ================================================================== the fast chain: everything decided at the picture's
// size, then ONE pass at the output size (any scale): contour (contour.hlsl's heights), tone, light, grain
// r = steps' size, g = steps' number, b = ridge, a = there is something to smooth.  t0 = melted
float4 qSteps(float4 p:SV_Position):SV_Target{
  float2 sz=in_size; int2 i=p.xy; float3 c=TAP(t0,i).rgb,r=TAP(t0,i+int2(1,0)).rgb,d=TAP(t0,i+int2(0,1)).rgb; float Y=lum(c);
  float4 e=float4(lum(TAP(t0,i+int2(-1,0)).rgb),lum(r),lum(TAP(t0,i+int2(0,-1)).rgb),lum(d))-Y;
  float2 g=max(min(e.xz,e.yw),-max(e.xz,e.yw)),s=float2(dst(c,r),dst(c,d)),m=min(s,.12),n=saturate(s*83-.66);
  return float4((m.x+m.y)/.24,(n.x+n.y)*.5,ss(.015,.05,max(g.x,g.y)),any(s>.004&&s<.42));
}
Two qFlat(float4 p:SV_Position){ // t0 = melted, t1 = source, t2 = qSteps
  float2 sz=in_size; int2 i=p.xy; float4 c=TAP(t0,i); float s=0,n=0;
  [unroll] for(int a=0;a<9;a++) s+=t2.SampleLevel(smp_linear,(p.xy+float2(a%3,a/3)*2-2.5)/sz,0).r;
  [unroll] for(int b=0;b<4;b++) n+=t2.SampleLevel(smp_linear,(p.xy+float2(b&1,b>>1)*2-1.5)/sz,0).g;
  float k=1-c.a; n*=.25; Two o; o.a=float4(c.rgb,1-ss(.022,.045,s*(.24/9)));
  o.c=float4(max(ss(.12,.26,n),c.a),TAP(t2,i).b*k,ss(.16,.32,n)*k,t2.SampleLevel(smp_linear,(p.xy-.5)/sz,0).a>0);
  o.b=.5; [branch] if(o.c.b>0||n>.05){ float C=lum(TAP(t1,i).rgb); uint h=0;
  [unroll] for(int j=0;j<12;j++){ const int2 O[12]={{-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1},{-2,0},{2,0},{0,-2},{0,2}};
    float d=lum(TAP(t1,i+O[j]).rgb)-C; h=h*3+(d>.004?2:(d<-.004?1:0)); }
  h*=2654435761u; h^=h>>15; h*=2246822519u; h^=h>>13; h*=3266489917u; h^=h>>16;
  o.b=float4(h&255,h>>8&255,h>>16&255,h>>24)/255.; } return o;
}
float4 qSoft(float4 p:SV_Position):SV_Target{ // t0 = colours, t1 = qFlat.c
  float2 sz=in_size; int2 i=p.xy; float3 c=TAP(t0,i).rgb,acc=c*1.5; float tw=1.5,act=0;
  const int2 O[8]={{-2,0},{2,0},{0,-2},{0,2},{-1,-1},{1,-1},{-1,1},{1,1}};
  [unroll] for(int k=0;k<8;k++){ float3 q=TAP(t0,i+O[k]).rgb; float d=dst(c,q),w=1-ss(.14,.32,d); acc+=w*q; tw+=w; act+=min(d,.2)*w; }
  float4 am=TAP(t1,i); return float4(lum(acc/tw),saturate(act)*am.b,lerp(K[0].y,1,am.r)*(1-K[0].z*am.g),1);
}
// colours + what each pixel needs: 1 2 4 8 = cut below, above, right, left; 128 = tone and light.  t0 colours, t1 hb, t2 vr, t3 qFlat.c, t4 qSoft
float4 qMask(float4 p:SV_Position):SV_Target{
  int2 q=p.xy; float4 c=t0.Load(int3(q,0)); float4 b=t1.Load(int3(q,0)),r=t2.Load(int3(q,0)),u=q.y?t1.Load(int3(q.x,q.y-1,0)):.5,l=q.x?t2.Load(int3(q.x-1,q.y,0)):.5;
  float m=(max(b.x,max(b.y,b.z))>.505?1:0)+(min(u.x,min(u.y,u.z))<.495?2:0)+(max(r.x,max(r.y,r.z))>.505?4:0)+(min(l.x,min(l.y,l.z))<.495?8:0);
  if(t3.Load(int3(q,0)).a>0||abs(lum(c.rgb)-t4.Load(int3(q,0)).r)>.012) m+=128;
  return float4(c.rgb,m/255);
}
// t0 qMask, t1 hb, t2 vr, t3 qSoft, t4 seeds.  K[0] contrast relief grain -, K[1] dither, K[2] t0 t1
float4 qOne(float4 p:SV_Position):SV_Target{
  float2 sz=src_size,P=p.xy-out_pos,SC=out_size/src_size,g=P/SC; int2 q=g; float2 f=g-q;
  float4 e=t0.Load(int3(q,0)); uint k=uint(e.a*255+.5);
  float dn=(frac(52.9829189*frac(dot(floor(P),float2(.06711056,.00583715))))-.5)*K[1].x/255;
  [branch] if(k==0) return float4(e.rgb+dn,1);
  float m=0; int2 o=0; float3 E=e.rgb,A=E; bool sm=k>=128;
  [branch] if(k&1){ m=cutAt(t1.Load(int3(q,0)),2,f.x,1-f.y,SC.yx); o=int2(0,1); }
  [branch] if(k&2){ float v=cutAt(t1.Load(int3(q.x,q.y-1,0)),-2,f.x,f.y,SC.yx); if(v>m){m=v;o=int2(0,-1);} }
  [branch] if(k&4){ float v=cutAt(t2.Load(int3(q,0)),2,f.y,1-f.x,SC); if(v>m){m=v;o=int2(1,0);} }
  [branch] if(k&8){ float v=cutAt(t2.Load(int3(q.x-1,q.y,0)),-2,f.y,f.x,SC); if(v>m){m=v;o=int2(-1,0);} }
  [branch] if(m>0){ float4 a=t0.Load(int3(q+o,0)); A=a.rgb; sm=sm||a.a>.4; }
  [branch] if(!sm) return float4(lerp(E,A,m)+dn,1);
  float4 s=t3.SampleLevel(smp_linear,g/src_size,0); float iv=1/(s.b*(K[2].y-K[2].x)),of=1+K[2].x*s.b*iv;
  float3 X=m>.5?A:E,Z=m>.5?E:A; float mm=m>.5?1-m:m;             // X: the side that prevails here
  float2 w0=.5*(1-f)*(1-f),w2=.5*f*f,w1=1-w0-w2,d0=f-1,d2=f,d1=1-2*f;
  float3 sx=X*.001; float nx=.001,lx=lum(X),gr=0;
  [unroll] for(int i=0;i<9;i++){ int x=i%3,y=i/3; float wx=x==0?w0.x:x==1?w1.x:w2.x,wy=y==0?w0.y:y==1?w1.y:w2.y,dx=x==0?d0.x:x==1?d1.x:d2.x,dy=y==0?d0.y:y==1?d1.y:d2.y;
    float3 T=i==4?E:t0.Load(int3(q,0),int2(x-1,y-1)).rgb,D=abs(T-X); float w=saturate(of-dot(D,float3(.4,.5,.35))*iv);
    gr+=(dx*wy+wx*dy)*w*(lum(T)-lx); w*=wx*wy; sx+=w*T; nx+=w; }
  float3 c=sx/nx; float Y=lum(c),d=Y-s.r;
  float k2=K[0].x*(s.b*1.27-.27)*(1-saturate(abs(d)*6-.5))*d/max(Y,.06)+K[0].y*clamp(gr*7.5,-1,1);
  // grain: waves finer than a pixel, their strengths drawn from how the pixels around compare with each other
  float4 h=t4.SampleLevel(smp_linear,g/src_size,0)-.5; float2 a=6.2832*float2(2*g.x+g.y,g.x-2*g.y),sn,cs; sincos(a,sn,cs);
  k2+=K[0].z*1.4*dot(h,float4(sn,cs))*s.g*saturate(Y*6-.2);
  return float4(saturate(lerp(c*(1+k2),Z,mm)+dn),1);
}
// the artist's own antialiasing undone (contour.hlsl's rule), after the dithering
float4 qDeaa(float4 p:SV_Position):SV_Target{
  float2 sz=in_size; int2 q=p.xy; const int2 O[8]={{0,-1},{1,0},{0,1},{-1,0},{-1,-1},{1,-1},{1,1},{-1,1}}; int k;
  float4 C4=TAP(t0,q); float3 C=C4.rgb,c=lab(C),m[8],l[8]; float d[8];
  [unroll] for(k=0;k<8;k++){ m[k]=TAP(t0,q+O[k]).rgb; l[k]=lab(m[k]); d[k]=D1(c,l[k]); }
  [branch] if(max(max(d[0],d[1]),max(d[2],d[3]))<12) return C4;
  float3 o = C; float best = 0;
  [branch] if (min(min(d[0],d[1]),min(d[2],d[3])) > 12) {
    float4 dn[8]; [unroll] for (k=0;k<8;k++) dn[k] = float4(D1(l[k],l[0]),D1(l[k],l[1]),D1(l[k],l[2]),D1(l[k],l[3]));
    [unroll] for (int a=0;a<4;a++) [unroll] for (int b=a+1;b<4;b++) {
      float ab = dn[a][b];
      [flatten] if (ab > 45 && d[a]+d[b] < ab*1.12+3 && min(d[a],d[b]) > .12*ab && ab > best) {
        float t = .22*ab, na=0, nb=0, bad=0;
        [unroll] for (k=0;k<8;k++) { float la = dn[k][a] < t, lb = (1-la)*(dn[k][b] < t); na += la; nb += lb; bad += (d[k] < .5*t) + (k<4)*(1-la-lb); }
        if (bad == 0 && na+nb >= 5 && na >= 2 && nb >= 2) { best = ab; o = d[a] <= d[b] ? m[a] : m[b]; }
      }
    }
  }
  return float4(o,C4.a);
}
