R"HLSL(
// The channel is above the terrain depth buffer. Approximate depth by distance
// from the lining, and use the channel UV rather than screen-space reflections.
cbuffer ChannelClock : register(b12) {
    float time, sunlit, direction, hasWaves;
    float4 viewport;
    row_major float4x4 inverseVP;
};
Texture2D smoothWave:register(t12),roughWave:register(t13);
SamplerState linearWrap:register(s0);
struct In {
    float4 pos:SV_Position;
    float4 tex:TEXCOORD0;
    float3 light:TEXCOORD1;
    float2 t2:TEXCOORD2;
    float2 t3:TEXCOORD3;
    float3 normal:NORMAL;
};
float random2(float2 p) {
    float3 h=frac(p.xyx*float3(.1031,.103,.0973));
    h+=dot(h,h.yzx+33.33);
    return frac((h.x+h.y)*h.z);
}
float noise2(float2 p) {
    float2 a=floor(p),s=frac(p);
    s=s*s*(3-2*s);
    return lerp(lerp(random2(a),random2(a+float2(1,0)),s.x),
                lerp(random2(a+float2(0,1)),random2(a+1),s.x),s.y);
}
float4 main(In i):SV_Target {
    float channel=abs(direction);
    float2 uv=i.tex.xy;
    float2 sheet=(uv-float2(.51196,.76196))*(2048./463.);
    bool receiving=channel<.5 && uv.x>1.5;
    float2 local=float2(uv.x-2,uv.y)*32;
    if(receiving) sheet=float2(.61,1)*(.5+local*float2(1,-1)/20.128);
    float jet=(1-channel)*step(.65,sheet.x);
    float2 pool=float2(sheet.x/.61,sheet.y);
    float2 q=lerp(pool*float2(2.5,1.4),uv,channel);
    // Sample the same world-space ripples on the pool and every approach.
    float along=q.y*direction-time*.29;
    float2 ndc=(i.pos.xy-viewport.xy)*viewport.zw+float2(-1,1);
    float4 world=mul(float4(ndc,i.pos.z,1),inverseVP);
    float2 p=abs(world.w)>1e-7 ? world.xy/world.w : q*8;
    float2 flow=float2(.62,.31);
)HLSL"
#include "../../include/c5r/landmarks/river_waves.hlsl.inc"
R"HLSL(
    float footprint=length(fwidth(p));
    float resolution=1-smoothstep(.26,1.15,footprint);
    float2 cell=mul(float2x2(.81,.59,-.59,.81),p);
    float2 finePos=cell*float2(1.85,3.45)+time*float2(-.91,.51);
    float2 ripple=float2(noise2(finePos),noise2(cell.yx*float2(2.35,1.1)+time*float2(.58,-.49)))-.5;
    float2 swells=float2(noise2(cell*.76+time*.38),noise2(p.yx*1.1-time*.49))-.5;
    float2 slope=(hasWaves>.5?.53*broad+.34*crossWave+.28*fine:.34*swells);
    slope+=ripple*.46*resolution+swells*.1;
    float c=2*noise2(cell+time*.55)-1;
    float edge=channel*smoothstep(.64,1.,abs(2*q.x-1));
    // Shallow stone lining in place of the terrain depth and coast maps.
    float2 bed=p+.49*slope;
    float grain=noise2(bed*1.23)+.42*noise2(bed*4.7)*resolution;
    float caustic=1-smoothstep(.018,.11,abs(noise2(bed*1.66+.22*time+swells)-.52));
    float3 bottom=lerp(float3(.14,.30,.235),float3(.59,.68,.435),saturate(grain*.79));
    bottom+=float3(.13,.22,.19)*caustic*resolution;
    float opticalDepth=1.74-.74*edge+.47*swells.x;
    float deep=smoothstep(2.7,11.9,opticalDepth),clear=.42;
    float3 body=float3(.041,.245,.208);
)HLSL"
#include "../../include/c5r/landmarks/river_optics.hlsl.inc"
R"HLSL(
    // Match the selected river palette in linear space before sRGB output.
    float3 classic=float3(.085,.205,.235)+.10*bottom;
    float3 water=lerp(classic,clearWater*float3(.60,.70,.80),sunlit);
    float sky=saturate(.13+dot(slope,float2(.55,-.33)))*lerp(.38,.72,resolution);
    float3 color=lerp(water,float3(.52,.76,.84),sky)*(1-.13*edge);
    // Moving, broken sun reflections. Widen and attenuate the lobe at distance.
    float3 N=normalize(float3(slope*1.65,1));
    float spec=saturate(dot(N,normalize(float3(.16,-.23,1))));
    // Broad moving patches of calm water separate the small sun flecks.
    float sparkle=smoothstep(.42,.76,noise2(cell*.42+float2(.12,-.08)*time));
    float glint=pow(spec,lerp(48,260,resolution))*(.17+.83*resolution)*lerp(.18,1.,sparkle);
    color+=float3(1,.98,.84)*lerp(.54,.39,sunlit)*lerp(.42,1.,resolution)*glint;
    if(channel>.5) {
        // Long broken glints carry the flow at map zoom even in calm water.
        float drift=noise2(float2(q.x*5.5,along*3.8)+swells);
        float highlight=smoothstep(.59,.93,drift);
        float vis=1-smoothstep(.1,.49,max(fwidth(q.y),.45*fwidth(q.x)));
        color+=float3(.064,.087,.081)*highlight*vis*(1-edge*.6);
    }
    if(receiving) {
        // Three submerged landings. The higher middle spout travels further.
        float outlet=clamp(round(local.x/6.44),-1.,1.);
        float2 d=local-float2(outlet*6.44,abs(outlet)*.88-1.44);
        float clock=time*3.65+outlet*2.07;
        d.y+=.12*sin(clock)+.055*sin(clock*1.71);
        float r=length(d*float2(.90,1.13));
        float churn=sin(d.x*7+clock)*sin(d.y*9-clock)+sin(11*r-clock*2);
        float core=1-smoothstep(.38,1.28,r+.145*churn);
        float ring=1-smoothstep(.035,.18,abs(r-.68-frac(clock*.19)*1.53));
        float spray=core*(.76+.11*churn)+ring*.29*(1-frac(clock*.19));
        color=lerp(color,float3(.67,.82,.76),saturate(spray));
    }
    float travel=sheet.y*(1.32-.30*sheet.y);
    float foam=sin(25.13274*(travel-time*.768)+1.4*c)+sin(88*sheet.x+7*sheet.y+time);
    float3 stream=lerp(float3(.12,.29,.30),float3(.69,.85,.81),
        saturate(.27+.16*foam*resolution+.52*smoothstep(.72,1,sheet.y)));
    return float4(lerp(color,stream,jet),1);
}
)HLSL"
