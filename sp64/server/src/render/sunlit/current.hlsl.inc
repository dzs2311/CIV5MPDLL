// The stock WaterFrame and river textures are already bound by RiverRenderer.
R"current(
cbuffer Water:register(b1){
 row_major float4x4 vp;
 row_major float4x4 overlay;
 float4 padding[13]; float4 camera;
}
cbuffer Timing:register(b2){float time;float thin;float blendMouth;float pad;}
Texture2D smoothWave:register(t0),roughWave:register(t2);
Texture2D opacity:register(t5),bed:register(t6),markings:register(t9),visibility:register(t10);
SamplerState linearWrap:register(s0),linearEdge:register(s5);
struct V{float4 pos:SV_Position;float3 world:TEXCOORD0;float2 uv:TEXCOORD1;float2 bank:TEXCOORD2;};
V vs(float3 p:POSITION,float2 uv:TEXCOORD0,float2 bank:TEXCOORD1){
 V v;v.world=p;v.pos=mul(float4(p,1),vp);
 // Keep the glaze on its own surface without writing depth.
 v.pos.z-=v.pos.w*.0000006;
 v.uv=uv;v.bank=bank;return v;
}
float hash2(float2 p){
 float3 q=frac(p.xyx*float3(.1031,.103,.0973));
 q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);
}
float noise2(float2 p){
 float2 f=frac(p),i=floor(p); f=f*f*(3-2*f);
 return lerp(lerp(hash2(i),hash2(i+float2(1,0)),f.x),
             lerp(hash2(i+float2(0,1)),hash2(i+1),f.x),f.y);
}
float4 ps(V v):SV_Target{
 float2 mapUV=mul(float4(v.world,1),overlay).xy*float2(.5,-.5)+.5;
 float4 fog=visibility.SampleLevel(linearEdge,mapUV,0);
 clip(min(fog.x,fog.z)-.995);
 clip(min(min(mapUV.x,mapUV.y),min(1-mapUV.x,1-mapUV.y)));
 float mark=markings.SampleLevel(linearEdge,mapUV,0).a;
 float mask=opacity.Sample(linearEdge,v.bank).a;
 float across=saturate(1-abs(2*v.bank.y-1));
 float pool=noise2(v.world.xy*.115);
 float channel=smoothstep(.045,.92,across+.42*(pool-.5));
 // U increases upstream at 0.0111 per world unit. Positive scrolling
 // therefore sends crests downstream even as the channel curves.
 float2 uv=v.uv;
 // Great River water ends fade toward bank.x=0. The dry end fades toward 1.
 float mouth=(1-smoothstep(.02,.49,v.bank.x))*blendMouth;
 uv.y=lerp(uv.y,.5+(uv.y-.5)*1.6,thin);
 float2 broad=smoothWave.Sample(linearWrap,uv*float2(2.1,.53)+float2(.084,.006)*time).rg-.5;
 float2 fine=roughWave.Sample(linearWrap,uv*float2(5.6,1.32)+float2(.28,-.024)*time+broad*.12).rg-.5;
 float2 current=uv*float2(21,1.95)+float2(time*.98,.0);
 float2 micro=float2(noise2(current+broad),noise2(current*2.4+fine))-.5;
 float2 slope=(.81*broad+.53*fine+.24*micro)*(.68+.32*channel);
 slope*=1-.28*thin-.23*mouth;
 float2 dx=ddx(v.world.xy),dy=ddy(v.world.xy);
 float2 tangent=dy*ddx(uv.y)-dx*ddy(uv.y);
 tangent*=rsqrt(max(1e-10,dot(tangent,tangent)));
 float2 normal=tangent*slope.x+float2(-tangent.y,tangent.x)*slope.y;
 float3 N=normalize(float3(normal,1));
 float3 look=normalize(camera.xyz-v.world);
 float3 refl=reflect(-look,N);
 float fres=.035+.52*pow(1-saturate(dot(look,N)),4);
 float light=saturate(dot(refl,normalize(float3(.31,.67,.78))));
 float3 riverbed=bed.Sample(linearEdge,saturate(v.bank+slope*float2(.012,.12))).rgb;
 // Low frequency pigment stays still. Only fine reflected light moves.
 float basin=noise2(v.world.xy*.032);
 float belt=lerp(.74,.5,thin);
 float deep=smoothstep(.03,belt,across+.16*(basin-.5)+.035*(pool-.5));
 float3 gravel=lerp(float3(.112,.245,.177),float3(.196,.31,.203),pool);
 float3 jade=lerp(float3(.025,.138,.147),float3(.047,.212,.183),basin);
 jade+=thin*float3(.018,.032,.021);
 float3 water=lerp(gravel+riverbed*.048,jade,deep);
 water=lerp(water,float3(.038,.182,.171),mouth*.87);
 water*=.94+.12*pool+.74*dot(normal,float2(-.54,.84));
 float eddy=noise2(v.world.xy*.09+normal);
 float glint=(.022*pow(light,19)+.22*pow(light,215)*(.15+.85*eddy))*(1-.45*thin);
 float3 sky=lerp(float3(.21,.38,.42),float3(.52,.69,.74),saturate(1-refl.z));
 float3 color=lerp(water,sky,fres)+glint*float3(1,.91,.72);
 float weight=smoothstep(.005,.24,across)*smoothstep(.025,.54,mask);
 return float4(color,weight*(.68+.26*deep-.08*thin)*(1-.27*mouth)*(1-saturate(mark*2)));
}
)current"

