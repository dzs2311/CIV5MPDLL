R"(
cbuffer Detail : register(b11) {
    row_major float4x4 inverseVP;
    float4 viewport, params;
};
Texture2D albedo : register(t0);
Texture2D detail : register(t15);
SamplerState wrapSampler : register(s0);
#ifdef UNIT_UV
float4 main(float4 pos:SV_Position, float4 tex:TEXCOORD0, float4 second:TEXCOORD1):SV_Target {
    float2 uv=float2(tex.w,second.w);
#else
float4 main(float4 pos:SV_Position, float4 tex:TEXCOORD0):SV_Target {
    float2 uv=tex.xy;
#endif
#ifdef NATIVE_UNIT
    // Native TEXCOORD1.xyz is world position minus the eye, identical derivatives.
    float3 p=second.xyz;
#else
    float2 ndc=(pos.xy-viewport.xy)*viewport.zw+float2(-1,1);
    float4 h=mul(float4(ndc,pos.z*params.z+params.w,1),inverseVP);
    float3 p=h.xyz/h.w;
#endif
    float3 dx=ddx(p), dy=ddy(p);
    float2 u=ddx(uv), v=ddy(uv);
    float det=u.x*v.y-u.y*v.x;
    float2 xy=detail.Sample(wrapSampler,uv).rg*2-1;
    // TBN from the deformed surface, including mirrored UV islands.
    float3 t=dx*v.y-dy*u.y, b=dy*u.x-dx*v.x;
    float3 face=cross(dy,dx);
    if(abs(det)<1e-12 || dot(face,face)<1e-20 || dot(t,t)<1e-20 || dot(b,b)<1e-20)
        return float4(.5,.5,.5,1); // DEST_COLOR + SRC_COLOR multiplies by twice the source.
    float3 n=normalize(face);
    t=normalize(t)*sign(det);
    b=normalize(cross(n,t))*sign(dot(cross(n,t),b)*det);
    xy*=float2(params.x,params.x*params.y);
    float3 perturbed=normalize(t*xy.x+b*xy.y+n*sqrt(max(.001,1-dot(xy,xy))));
    float3 light=normalize(float3(-.45,.4,.8));
    float delta=saturate(dot(perturbed,light))-saturate(dot(n,light));
#ifndef UNIT_UV
    // Retain small recessed details as the diffuse mip chain averages them out.
    // Compare at two scales, so broad changes of stone colour stay untouched.
    float3 weights=float3(.2126,.7152,.0722);
    float fine=dot(albedo.SampleBias(wrapSampler,uv,-.7).rgb,weights);
    float broad=dot(albedo.SampleBias(wrapSampler,uv,1.25).rgb,weights);
    float groove=saturate((broad-fine)/max(broad,.12));
    delta-=.65*groove*saturate(length(xy)*10);
#endif
    // A flat normal must leave the stock lighting and team colour untouched.
    return float4((.5+clamp(.275*delta,-.16,.16)).xxx,1);
}
)"
