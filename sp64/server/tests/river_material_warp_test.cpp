#include "sunlit/current.h"
#include <cstdio>
int main(){
 using Microsoft::WRL::ComPtr;
 ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx;
 if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx)))return 1;
 c5r::water::Mesh m;m.stride=32;m.indexFormat=DXGI_FORMAT_R32_UINT;
 m.vb.resize(32*18);
 for(unsigned i=0;i<18;++i) memcpy(m.vb.data()+32*i,&i,4);
 unsigned ids[]={0,1,2,3,4,5,6,7,8,0,6,9,10,11,12,0,13,2,0,14,2,15,16,17};
 m.ib.resize(sizeof(ids));memcpy(m.ib.data(),ids,sizeof(ids));
 m.stems.push_back({0,3});m.thin.push_back({3,6});m.thin.push_back({6,9});
 // A main-stem edge splits in place. A mixed edge stays with the weld.
 m.splitEdges={{13,0,1},{14,0,3}};
 m.clippedStemIndices={12,15};m.canalLast=true;m.draws.resize(2);m.draws.back().startIndex=21;m.draws.back().indexCount=3;
 unsigned expected[]={0,1,2,10,11,12,0,13,2,3,4,5,6,7,8,0,6,9,0,14,2};
 for(int k=0;k<2;++k){
  sunlit::Current c;
  if(!c.init(dev.Get())||!c.upload(dev.Get(),m,k==1)){puts(c.error.c_str());return 2;}
  if(c.layer.count!=(k?12:9))return 3;
  D3D11_BUFFER_DESC d={};c.layer.vertices->GetDesc(&d);d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;d.BindFlags=0;
  ComPtr<ID3D11Buffer> copy;if(FAILED(dev->CreateBuffer(&d,nullptr,&copy)))return 4;
  ctx->CopyResource(copy.Get(),c.layer.vertices);
  D3D11_MAPPED_SUBRESOURCE data={};if(FAILED(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&data)))return 5;
  for(unsigned i=0;i<c.layer.count;++i)if(((unsigned*)data.pData)[8*i]!=expected[(k?9:0)+i])return 6;
  ctx->Unmap(copy.Get(),0);
 }
 puts("WARP OK: stem + clipped stem + split edge, stream + connector + weld, canal excluded from both");
}
