// The stock WaterFrame and river textures are already bound by RiverRenderer.
R"current(
cbuffer Water:register(b1){
 row_major float4x4 vp;
 row_major float4x4 overlay;
 float4 padding[13]; float4 camera; row_major float4x4 reflectionVP;
}
cbuffer Timing:register(b2){float time;float kind;float blendMouth;float pad;}
Texture2D smoothWave:register(t0),roughWave:register(t2);
Texture2D sceneReflection:register(t4);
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
cbuffer Basin:register(b3){float4 gridR5,axesR5[256],sizesR5[256];}
Texture2D<float4> fieldR5:register(t21);
uint localOutlet(float2 p){
 float2 uvR5=(p-gridR5.xy)*gridR5.zw;
 uint w,h;fieldR5.GetDimensions(w,h);
 return (uint)round(fieldR5.Load(int3(floor(uvR5*float2(w,h)),0)).a*255);
}

float4 riverAt(float2 p){float2 coord=(p-gridR5.xy)*gridR5.zw;
 float4 raw=fieldR5.SampleLevel(linearEdge,coord,0);
 return float4(raw.x*31.875,raw.x>0 ? raw.yz*2-1 : float2(0,0),0);}
float2 filteredDir(float2 p){
 float2 e=float2(2.8,0);
 return (riverAt(p).yz*2+riverAt(p+e).yz+riverAt(p-e).yz+riverAt(p+e.yx).yz+riverAt(p-e.yx).yz)/6;
}
Texture2D<float4> jets:register(t25);
Texture2D<float4> oceanScene:register(t22);
Texture2D<float4> coastMap:register(t23);
cbuffer Coast:register(b4){float4 coastScale,coastParams,coastModes,coastHeight;}
float4 ps(V v):SV_Target{
 float thin=kind==1?1:0;
 float2 mapUV=mul(float4(v.world,1),overlay).xy*float2(.5,-.5)+.5;
 float4 fog=visibility.SampleLevel(linearEdge,mapUV,0);
 // Feather material inside the visibility boundary. Never extend into hidden water.
 // Mask centres: visible=101, explored=100, undiscovered=010 (RGB).
 float seen=fog.x;
 clip(seen-.001);
 float2 px=abs(ddx(mapUV))+abs(ddy(mapUV));
 float2 hStep=float2(px.x,0)*10;
 float2 vStep=float2(0,px.y)*10;
 float4 nearby=(visibility.SampleLevel(linearEdge,mapUV+hStep,0)+visibility.SampleLevel(linearEdge,mapUV-hStep,0)
               +visibility.SampleLevel(linearEdge,mapUV+vStep,0)+visibility.SampleLevel(linearEdge,mapUV-vStep,0))*.25;
 float visibleMix=smoothstep(.03,.96,seen)*smoothstep(.05,.96,nearby.x);
 float sight=smoothstep(.02,.98,.68*fog.z+.32*nearby.z);
 clip(min(min(mapUV.x,mapUV.y),min(1-mapUV.x,1-mapUV.y)));
 float mark=markings.SampleLevel(linearEdge,mapUV,0).a;
 float mask=opacity.Sample(linearEdge,v.bank).a;
 float across=saturate(1-abs(2*v.bank.y-1));
 float2 p=v.world.xy,e=float2(1.65,0);
 float4 f=riverAt(p);
 float2 flow=(2*f.yz+riverAt(p+e).yz+riverAt(p-e).yz+riverAt(p+e.yx).yz+riverAt(p-e.yx).yz)/6;
 float pool=noise2(p*.051);
 uint idR5=localOutlet(p);
 float4 outlet=axesR5[idR5],shape=sizesR5[idR5];
 float useMouth=idR5>0 && kind==0 ? blendMouth : 0;
 float d=max(0,f.x);
 // Thin stock reaches may be narrower than an atlas pixel.
 if(thin>.5) d=max(d,across*3.25*mask);
 float channel=smoothstep(.1,7,d);
 // Average moving layers in world space across joining ribbons.
 float churn=saturate(1-length(flow));
 float2 transverse=float2(-flow.y,flow.x);
 float pulse=noise2(p*.123+time*.045);
 flow=flow*(.64+.34*channel)+transverse*(pulse-.5)*(.13+.6*churn);
 float2 shift=flow*(frac(time*.16)-.5)*7;
 float2 other=flow*(frac(time*.16+.5)-.5)*7;
 float mixPhase=abs(frac(time*.16)*2-1);
 float2 broad=lerp(smoothWave.Sample(linearWrap,(p-shift)/float2(61,33)).rg,smoothWave.Sample(linearWrap,(p-other)/float2(61,33)).rg,mixPhase)-.5;
 float2 fine=roughWave.Sample(linearWrap,p/float2(24,14)+float2(.021,.034)*time+broad*.21).rg-.5;
 float2 crossWave=roughWave.Sample(linearWrap,float2(p.x+p.y,p.y-p.x)/float2(52,32)+float2(.02,-.027)*time).rg-.5;
 float2 normal=(broad*.77+fine*.33+crossWave*.24)*(.49+.51*channel)*(1+.24*churn);
 // Filter short waves at strategic zoom before they move the riverbed.
 float footprint=length(fwidth(p));
 float resolution=1-smoothstep(.28,1.12,footprint);
 float2 slope=(.72*broad+.19*crossWave+.16*fine*resolution)*(.55+.45*channel);
 float3 N=normalize(float3(normal,1));
 float3 look=normalize(camera.xyz-v.world);
 float3 refl=reflect(-look,N);
 float fres=.021+.52*pow(1-saturate(dot(look,N)),4);
 float light=saturate(dot(refl,normalize(float3(.31,.67,.78))));
 // Keep the gravel fixed. Refract toward the bed, limiting displacement at banks.
 // Displace relative to a flat interface, keeping the bed anchored
 // as the camera moves. Fade the displacement on both sides of the ray.
 float3 ray=refract(-look,normalize(float3(slope,1)),.752);
 float3 flatRay=refract(-look,float3(0,0,1),.752);
 float2 bend=ray.xy/max(.5,-ray.z)-flatRay.xy/max(.5,-flatRay.z);
 float2 offset=bend*min(2.6,.42*d)*resolution;
 offset*=min(1.,.65/max(.001,length(offset)));
 float2 hit=p+offset*smoothstep(.25,1.8,min(d,riverAt(p+offset).x));
 float grain=noise2(hit*.44);
 float basin=noise2(hit*.025+.38*pool);
 float shelf=noise2(hit*.112+grain*.24);
 float effective=max(.0,d+.85*(shelf-.5)+1.2*(pool-.5));
 // Flow curvature points to the inner bend. Build a gravel shelf there.
 float2 tangent=flow*rsqrt(max(.01,dot(flow,flow)));
 float2 smoothFlow=filteredDir(p);
 float2 curvature=filteredDir(p+smoothFlow*8)-filteredDir(p-smoothFlow*8);
 float2 bankGrad=float2(riverAt(p+e).x-riverAt(p-e).x,riverAt(p+e.yx).x-riverAt(p-e.yx).x)/3.3;
 float shoal=smoothstep(-.08,.49,-dot(curvature,bankGrad));
 float bar=(1-smoothstep(2,10,d))*shoal*smoothstep(.52,.95,length(smoothFlow));
 // Only the shore is distance driven. Let bars and pools displace the deep channel.
 float shoalWidth=6.6+5.4*bar+2.3*pool;
 float inner=smoothstep(0.,shoalWidth,d);
 float pocket=noise2(hit*.037+float2(.57*shelf,.33*pool));
 float depthInterior=6.2+3.7*basin+5.2*(pocket-.5)+2.3*(pool-.5)-3.6*bar;
 effective=lerp(.24+.49*effective,depthInterior,inner);
 float2 strata=hit+float2(grain,pool)*1.1;
 float sand=noise2(strata*.22+basin*.7);
 float stones=noise2(strata*1.17);
 float detail=1-smoothstep(.36,1.18,length(fwidth(p)));
 float pockets=smoothstep(.34,.84,.61*sand+.39*grain);
 effective*=1+.32*(sand-.5)+.13*(shelf-.5);
 float deep=smoothstep(2.7,11.9,effective);
 float3 gravel=lerp(float3(.114,.158,.087),float3(.416,.366,.206),saturate(.54*shelf+.46*pockets+.16*bar));
 gravel*=.84+.32*grain+.38*(stones-.5)*detail;
 float3 jade=lerp(float3(.043,.209,.152),float3(.011,.066,.079),deep);
 float3 trans=exp(-float3(.41,.25,.29)*effective);
 // Broken light on the bed, suppressed in the fast deep centre.
 float2 lens=hit*.36+broad*.64+fine*.29;
 float ca=abs(noise2(lens+time*.063)+.32*noise2(lens*1.89-time*.07)-.66);
 float caustic=1-smoothstep(.006,.041+min(.09,fwidth(ca)*.47),ca);
 gravel+=float3(.081,.103,.058)*caustic*detail*smoothstep(.36,.68,sand)*smoothstep(.4,2.7,d)*(.26+.74*grain);
 float3 water=lerp(jade,gravel,trans);
 water+=float3(.008,.026,.021)*shelf;

float2 deltaM=p-outlet.xy;
float alongM=dot(deltaM,outlet.zw);
float acrossM=dot(deltaM,float2(-outlet.w,outlet.z));
float widthM=max(5.,13.3*shape.x);
float spreadM=max(0.,alongM);
float curlM=noise2(float2(alongM*.045-time*.12,acrossM*.089));
float bendM=(curlM-.5)*(1.6+.22*spreadM)+.13*spreadM*sin(alongM*.061);
float lateralM=abs(acrossM+bendM)/(widthM+.27*spreadM);
float centerM=exp(-1.32*lateralM*lateralM);
float featherM=noise2(p*.123-outlet.zw*time*.14);
float mixM=(1-smoothstep(2.,49.,spreadM+14*(curlM-.5)+7*(featherM-.5)))*smoothstep(-39.,-6.,alongM);
float3 estuary=lerp(float3(.103,.252,.209),float3(.039,.163,.153),centerM);
estuary+=float3(.041,.052,.034)*(featherM-.5);
 float tidal=useMouth*mixM*(1-smoothstep(.75,1.55,lateralM));
 water=lerp(water,estuary,tidal*.98);
 water*=.93+.13*pool+.56*dot(normal,float2(-.54,.84));
 float shadow=1-smoothstep(.0,3.2,riverAt(p+float2(-1.6,3.3)+normal*.85).x);
 water*=1-.29*shadow;
 float eddy=noise2(v.world.xy*.09+normal);
 float3 micro=normalize(float3(normal+.31*fine*resolution,1));
 float sunDot=saturate(dot(reflect(-look,micro),normalize(float3(.31,.67,.78))));
 float glint=.068*pow(light,14)+.19*pow(light,88)
             +.58*pow(sunDot,310)*(.22+.78*eddy)*resolution;
 float3 sky=lerp(float3(.21,.38,.42),float3(.52,.69,.74),saturate(1-refl.z));
 // WaterFrame 0x160 and t4 are shared with the stock reflection pass.
 float4 rp=mul(float4(v.world,1),reflectionVP);
 float2 reflectedUV=rp.xy/max(.001,rp.w)*float2(.5,-.5)+.5+slope*.009;
 float4 scene=sceneReflection.SampleLevel(linearEdge,saturate(reflectedUV),0);
 float valid=step(.001,rp.w)*step(max(abs(reflectedUV.x-.5),abs(reflectedUV.y-.5)),.498);
 float reflected=smoothstep(.96,1,fog.z)*valid*saturate(scene.a);
 float glimmer=pow(saturate(1-abs(fine.y+.41*broad.x)*8),5);
 float3 color=water;
 color+=float3(.012,.019,.016)*glimmer*(.42+.58*channel);
 // Discontinuous threads follow the local current with bounded UV travel.
 float2 a=p-shift,b=p-other;
 float trail=lerp(noise2(a*.54+crossWave*.55),noise2(b*.54+crossWave*.55),mixPhase);
 float strands=smoothstep(.61,.91,trail)*smoothstep(.46,.78,pulse)*detail;
 color+=float3(.071,.094,.083)*strands*(.23+churn+.38*channel);

 // Keep original river shading visible, especially along banks.
 float margin=d+(.87*(shelf-.5)+.42*(grain-.5))*smoothstep(.1,1.9,d);
 float shore=smoothstep(.15,lerp(5.6,2.4,thin),margin);
 float coverage=smoothstep(.03,.94,mask);
 float taper=1-useMouth*smoothstep(-max(16.,shape.y*1.4),-1.,alongM);

 float weight=coverage*shore*taper*lerp(.81,.50,thin);
 // Bed stays in world space. The low frequency gravel shelf follows inside bends.
 float clear=saturate(.68-.52*smoothstep(.4,6.7,effective)+.21*bar+.19*(sand-.5));
 float3 bottom=lerp(float3(.10,.196,.134),float3(.40,.383,.244),saturate(.55*sand+.30*shelf+.25*bar));
 bottom*=.88+.23*grain+.24*detail*(stones-.5);
 bottom+=float3(.105,.144,.079)*caustic*detail*smoothstep(.28,.77,sand);
 float3 body=lerp(float3(.018,.133,.139),float3(.053,.284,.222),saturate(.64*pool+.36*shelf));
 float basinShade=smoothstep(2.,9.,effective)*smoothstep(.14,.82,pocket);
 body=lerp(body,float3(.012,.098,.119),.56*basinShade);
 float3 clearWater=lerp(body,bottom,clear);
 clearWater+=float3(.044,.069,.033)*bar*grain;
 clearWater*=.93+.18*grain+.20*(pocket-.5);
 clearWater+=float3(.052,.108,.084)*caustic*detail*smoothstep(.31,.74,sand);
 // Crossfade two independently advected normals at the phase reset.
 float2 na=roughWave.Sample(linearWrap,(p-shift)*float2(.058,.14)+broad*.06).rg-.5;
 float2 nb=roughWave.Sample(linearWrap,(p-other)*float2(.058,.14)+broad*.06).rg-.5;
 float2 drift=lerp(na,nb,mixPhase);
 float ripple=lerp(noise2(a*float2(.44,1.51)+broad*.52),noise2(b*float2(.44,1.51)+broad*.52),mixPhase);
 float tilt=dot(drift,float2(-.46,.83))+.72*(ripple-.5);
 // Use the pre-river frame only for local bed detail. Reject banks,
 // submerged mouths and the visibility boundary; never sample across land.
 if(pad>.5 && d>1.8 && sight>.99 && useMouth<.5){
   float4 hp=mul(float4(hit,v.world.z,1),vp);
   float2 uv=hp.xy/max(.001,hp.w)*float2(.5,-.5)+.5;
   float2 groundUV=mul(float4(hit,v.world.z,1),overlay).xy*float2(.5,-.5)+.5;
   float inside=step(max(abs(uv.x-.5),abs(uv.y-.5)),.498)*step(.001,hp.w);
   float visibleBed=smoothstep(.98,1,visibility.SampleLevel(linearEdge,groundUV,0).z);
   float3 bedSample=oceanScene.SampleLevel(linearEdge,saturate(uv),0).rgb;
   float3 bedDetail=clamp(bedSample-oceanScene.Load(int3(v.pos.xy,0)).rgb,-.12,.12);
   clearWater+=bedDetail*clear*smoothstep(1.8,4,d)*inside*visibleBed*resolution*.55;
 }
 color=lerp(clearWater,color,.23);
 color+=float3(.32,.37,.36)*detail*smoothstep(.31,.51,tilt)*(.33+.67*pulse);
 color+=float3(.12,.154,.15)*tilt*detail;
 color*=lerp(.62,1.,sight);
 // Remove the stock ribbon over the submerged cap using the pre-river sea.
 float submerged=useMouth*pad*smoothstep(-.85*shape.y,-1.5,alongM+1.2*(curlM-.5));

 float2 st=(p+coastScale.xy)*coastScale.zw+coastParams.yz;
 float off=coastMap.SampleLevel(linearEdge,st,0).g*160;
 float depthSea=max(0,coastHeight.x-coastMap.SampleLevel(linearEdge,st,0).r*coastParams.w);
 float fadeSea=smoothstep(1.,18.,off+min(4.,depthSea*.9));
 float canal=step(1.5,kind);
 // Blend the projected fan to the underlying ocean before its outer edges.
 float fan=canal*(1-smoothstep(.32,.50,v.bank.x))*smoothstep(.01,1.5,off);
 float lateral=abs(2*v.bank.y-1);
 float broken=(noise2(p*.23+normal*.33)-.5)*.042;
 float reach=smoothstep(.0,.32,v.bank.x);
 float flank=smoothstep(.20+.22*reach,.94,lateral);
 float feather=smoothstep(.006,.295,v.bank.x+broken*reach-.095*flank);
 float core=feather*(1-flank);
 float tip=1-core;
 submerged=max(submerged,lerp(thin*pad*fadeSea*smoothstep(.01,.65,depthSea),tip*pad,fan));
 weight=lerp(weight,.88*smoothstep(.0,2.,d),fan);
 // In a walled channel bank UV spans [.16,.84]. Retain water up to the masonry.
 float wall=canal*smoothstep(.35,.49,v.bank.x);
 float contact=smoothstep(.62,.685,lateral);
 float3 trench=lerp(float3(.041,.145,.147),float3(.037,.128,.133),contact);
 float3 lining=trench+(color-clearWater)*.55+float3(.014,.033,.026)*shelf;
 color=lerp(color,lining*lerp(.62,1.,sight),wall*smoothstep(.20,.68,lateral));
 weight=lerp(weight,.88-.06*contact,wall);
 float join=canal*(1-smoothstep(.34,.49,v.bank.x))*(1-smoothstep(.1,1.5,off));
 weight=lerp(weight,.80*shore,join);
 float riffle=dot(fine+.46*crossWave,float2(-.45,.89));
 color+=float3(.085,.115,.13)*riffle*detail+float3(.19,.23,.24)*smoothstep(.27,.52,riffle)*detail;
 float4 junction=jets.SampleLevel(linearEdge,st,0);
 float meet=smoothstep(.05,.87,junction.a)*smoothstep(.25,2.8,d);
 float3 joined=.72*color+float3(.057,.084,.087)*lerp(.62,1.,sight);
 color=lerp(color,joined,meet);
 weight=lerp(weight,1.,meet);
 // Composite surface light last, before the estuary handoff. The
 // reflection target is transparent wherever no model was rendered.
 float specVisibility=smoothstep(.96,1,fog.z)*smoothstep(.1,1.9,d);
 float skyMix=.048+.11*smoothstep(.06,.40,tilt)+.66*fres;
 color=lerp(color,sky,saturate(skyMix)*specVisibility);
 color=lerp(color,scene.rgb,reflected*specVisibility*(.45+.18*deep+.14*fres));
 color+=glint*float3(1,.91,.70)*specVisibility;
 float3 sea=oceanScene.Load(int3(v.pos.xy,0)).rgb;
 // Hold a shallow blue-green tint before handing over to sea.
 float brackish=thin*pad*smoothstep(.0,4.,off)*(1-smoothstep(4.,19.,off));
 sea=lerp(sea,float3(.085,.245,.226)+.21*sea,.12*brackish*(1-junction.r));
 float opacityOut=lerp(weight,1.,submerged);
 color=lerp(color,sea,submerged/max(.0001,opacityOut));
 // Do not let junction highlights repaint the transparent canal rim.
 weight=opacityOut*lerp(1.,coverage,join);
 return float4(color,weight*visibleMix*(1-saturate(mark*2)));
}
)current"

