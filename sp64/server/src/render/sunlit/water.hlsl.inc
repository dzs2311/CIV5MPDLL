// Embedded in the server; b1 is c5r::water's per-view WaterFrame.
R"sunlit(
cbuffer Water:register(b1){
 row_major float4x4 vp;
 row_major float4x4 overlay;
 float4 waveParams[4];
 float4 level;
 float4 reserved[8];
 float4 camera;
 row_major float4x4 reflectionVP; // WaterFrame 0x160
}
cbuffer Basin:register(b3){float4 gridR5,axesR5[256],sizesR5[256];}
Texture2D<float4> jets:register(t25);
Texture2D<float4> fieldR5:register(t21);
uint localOutlet(float2 p){
 float2 uvR5=(p-gridR5.xy)*gridR5.zw;
 uint w,h;fieldR5.GetDimensions(w,h);
 return (uint)round(fieldR5.Load(int3(floor(uvR5*float2(w,h)),0)).a*255);
}
cbuffer Local:register(b2){float4 originScale; float4 params;float4 modes;}
Texture2D<float4> fieldMap:register(t14);
Texture2D rock:register(t15),sand:register(t16),waves:register(t0);
Texture2D sceneReflection:register(t4);
Texture2D markings:register(t9),visibility:register(t10);
SamplerState clampMap:register(s14),repeatMap:register(s15);
static const float4 options=float4(10,1,1,0);
#define eye float4(camera.xyz,params.x)
#define center float3(0,0,level.x)
float2 uv(float2 p){return (p+originScale.xy)*originScale.zw+params.yz;}
float height(float2 p){return fieldMap.SampleLevel(clampMap,uv(p),0).r*params.w;}
float shore(float2 p){return fieldMap.SampleLevel(clampMap,uv(p),0).g*160;}
struct V{float4 pos:SV_Position;float3 p:TEXCOORD;};
V vs(float4 input:POSITION){
 V v; v.p=float3(input.xy,level.x); v.pos=mul(float4(v.p,1),vp);return v;
}
float h(float2 p){float3 a=frac(p.xyx*float3(.1031,.103,.0973));a+=dot(a,a.yzx+33.33);return frac((a.x+a.y)*a.z);}
float n(float2 p){float2 u=frac(p),i=floor(p);u=u*u*(3-2*u);return lerp(lerp(h(i),h(i+float2(1,0)),u.x),lerp(h(i+float2(0,1)),h(i+1),u.x),u.y);}
// Travelling crest and asymmetric trailing wash, broken up along the coast.
float breaker(float d,float2 p,float t,float spacing,float seed){
 float pocket=n(p*.036+float2(seed,-t*.046));
 float grain=n(p*.39+float2(t*.24,seed));
 float phase=(d+t*3.45+5.4*pocket+1.25*grain+seed)/spacing;
 float r=(frac(phase+.5)-.5)*spacing;
 float width=.46+.72*grain+.34*fwidth(r);
 float crest=1-smoothstep(.08,width,abs(r));
 float tail=exp(-max(0,r)*.58)*smoothstep(-.4,.5,r)*smoothstep(.28,.8,grain);
 float mask=smoothstep(.39,.73,pocket)*smoothstep(2,9,d)*(1-smoothstep(20,41,d));
 return mask*(crest*.79+tail*.66);
}
float4 ps(V v):SV_Target{
 float2 mapUV=mul(float4(v.p,1),overlay).xy*float2(.5,-.5)+.5;
 float4 fog=visibility.SampleLevel(clampMap,mapUV,0);
 float mark=markings.SampleLevel(clampMap,mapUV,0).a;

 // Feather material inside the visibility boundary. Never extend into hidden water.
 // Mask centres: visible=101, explored=100, undiscovered=010 (RGB).
 float seen=fog.x;
 clip(seen-.001);
 float2 px=abs(ddx(mapUV))+abs(ddy(mapUV));
 float2 hStep=float2(px.x,0)*10;
 float2 vStep=float2(0,px.y)*10;
 float4 nearby=(visibility.SampleLevel(clampMap,mapUV+hStep,0)+visibility.SampleLevel(clampMap,mapUV-hStep,0)
               +visibility.SampleLevel(clampMap,mapUV+vStep,0)+visibility.SampleLevel(clampMap,mapUV-vStep,0))*.25;
 float visibleMix=smoothstep(.03,.96,seen)*smoothstep(.05,.96,nearby.x);
 float sight=smoothstep(.02,.98,.68*fog.z+.32*nearby.z);
 clip(min(min(mapUV.x,mapUV.y),min(1-mapUV.x,1-mapUV.y)));
 clip(level.x-height(v.p.xy)-.03);
 float2 p=v.p.xy;float t=eye.w;
 float2 region=fieldMap.SampleLevel(clampMap,uv(p),0).ba;
 float lake=region.x*modes.y;
 float2 juv=uv(p);
 float4 j=jets.SampleLevel(clampMap,juv,0);
 float2 axisJ=j.gb*2-1;
 float eddyJ=n(p*.13-axisJ*t*.18);
 float mixJ=saturate(j.r*(.81+.48*eddyJ))*(1-lake)*modes.w;
 float plume=max(region.y*modes.z,mixJ);
 clip(max(modes.x,lake)-.001);
 float depth=max(0,center.z-height(p));
 float dist=shore(p);
 float wide=(shore(p+float2(6,0))+shore(p-float2(6,0))+shore(p+float2(0,6))+shore(p-float2(0,6)))*.25;
 float d=lerp(dist,wide,.52);
 float2 u=float2(.8*p.x+.6*p.y,.8*p.y-.6*p.x);
 float2 a=waves.Sample(repeatMap,p/158+t*float2(.014,.007)).rg-.5;
 float2 b=waves.Sample(repeatMap,u/66+t*float2(-.012,.023)).rg-.5;
 float2 c=waves.Sample(repeatMap,p.yx/26+t*float2(.018,.022)).rg-.5;
 float2 longWave=float2(sin(.12*u.x+.07*u.y+t*.84),sin(.17*u.y-.05*p.x+t*1.07));
 float2 slope=(a*.46+float2(.8*b.x-.6*b.y,.6*b.x+.8*b.y)*.38+c.yx*.17+longWave*.024)*options.y;
 slope*=1-.69*lake;
 float3 N=normalize(float3(slope,1)),look=normalize(eye.xyz-v.p);
 float3 R=reflect(-look,N);
 float fres=.025+.52*pow(1-saturate(dot(N,look)),4);
 float patch=n(p*.029+1.2*a);
 float2 blur=float2(13,0);
 float meanDepth=max(0,center.z-.25*(height(p+blur)+height(p-blur)+height(p+blur.yx)+height(p-blur.yx)));
 float shelf=saturate(.54*smoothstep(.1,10,lerp(depth,meanDepth,.54))+.46*smoothstep(8,145,d)+.2*(patch-.5));
 float3 sea=lerp(float3(.029,.157,.199),float3(.012,.04,.092),shelf);
 sea=lerp(float3(.132,.292,.29),sea,smoothstep(0,27,d+3*(patch-.5)));
 sea*=.84+.21*patch+.14*n(p*.011)+.64*dot(slope,float2(-.61,.75));
 float light=saturate(dot(R,normalize(float3(.31,.67,.78))));
 float3 sky=lerp(float3(.6,.72,.84),float3(.12,.21,.39),saturate(R.z));
 float3 col=lerp(sea,sky,fres+.036)+options.z*(.041*pow(light,17)+.17*pow(light,145))*float3(1,.94,.82);
 float alpha=1-exp2(-depth*1.38);

 // Channel-dependent extinction through the water column.
 if(options.x>4.5){
   float path=lerp(depth,meanDepth,.23)/max(.62,look.z);
   float2 delta=float2(32+10*(patch-.5),0);
   float outer=max(0,center.z-.25*(height(p+delta)+height(p-delta)+height(p+delta.yx)+height(p-delta.yx)));
   float optical=path*(.53+.47*smoothstep(12,108,d))+.028*d;
   optical=lerp(optical,outer+.028*d,.32*smoothstep(18,65,d));
   float3 trans=exp(-float3(.48,.245,.205)*optical);
   float2 floorXY=p, floorUV=u;
   if(options.x>7.5){
     // Exaggerate wave normals slightly for the strategy camera.
     float3 waterN=normalize(float3(slope*2.4,1));
     float facing=1-saturate(dot(waterN,look));
     fres=.0204+.9796*pow(facing,5);
     if(options.x<8.5 || options.x>9.5){
       float3 ray=refract(-look,waterN,.7502);
       float2 travel=ray.xy/max(.35,-ray.z);
       float fade=smoothstep(.1,1.8,dist)*(1-smoothstep(9,17,optical));
       float2 guess=p+travel*min(depth,9)*fade;
       float hitDepth=max(0,center.z-height(guess));
       float2 hit=p+travel*min(9,lerp(depth,hitDepth,.65))*fade;
       floorXY=lerp(p,hit,smoothstep(0,.9,center.z-height(hit)));
       floorUV=float2(.8*floorXY.x+.6*floorXY.y,.8*floorXY.y-.6*floorXY.x);
     }
   }
   float3 bed=sand.Sample(repeatMap,floorXY/112).rgb*float3(1.07,.99,.81);
   float shoalJ=smoothstep(.08,.54,mixJ)*(1-smoothstep(.54,.94,mixJ));
   bed=lerp(bed,bed*float3(1.19,1.08,.94),shoalJ*(.46+.48*eddyJ));
   if(options.x>5.5){
     float2 grad=float2(height(floorXY+float2(2,0))-height(floorXY-float2(2,0)),
                        height(floorXY+float2(0,2))-height(floorXY-float2(0,2)))*.25;
     float field=.62*n(floorXY*.051)+.24*n(floorXY*.16)+.14*n(floorXY*.42);
     float reef=smoothstep(.55,.77,field+.22*length(grad))*smoothstep(.3,2,depth);
     float3 stone=rock.Sample(repeatMap,floorXY/52).rgb*float3(.54,.68,.63);
     bed=lerp(bed,stone,reef)*(.84+.31*patch)*clamp(1+dot(grad,float2(.52,-.4)),.48,1.21);
   }
   if(options.x>6.5){
     // Warped interference ridges in seabed coordinates, filtered at distance.
     float time=t*options.y;
     float2 q=floorUV*.56;
     q+=2.7*float2(n(floorXY*.13+time*.12),n(floorUV*.15-time*.16));
     float wave=sin(q.x+.79*time)+sin(q.y-.58*time)+.72*sin(dot(q,float2(.73,.86))+time);
     float w=max(.18,fwidth(wave)*.53);
     float glow=exp(-wave*wave/(w*w))*.18/w;
     if(options.x>9.5){
       // Vary focus over the seabed and let bright fragments drift apart.
       float focus=n(floorXY*.092+float2(.18,-.09)*time);
       float crossWave=sin(q.x*1.32-q.y*.49-time*.56)+sin(q.y*1.17+time*.43);
       float width=max(.25,.55*fwidth(crossWave));
       float second=exp(-crossWave*crossWave/(width*width))*.25/width;
       glow=(glow*.65+second*.32+glow*second*.8)*smoothstep(.16,.8,focus)*.84;
     }
     bed+=float3(.56,.69,.53)*glow*smoothstep(.35,1.9,depth)*options.z;
   }
   float3 body=lerp(float3(.016,.31,.29),float3(.009,.053,.133),
                    smoothstep(2,16,optical+1.4*(patch-.5)));
   if(options.x>9.5){
     float current=n(p*.008+float2(.7,.4)*patch);
     float deep=smoothstep(5,19,optical+3*(current-.5));
     float3 offshore=lerp(float3(.005,.033,.104),float3(.008,.091,.18),current);
     body=lerp(float3(.011,.265,.282),offshore,deep);
   }
   body=lerp(body,lerp(float3(.091,.276,.218),float3(.023,.141,.146),smoothstep(1,10,optical)),lake);
   float cold=smoothstep(330,1980,abs(p.y));
   body=lerp(body,body*float3(.86,.92,1.18),cold*.53);
   float green=n(p*.009+float2(.13,.52));
   body=lerp(body,lerp(float3(.045,.18,.122),float3(.017,.117,.137),green),lake*.48);
   trans*=1-.21*lake;
   float mixing=saturate(plume*(.82+.34*n(p*.055+float2(.09,-.04)*t)+.38*slope.x));
   body=lerp(body,float3(.027,.158,.147),mixing*.24);
   trans*=1-.18*mixing;
   sea=lerp(body,bed,trans)*(.92+.16*patch+.75*dot(slope,float2(-.61,.75)));
   if(options.x>7.5){
     float shallow=1-smoothstep(3,14,optical);
     sea*=lerp(float3(1,1,1),float3(.84,.76,.81),shallow);
   }
   col=lerp(sea,sky,saturate(fres+.036))+options.z*(.041*pow(light,17)+.17*pow(light,145))*float3(1,.94,.82);
   if(options.x>9.5){
     // A broad reflection under a narrower lobe from the small ripples.
     float3 fineN=normalize(float3(slope+.19*c*options.y,1));
     float sun=saturate(dot(reflect(-look,fineN),normalize(float3(.31,.67,.78))));
     float sparkle=pow(sun,370)*(.28+.72*smoothstep(.28,.76,patch));
     float3 warm=float3(1,.80,.46);
     col=lerp(sea,sky,saturate(fres+.022))+options.z*(
       float3(1,.91,.73)*(.028*pow(light,16)+.105*pow(light,105))+.69*sparkle*warm*(1-.62*lake));
   }
   alpha=smoothstep(0,.48,depth);
 }
 if(options.x>3.5){
   float foam=breaker(d,p,t,24,0)+.48*breaker(d,p,t,32,14);
   float wash=(1-smoothstep(0,3.4,dist))*smoothstep(.33,.69,n(.21*p+t*.28))*.43;
   if(options.x>9.5){
     float ripple=n(p*.22+float2(.31,-.24)*t);
     float runup=.5+.5*sin(.98*t+5*n(p*.046));
     float strand=1-smoothstep(.2,1.8+2.6*runup,dist);
     wash=strand*(.19+.62*smoothstep(.31,.8,ripple));
     foam*=.62+.57*ripple;
     float fringe=(1-smoothstep(1,9,dist))*(.36+.64*runup);
     col=lerp(col,float3(.38,.67,.59),fringe*.26);
   }
   float white=saturate(foam*(1-.94*lake)*(1-.67*plume)+wash*(1-.59*lake))*smoothstep(0,.42,depth);
   // The baked field includes every outlet. Break up the mixing front in motion.

uint idR5=localOutlet(p);
 float4 outlet=axesR5[idR5],shape=sizesR5[idR5];
 float2 deltaM=p-outlet.xy;
float alongM=dot(deltaM,outlet.zw);
float acrossM=dot(deltaM,float2(-outlet.w,outlet.z));
float widthM=max(5.,13.3*shape.x);
float spreadM=max(0.,alongM);
float curlM=n(float2(alongM*.045-t*.12,acrossM*.089));
float bendM=(curlM-.5)*(1.6+.22*spreadM)+.13*spreadM*sin(alongM*.061);
float lateralM=abs(acrossM+bendM)/(widthM+.41*spreadM);
float centerM=exp(-1.32*lateralM*lateralM);
float featherM=n(p*.123-outlet.zw*t*.14);
float mixM=(1-smoothstep(2.,49.,spreadM+14*(curlM-.5)+7*(featherM-.5)))*smoothstep(-39.,-6.,alongM);
float3 estuary=lerp(float3(.103,.252,.209),float3(.039,.163,.153),centerM);
estuary+=float3(.041,.052,.034)*(featherM-.5);
   // A spreading, meandering plume lets the wave field and seabed show through.
   float fanM=exp(-1.16*lateralM*lateralM);
   float driftM=n(float2(alongM*.068-t*.14,acrossM*.26)+curlM);
   float fadeM=smoothstep(-31.,-9.,alongM)*(1-smoothstep(-3.,64.,alongM+13*(curlM-.5)+6*(featherM-.5)));
   float discharge=(idR5>0 ? modes.z : 0)*fadeM*fanM*(.82+.18*driftM);
   white*=1-smoothstep(.035,.54,discharge);
   estuary*=1+.58*dot(slope,float2(-.54,.84));
   float3 scattered=estuary+.10*max(col-float3(.12,.25,.21),0.);
   col=lerp(col,scattered,.85*discharge);
   float fresh=smoothstep(.005,.77,mixJ);
   float3 suspension=lerp(float3(.075,.231,.194),float3(.122,.268,.213),eddyJ);
   suspension*=1+.48*dot(slope,float2(-.54,.84));
   col=lerp(col,suspension+.30*max(col-float3(.14,.29,.25),0.),.60*fresh);
   white*=1-smoothstep(.025,.47,mixJ);
   col=lerp(col,float3(.83,.91,.98),white);
   alpha=max(alpha,white);
 }

 // Composite the per-view model reflection after the bed and mouth.
 // The cleared target has zero alpha. Suppress silhouettes in explored fog.
 float4 rp=mul(float4(v.p,1),reflectionVP);
 float2 reflectedUV=rp.xy/max(rp.w,.001)*float2(.5,-.5)+.5+slope*.008;
 float2 edgeUV=min(reflectedUV,1-reflectedUV);
 float valid=step(.001,rp.w)*smoothstep(.001,.012,min(edgeUV.x,edgeUV.y));
 float4 reflectedModel=sceneReflection.SampleLevel(clampMap,saturate(reflectedUV),0);
 float modelWeight=valid*smoothstep(.96,1.,fog.z)*saturate(reflectedModel.a);
 col=lerp(col,reflectedModel.rgb,modelWeight*(.48+.36*fres));

 // Keep the material continuous while retaining the explored-area dimming.
 float luminance=dot(col,float3(.2126,.7152,.0722));
 col=lerp(lerp(col,luminance.xxx,.27)*.63,col,sight);
 return float4(col,alpha*max(modes.x,lake)*.93*visibleMix*(1-saturate(mark*2)));
}
)sunlit"
