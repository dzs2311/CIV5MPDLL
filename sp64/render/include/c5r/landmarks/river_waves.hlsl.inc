R"wave(
 float2 shift=flow*(frac(time*.16)-.5)*7;
 float2 other=flow*(frac(time*.16+.5)-.5)*7;
 float mixPhase=abs(frac(time*.16)*2-1);
 float2 broad=lerp(smoothWave.Sample(linearWrap,(p-shift)/float2(61,33)).rg,smoothWave.Sample(linearWrap,(p-other)/float2(61,33)).rg,mixPhase)-.5;
 float2 fine=roughWave.Sample(linearWrap,p/float2(24,14)+float2(.021,.034)*time+broad*.21).rg-.5;
 float2 crossWave=roughWave.Sample(linearWrap,float2(p.x+p.y,p.y-p.x)/float2(52,32)+float2(.02,-.027)*time).rg-.5;
)wave"
