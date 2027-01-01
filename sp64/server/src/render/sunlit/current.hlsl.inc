// The stock WaterFrame and river textures are already bound by RiverRenderer.
R"current(
cbuffer Water:register(b1){
 row_major float4x4 vp;
 row_major float4x4 overlay;
 float4 padding[13]; float4 camera; row_major float4x4 reflectionVP;
}
cbuffer Site:register(b5){float4 siteInfo; float4 sites[128];}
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

// Four neighbouring cells keep the silhouette continuous across tile boundaries.
// Return signed relief with a soft contact shadow on the lee side.
float cobble(float2 uv,float filterWidth){
 float2 origin=floor(uv-.5);
 float relief=0;
 [unroll] for(int n=0;n<4;++n){
   float2 cell=origin+float2(n&1,n>>1);
   float3 rnd=frac(cell.xyx*float3(.1031,.103,.0973));
   rnd+=dot(rnd,rnd.yzx+33.33);
   rnd=frac((rnd.xxy+rnd.yzz)*rnd.zyx);
   float seed=rnd.x;
   float2 offset=rnd.yz-.5;
   float2 q=uv-cell-.5-.54*offset;
   q.x+=q.y*(seed-.5)*.88;
   q.y*=1.04+.82*abs(offset.x);
   q.x+=.21*abs(q.y)*sign(offset.y);
   q.y+=.24*abs(q.x)*sign(offset.x);
   float radius=.12+.224*frac(seed*17.31);
   float len=lerp(length(q),max(abs(q.x),abs(q.y)),.46*seed);
   float cover=1-smoothstep(radius-filterWidth,radius+filterWidth,len);
   float side=dot(q,float2(.42,.86))/radius;
   float shade=1-smoothstep(radius*.66,radius+filterWidth+.06,length(q+float2(.03,.055)));
   relief+=cover*(.77*(seed-.57)+.32*side+.045)-.25*shade*(1-cover);
 }
 return clamp(relief,-.54,.74);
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
Texture2D riverSand:register(t26), riverStone:register(t27);
cbuffer Coast:register(b4){float4 coastScale,coastParams,coastModes,coastHeight;}
float floorDepth(float2 xy,float z){
 float2 uv=(xy+coastScale.xy)*coastScale.zw+coastParams.yz;
 return max(0,z-coastMap.SampleLevel(linearEdge,uv,0).r*coastParams.w);
}
float focusedLight(float2 xy,float t){
 float2 uv=float2(.8*xy.x+.6*xy.y,.8*xy.y-.6*xy.x);
 float2 q=uv*.63+2.7*float2(noise2(xy*.13+t*.12),noise2(uv*.15-t*.16));
 float wave=sin(q.x+.79*t)+sin(q.y-.58*t)+.72*sin(dot(q,float2(.73,.86))+t);
 float w=max(.18,fwidth(wave)*.53);
 float glow=exp(-wave*wave/(w*w))*.18/w;
 float crossing=sin(q.x*1.32-q.y*.49-t*.56)+sin(q.y*1.17+t*.43);
 float width=max(.25,.55*fwidth(crossing));
 float second=exp(-crossing*crossing/(width*width))*.25/width;
 float focus=noise2(xy*.092+float2(.18,-.09)*t);
 return (glow*.65+second*.32+glow*second*.8)*smoothstep(.16,.8,focus)*.84;
}
float4 ps(V v):SV_Target{
 float thin=kind==1?smoothstep(0.,1.,v.uv.x):0;
 float trunk=kind==2?0:1-thin;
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
 d=lerp(d,max(d,across*3.25*mask),thin);
 float channel=smoothstep(.1,7,d);
 // Average moving layers in world space across joining ribbons.
 float churn=saturate(1-length(flow));
 float2 transverse=float2(-flow.y,flow.x);
 float pulse=noise2(p*.123+time*.045);
 flow=flow*(.64+.34*channel)+transverse*(pulse-.5)*(.13+.6*churn);


 // Published poses use the local left normal. CPU converts it to downstream.
 float calm=0, race=0;
 if(trunk>0){
   [loop] for(uint k=0;k<(uint)siteInfo.x;++k){
     float4 damSite=sites[k];
     float2 rel=p-damSite.xy;
     rel.x-=siteInfo.y*round(rel.x*siteInfo.z);
     float d2=dot(rel,rel);
     if(d2>=1849.) continue;
     float downstream=dot(rel,damSite.zw);
     float dist=sqrt(d2);
     calm=max(calm,(1-smoothstep(18.,43.,dist))*(1-smoothstep(-7.,1.,downstream)));
     race=max(race,smoothstep(-1.,4.,downstream)*(1-smoothstep(7.,20.,dist)));
   }
   calm*=trunk*(1-useMouth);
   race*=trunk*(1-useMouth);
 }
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
 float strength=1-.63*calm+.31*race;
 // Keep the legacy refraction path intact for shoreline coverage.
 float speed=1-.71*calm+.36*race;
 float2 surfA=(p-shift*speed)*.035, surfB=(p-other*speed)*.035;
 float2 span=flow*.027;
 float2 waveA=smoothWave.Sample(linearWrap,surfA+span).rg+smoothWave.Sample(linearWrap,surfA-span).rg;
 float2 waveB=smoothWave.Sample(linearWrap,surfB+span).rg+smoothWave.Sample(linearWrap,surfB-span).rg;
 normal=(normal*.26+.70*(lerp(waveA,waveB,mixPhase)*.5-.5))*strength;

 // Broad undulations use a lower frequency than the capillary waves.
 float2 swell=smoothWave.Sample(linearWrap,p*.006+time*float2(.0011,-.0016)).rg-.5;
 normal+=swell*(.29-.16*calm)*channel;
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
 float depthInterior=6.8+3.8*basin+6.1*(pocket-.5)+2.8*(pool-.5)-4.2*bar;
 // Broad deposits on the inside of bends, independent of the ribbon centre.
 float deposit=bar*smoothstep(.21,.76,.64*basin+.36*pool);
 depthInterior=max(2.2,depthInterior-1.8*deposit);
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
 float caustic=(1-smoothstep(.006,.057+min(.09,fwidth(ca)*.47),ca))*(1-deep)*smoothstep(.35,.73,grain);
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
 // Sample towards the sun to approximate the shelter of the upstream bank.
 float2 sunPlanar=normalize(float2(.31,.67));
 float shadow=1-smoothstep(.0,3.2,riverAt(p+sunPlanar*3.7+normal*.85).x);
 float shelter=1-smoothstep(.2,5.,riverAt(p+sunPlanar*8.5).x);
 float shade=(.56*shadow+.44*shelter)*(1-smoothstep(5.,13.,d))*(1-useMouth);
 water*=1-.29*shadow;
 float eddy=noise2(v.world.xy*.09+normal);
 float3 micro=normalize(float3(normal+.19*fine*resolution*strength,1));
 float sunDot=saturate(dot(reflect(-look,micro),normalize(float3(.31,.67,.78))));
 float glint=.015*pow(light,16)+.083*pow(light,82)
             +.48*pow(sunDot,365)*(.14+.86*eddy)*resolution;
 float3 sky=lerp(float3(.21,.38,.42),float3(.52,.69,.74),saturate(1-refl.z));
 // WaterFrame 0x160 and t4 are shared with the stock reflection pass.
 float4 rp=mul(float4(v.world,1),reflectionVP);
 // Vertical displacement breaks long mirrored beams into shorter ripples.
 float2 distortion=(normal+.21*fine*resolution*strength)*float2(.036,.084);
 // Keep the contact line anchored while the tips disperse downstream.
 float freeSurface=smoothstep(1.8,9.,d)*(1-.78*calm)*resolution;
 float2 currentWave=lerp(waveA,waveB,mixPhase)-1;
 distortion+=freeSurface*(float2(.012,.043)*currentWave+float2(.006,.021)*fine);
 distortion*=smoothstep(.3,3.,d);
 float2 reflectedUV=rp.xy/max(.001,rp.w)*float2(.5,-.5)+.5+distortion;
 float4 scene=sceneReflection.SampleLevel(linearEdge,saturate(reflectedUV),0);
 float valid=step(.001,rp.w)*step(max(abs(reflectedUV.x-.5),abs(reflectedUV.y-.5)),.498);
 float reflected=smoothstep(.96,1,fog.z)*valid*saturate(scene.a);
 reflected*=1-freeSurface*(.12+.32*smoothstep(.04,.29,abs(currentWave.y)));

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
 // Bound isolated UV dips by the geometric shore profile on open reaches.
 float support=smoothstep(.36,.41,v.bank.x)*(1-smoothstep(.54,.62,v.bank.x));
 float floorMask=smoothstep(.7,7.35,d);
 if(trunk>0 && useMouth==0)
   coverage+=trunk*support*min(.075,max(0.,floorMask-coverage))*smoothstep(.08,.36,coverage)*smoothstep(2.6,3.6,d)*(1-smoothstep(4.1,5.1,d));
 float taper=1-useMouth*smoothstep(-max(16.,shape.y*1.4),-1.,alongM);

 float weight=coverage*shore*taper*lerp(.81,.50,thin);
 // Bed stays in world space. The low frequency gravel shelf follows inside bends.
 float clear=saturate(.68-.52*smoothstep(.4,6.7,effective)+.21*bar+.19*(sand-.5));
 float3 bottom=lerp(float3(.10,.196,.134),float3(.40,.383,.244),saturate(.55*sand+.30*shelf+.25*bar));
 // Sand bars break up the gravel, fading into silt at depth.
 float shoalPatch=smoothstep(.32,.79,.45*sand+.35*shelf+.20*grain);

 // Two sizes of exposed gravel separated by patches of fine sediment.
 float2 settled=p+.25*(hit-p);
 float2 rockUV=float2(.8*settled.x+.6*settled.y,.8*settled.y-.6*settled.x);
 rockUV+=.14*float2(shelf,grain);
 float exposure=smoothstep(.27,.69,.47*grain+.33*shelf+.20*(1-sand));
 float closeUp=1-smoothstep(.16,.43,footprint);
 float bedMix=(1-smoothstep(4.1,9.2,effective))*(.17+.83*exposure);
 float relief=0;
 if(bedMix>.001 && footprint<.67){
   float coarse=cobble(rockUV*.74,clamp(.38*footprint,.022,.20));
   relief=coarse*(1-smoothstep(.27,.67,footprint));
   if(closeUp>0)
     relief+=.53*closeUp*cobble(float2(rockUV.y,-rockUV.x)*1.83,clamp(.94*footprint,.03,.21));
 }
 float pebbles=.21*(smoothstep(.32,.71,stones)-.5);
 bottom=lerp(bottom,float3(.49,.415,.25),.55*shoalPatch);
 bottom*=.83+.34*grain+.59*detail*pebbles*(1-.64*shoalPatch);
 bottom*=lerp(float3(.68,.75,.66),float3(1.22,1.15,1.01),smoothstep(.22,.80,.6*sand+.4*basin));
 bottom+=float3(.043,.053,.035)*caustic*detail*smoothstep(.28,.77,sand);
 bottom*=1+bedMix*relief*1.16;
 float3 body=lerp(float3(.018,.133,.139),float3(.053,.284,.222),saturate(.64*pool+.36*shelf));
 float basinShade=smoothstep(2.,9.,effective)*smoothstep(.14,.82,pocket);
 body=lerp(body,float3(.012,.098,.119),.56*basinShade);
 float3 transmission=exp(-float3(.405,.249,.212)*max(.0,effective-(1.3*shoalPatch+1.1*deposit)*(1-deep)));
 float3 scatter=lerp(float3(.029,.217,.164),float3(.006,.058,.078),smoothstep(.21,.91,deep));
 float3 clearWater=lerp(lerp(body,scatter,.87),bottom,.87*transmission+.105*clear*(1-deep));
 clearWater+=float3(.044,.069,.033)*bar*grain;
 clearWater=lerp(clearWater,bottom*float3(.45,.76,.71),.18*bedMix);
 clearWater*=.93+.18*grain+.20*(pocket-.5);

 // Crossfade two independently advected normals at the phase reset.
 float2 na=roughWave.Sample(linearWrap,(p-shift)*.082+broad*.06).rg-.5;
 float2 nb=roughWave.Sample(linearWrap,(p-other)*.082+broad*.06).rg-.5;
 float2 drift=lerp(na,nb,mixPhase);
 float ripple=lerp(noise2(a*float2(.84,.84)+broad*.52),noise2(b*float2(.84,.84)+broad*.52),mixPhase);
 float tilt=(dot(drift,float2(-.46,.83))+.42*(ripple-.5))*strength;
 // R83. Use the same post-carve terrain, sRGB materials and light units as the sea.
 // Preserve the surface coverage coordinates and the old path when maps are absent.
 float optics=0;
 uint sandW,sandH;
 riverSand.GetDimensions(sandW,sandH);
 if(sandW>0 && coastParams.w>0){
   float z=v.world.z;
   float depth=floorDepth(p,z);
   float3 waterN=normalize(float3(slope*1.85,1));
   float3 bent=refract(-look,waterN,.7502);
   float2 travel=bent.xy/max(.35,-bent.z)*smoothstep(.6,3.,d);
   float2 guess=p+travel*min(depth,6.);
   float secondDepth=floorDepth(guess,z);
   float2 target=p+travel*min(6.,lerp(depth,secondDepth,.65));
   float accept=smoothstep(.05,.66,floorDepth(target,z))*smoothstep(.15,1.8,riverAt(target).x);
   float2 xy=lerp(p,target,accept);
   float path=lerp(depth,secondDepth,.23*accept)/max(.62,look.z);
   // The channel floor has long flat sections. Use bars and pools to vary sediment.
   float optical=clamp(.94*path+.39*min(effective,11.)+.49*calm-.39*deposit,.24,9.);
   optical=lerp(optical,min(optical,3.1),thin);
   optical=lerp(optical,4.4+.72*pool,step(1.5,kind));
   float3 transmittance=exp(-float3(.48,.245,.205)*optical);
   float3 beach=riverSand.Sample(linearWrap,xy/83.).rgb*float3(1.07,.99,.81);
   float3 stone=riverStone.Sample(linearWrap,xy/53.).rgb;
   float gravelWeight=smoothstep(.43,.79,.51*grain+.34*basin+.15*shelf)*(1-.65*shoalPatch);
   float3 floorRGB=lerp(beach,stone,.72*gravelWeight)*float3(.79,.76,.75);
   floorRGB=lerp(floorRGB,bottom,.33)*(.88+.21*sand+.44*bedMix*relief);
   float shimmer=focusedLight(xy,time) * smoothstep(.13,.85,depth);
   floorRGB+=float3(.31,.45,.37)*shimmer*(.23+.77*smoothstep(.36,.69,grain))*(1-.74*shade)*(.94-.46*calm);
   float3 volume=lerp(float3(.012,.253,.241),float3(.007,.084,.127),smoothstep(1.1,6.7,optical));
   float3 lit=lerp(volume,floorRGB,transmittance)*(.94+.12*pool+.43*dot(normal,float2(-.61,.75)));
   float mouthFade=useMouth*smoothstep(-max(20.,shape.y*1.8),0.,alongM);
   optics=(1-mouthFade)*smoothstep(.35,2.7,d);
   optics*=lerp(1.,.78,step(1.5,kind));
   clearWater=lerp(clearWater,lit,optics);
   hit=lerp(hit,xy,optics);
   clear=lerp(clear,transmittance.g,optics);
   // Keep the silhouette unchanged. Suppress the grey stock underlayer only in the interior.
   if(trunk>0) weight=lerp(weight,coverage*shore*taper*.97,trunk*optics*smoothstep(2.7,6.,d));
 }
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
 color=lerp(clearWater,color,.23*(1-optics));
 color+=float3(.09,.115,.11)*detail*smoothstep(.31,.51,tilt)*(.33+.67*pulse);
 color+=float3(.052,.105,.104)*tilt*detail;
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
 // The wet lip is at U=.264. Its edge moves from |V|=1 to .68 at
 // the throat. Fade to the copied sea along that sloping boundary.
 float flareEdge=lerp(1.,.68,saturate((v.bank.x-.264)/.236));
 float flank=smoothstep(.20+.22*reach,.97,lateral/flareEdge);
 float feather=smoothstep(.006,.295,v.bank.x+broken*reach-.095*flank);
 float core=feather*(1-flank);
 float tip=1-core;
 submerged=max(submerged,lerp(thin*pad*fadeSea*smoothstep(.01,.65,depthSea),tip*pad,fan));
 weight=lerp(weight,.88*smoothstep(.0,2.,d),fan);
 // In a walled channel bank UV spans [.16,.84]. Retain water up to the masonry.
 float wall=canal*smoothstep(.35,.49,v.bank.x);
 float contact=smoothstep(.62,.685,lateral);
 float3 trench=lerp(float3(.041,.145,.147),float3(.037,.128,.133),contact);
 float3 lining=lerp(trench,clearWater,.42*optics)+(color-clearWater)*.55+float3(.014,.033,.026)*shelf;
 color=lerp(color,lining*lerp(.62,1.,sight),wall*smoothstep(.20,.68,lateral));
 weight=lerp(weight,.88-.06*contact,wall);
 float join=canal*(1-smoothstep(.34,.49,v.bank.x))*(1-smoothstep(.1,1.5,off));
 weight=lerp(weight,.80*shore,join);
 float riffle=dot(fine+.46*crossWave,float2(-.45,.89));
 color+=(float3(.055,.086,.098)*riffle+float3(.17,.205,.22)*smoothstep(.27,.52,riffle))*detail*strength;
 float4 junction=jets.SampleLevel(linearEdge,st,0);
 float meet=smoothstep(.05,.87,junction.a)*smoothstep(.25,2.8,d);
 float3 joined=.72*color+float3(.057,.084,.087)*lerp(.62,1.,sight);
 color=lerp(color,joined,meet);
 weight=lerp(weight,1.,meet);
 // Composite surface light last, before the estuary handoff. The
 // reflection target is transparent wherever no model was rendered.
 float specVisibility=smoothstep(.96,1,fog.z)*smoothstep(.1,1.9,d);
 float openSky=smoothstep(.12,.84,1-refl.z);
 float skyMix=.014+.026*smoothstep(.06,.40,tilt)+.88*fres+.012*calm+.075*openSky;
 // A wide reflected light lobe sits under the small bright facets.
 float sheen=pow(light,28)*(.46+.54*eddy)*(.55+.45*channel);
 float crest=smoothstep(.095,.29,dot(currentWave,float2(.42,.91)));
 sheen+=crest*freeSurface*(.32+.68*light)*smoothstep(.23,.74,pulse);
 float sunVis=(1-.88*shade)*(1-.76*reflected);
 color*=1-shade*float3(.35,.275,.195)*specVisibility;
 color+=float3(.037,.052,.062)*sheen*sunVis*specVisibility;
 // Preserve blue-green body colour beneath scattered sun flecks.
 sky*=float3(.68,.92,1.04);
 color+=float3(.093,.13,.12)*race*smoothstep(.52,.82,ripple)*specVisibility;
 // The bank probe supplies diffuse local colour only. Keep model silhouettes in t4.
 float2 outward=-bankGrad*rsqrt(max(.001,dot(bankGrad,bankGrad)));
 float facing=smoothstep(-.05,.58,dot(outward,refl.xy));
 float nearBank=(1-smoothstep(3.5,12.,d))*smoothstep(.04,.51,length(bankGrad))*facing;
 float bankLight=nearBank*specVisibility*(1-useMouth)*(1-reflected);
 float3 environment=sky;
 if(pad>.5 && trunk>0 && bankLight>.001 && sight>.99){
   float2 bankPos=p+outward*(d+2.6)+normal*5.5;
   float4 projected=mul(float4(bankPos,v.world.z,1),vp);
   float2 sampleUV=projected.xy/max(.001,projected.w)*float2(.5,-.5)+.5;
   float2 fogUV=mul(float4(bankPos,v.world.z,1),overlay).xy*float2(.5,-.5)+.5;
   float guard=1-smoothstep(.445,.493,max(abs(sampleUV.x-.5),abs(sampleUV.y-.5)));
   guard*=step(.001,projected.w)*step(max(abs(fogUV.x-.5),abs(fogUV.y-.5)),.498);
   guard*=smoothstep(.985,1.,visibility.SampleLevel(linearEdge,saturate(fogUV),0).z);
   guard*=1-smoothstep(.05,1.,riverAt(bankPos).x);
   float3 bankRGB=oceanScene.SampleLevel(linearEdge,saturate(sampleUV),0).rgb;
   float3 tint=min(bankRGB,float3(.36,.43,.32))*.68+float3(.005,.022,.024);
   float amount=trunk*bankLight*guard;
   environment=lerp(sky,tint,amount);
   skyMix+=amount*(.25+.16*calm);
 }
 color=lerp(color,environment,saturate(skyMix)*specVisibility);
 color=lerp(color,scene.rgb,reflected*specVisibility*saturate(.39+.12*deep+.38*fres+.12*calm+.14*nearBank));
 color+=glint*sunVis*(1-.62*bankLight)*(.74-.47*calm)*(.09+.91*smoothstep(.36,.72,pulse))*float3(1,.91,.70)*specVisibility;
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

