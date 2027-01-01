R"optics(
 float3 transmission=exp(-float3(.405,.249,.212)*opticalDepth);
 float3 scatter=lerp(float3(.029,.217,.164),float3(.006,.058,.078),smoothstep(.21,.91,deep));
 float3 clearWater=lerp(lerp(body,scatter,.87),bottom,.87*transmission+.105*clear*(1-deep));
)optics"
