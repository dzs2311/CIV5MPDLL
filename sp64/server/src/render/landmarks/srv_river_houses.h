#pragma once
#include "c5r/landmarks/tap.h"
#include <cmath>
#include <DirectXPackedVector.h>
#include <array>
#include <iterator>
#include <cstring>
#include <algorithm>
#include <set>
#include <map>

namespace srvmodels { namespace riverhouses {
using namespace c5r::landmarks;

struct Bridge { const char* name; float edge; int defaultEra; bool ferry=false; };
inline int crossingState(const std::string& name)
{
    const auto split=name.rfind('_');
    if(split!=std::string::npos) {
        if(name.compare(split,std::string::npos,"_work.gr2")==0) return 1;
        if(name.compare(split,std::string::npos,"_ruin.gr2")==0) return 3;
    }
    return 2;
}
inline const Bridge* bridge(const std::string& name)
{
	// Local half-width including towers, cables and abutments, plus clearance.
	static const Bridge types[] = {
		{"spgr_ferry.gr2",4.f,0,true},
		{"spgr_timber.gr2",6.5f,0}, {"spgr_stockade.gr2",13.5f,0},
		{"spgr_stone.gr2",11.f,1}, {"spgr_fort.gr2",10.f,1},
		{"spgr_rail.gr2",10.f,2}, {"spgr_armouredrail.gr2",10.7f,2},
		{"spgr_cablestayed.gr2",9.f,3}, {"spgr_bunker.gr2",15.5f,3}
	};
	if(crossingState(name)!=2) return bridge(name.substr(0,name.rfind('_'))+".gr2");
    for(const auto& type:types) if(name==type.name) return &type;
	return nullptr;
}

struct Pose { float width; int culture, era; int state=2; bool visible=false; };
using Poses = std::map<uint32_t, Pose>;

struct Set
{
	int file = -1;
	std::vector<uint32_t> parts[4];
	float scale[4] = {}, cx[4] = {}, cy[4] = {};

	// Choose compact buildings by footprint, not by suffix (different for every culture).
	bool select(int index, const ModelFile& f, const FileBuffers& buffers)
	{
		if(!f.ok || f.cls != ModelClass::CityBlock) return false;
		std::map<uint32_t, std::vector<uint32_t>> meshes;
		for(uint32_t p=0; p<f.layout.parts.size(); ++p)
		{
			const auto& part = f.layout.parts[p];
			if(!part.skinned && (!part.mesh.compare(0,6,"Sparse") || !part.mesh.compare(0,5,"Small")))
				meshes[part.fileMesh].push_back(p);
		}
		std::map<uint32_t,std::array<float,4>> bounds;
		std::set<std::pair<float,uint32_t>> choices[2];
		for(const auto& m : meshes)
		{
			const auto& part = f.layout.parts[m.second.front()];
			float lo[2]={1e9f,1e9f}, hi[2]={-1e9f,-1e9f}, top=0;
			if(part.key.baseVertex<0 || (size_t)part.key.baseVertex+part.vertexCount>buffers.vertices.size()/32) continue;
			for(uint32_t j=0; j<part.vertexCount; ++j)
			{
				float p[3];
				std::memcpy(p, buffers.vertices.data()+32ull*(part.key.baseVertex+j), sizeof p);
				for(int t=0;t<2;++t){ lo[t]=(std::min)(lo[t],p[t]); hi[t]=(std::max)(hi[t],p[t]); }
				top=(std::max)(top,p[2]);
			}
			const float span=(std::max)(hi[0]-lo[0],hi[1]-lo[1]);
			if(!(span>0 && top>0)) continue;
			auto& candidates=choices[part.mesh.compare(0,6,"Sparse")==0 ? 0 : 1];
			candidates.emplace(span,m.first);
			if(candidates.size()>2) candidates.erase(std::prev(candidates.end()));
			// Save bounds by mesh until the final four have been ranked.
			bounds[m.first] = {{(lo[0]+hi[0])*.5f,(lo[1]+hi[1])*.5f,span,top}};
		}
		if(choices[0].size()!=2 || choices[1].size()!=2) return false;
		int i=0;
		for(const auto& category:choices) for(auto c:category)
		{
			const auto& b=bounds[c.second];
			parts[i]=meshes[c.second]; cx[i]=b[0]; cy[i]=b[1];
			scale[i]=(std::min)((i<2?4.7f:5.f)/b[2], 6.5f/b[3]);
			++i;
		}
		file=index;
		return true;
	}
};

struct Houses
{
	struct Shore
	{
		int file=-1;
		std::vector<uint32_t> parts;
		float cx=0,cy=0,base=0,scale=0;
	};
	Shore shore[4];
	// Native trading posts and lighthouses have different pivots and units.
	// Fit their combined rigid mesh into one reserved house footprint.
	void selectShore(int slot,int file,const ModelFile& f,const FileBuffers& buffers)
	{
		if(!f.ok || f.layout.form!=VertexForm::Half20) return;
		Shore fit;
		float lo[3]={1e9f,1e9f,1e9f},hi[3]={-1e9f,-1e9f,-1e9f};
		for(uint32_t i=0;i<f.layout.parts.size();++i)
		{
			const auto& part=f.layout.parts[i];
			if(part.skinned || part.t0.empty() || !part.vertexCount) continue;
			// Trading posts contain overlapping variants at the same pivot.
			// Lighthouses instead use two complementary meshes (rocks and tower).
			if(slot==2 && part.mesh!="buildings01") continue;
			if(slot==3 && part.mesh!="MOD_Trading_Post") continue;
			if(part.key.baseVertex<0 || size_t(part.key.baseVertex)+part.vertexCount>buffers.vertices.size()/20) return;
			for(uint32_t j=0;j<part.vertexCount;++j)
			{
				uint16_t pos[3];
				std::memcpy(pos,buffers.vertices.data()+20ull*(part.key.baseVertex+j),sizeof pos);
				for(int k=0;k<3;++k)
				{
					float v=DirectX::PackedVector::XMConvertHalfToFloat(pos[k]);
					if(!std::isfinite(v)) return;
					lo[k]=(std::min)(lo[k],v); hi[k]=(std::max)(hi[k],v);
				}
			}
			fit.parts.push_back(i);
		}
		const float span=(std::max)(hi[0]-lo[0],hi[1]-lo[1]),height=hi[2]-lo[2];
		if(!(span>0 && height>0)) return;
		fit.file=file; fit.cx=(lo[0]+hi[0])*.5f; fit.cy=(lo[1]+hi[1])*.5f; fit.base=lo[2];
		fit.scale=(std::min)(4.9f/span,(slot<2?10.f:5.f)/height);
		shore[slot]=fit;
		resources.insert(file);
	}
	std::map<std::pair<int,int>,Set> styles;
	std::set<int> resources;
	std::array<int,4> docks{{-1,-1,-1,-1}};
	std::array<int,4> boats{{-1,-1,-1,-1}};
	// The three fishing FXS rows use distinct, exactly representable GR2 scales.
	// The renderer consumes these markers before the visibility history is built.
	static int fishingState(const ModelFile& file)
	{
		if(file.gr2!="spgr_ferry.gr2") return 0;
		if(file.scale==.125f) return 1;
		if(file.scale==.25f) return 2;
		if(file.scale==.375f) return 3;
		return 0;
	}
	struct Piece { int file=-1; uint32_t part=0; float cx=0,cy=0,length=1; };
	Piece loaded, skiff, motor, net;
	void selectFishing(int index,const ModelFile& f)
	{
		if(!f.ok || f.layout.form!=VertexForm::Half20 || f.cls!=ModelClass::Unknown) return;
		for(uint32_t p=0;p<f.layout.parts.size();++p)
		{
			const auto& m=f.layout.parts[p];
			if(m.skinned || m.t0.empty()) continue;
			if(m.mesh=="Workboat_Net") net={index,p,-231.2f,44.2f,192};
			else if(m.mesh=="FISH_Fishing_Boat_IND") motor={index,p,-92.9f,48.8f,310};
			else if(m.mesh=="Model_Workboat01")
				(f.gr2=="crab.gr2"?skiff:loaded)={index,p,-93.44f,65.24f,219};
			else continue;
			resources.insert(index);
		}
	}
	void appendFishing(ModelScene& s,DrawItem parent,const Pose& pose,Float4 origin,float x,float y,
	                   int state,const std::vector<bool>& prepared) const
	{
		auto ready=[&](int file){return file>=0 && size_t(file)<prepared.size() && prepared[file];};
		const int era=(std::max)(0,(std::min)(3,pose.era));
		const float w=pose.width>0?(std::max)(8.f,pose.width):18.f, span=(std::min)(w,26.f);
		const float bank=-w*.5f;
		const int fallback=era>=2 && ready(boats[2]) ? 2 : 0;
		const Piece work={boats[fallback],0,0,fallback?-.25f:-1.1f,fallback?316.f:220.f};
		auto place=[&](Piece piece,float u,float v,float angle,float size,float z,bool drift=false,bool wreck=false)
		{
			if(!ready(piece.file)) return;
			DrawItem draw=parent;
			draw.file=uint32_t(piece.file); draw.part=piece.part;
			draw.instRow=uint32_t(s.rows.size()); draw.instanceCount=1;
			if(drift){draw.ferryTravel=span*.018f; draw.ferryPeriod=12.f;}
			const float scale=size/piece.length;
			const float dx=x*std::cos(angle)-y*std::sin(angle),dy=y*std::cos(angle)+x*std::sin(angle);
			const float roll=wreck?.88f:0.f;
			const float a=scale*std::cos(roll), b=scale*std::sin(roll);
			s.rows.push_back({dx*a,dy*a,b,0});
			s.rows.push_back({-dy*scale,dx*scale,0,0});
			s.rows.push_back({-dx*b,-dy*b,a,0});
			s.rows.push_back({origin.x+u*x-v*y-dx*a*piece.cx+dy*scale*piece.cy,
			                  origin.y+u*y+v*x-dy*a*piece.cx-dx*scale*piece.cy,
			                  origin.z+z-b*piece.cx,origin.w});
			s.items.push_back(draw);
		};
		Piece tender=era==3 || !ready(skiff.file)?work:skiff;
		if(state==2)
		{
			// Keep the right third of the channel clear. Offsets refer to hull
			// centres, not the off-centre origins of the resource GR2 files.
			Piece main=era>=2?motor:loaded;
			if(era==1 && ready(boats[1])) main={boats[1],0,0,-11.f,175.f};
			if(!ready(main.file)) main=work;
			place(main,bank+.505f*span,.10f*span,-.33f,span*(era==1?.32f:.28f),.07f,true);
			place(net,bank+.265f*span,.11f*span,0,span*(era==1?.225f:.19f),.05f);
		}
		place(tender,bank+(state==3?.08f:.16f)*span,-.17f*span,state==3?-.3f:.87f,
		      span*(era==3?.245f:.21f),state==3?-.40f:.05f,false,state==3);
		if(!(pose.width>0)) return; // No river section yet: no reliable shoreline.
		const Set* village=nullptr;
		for(auto key:{std::make_pair(pose.culture,era),std::make_pair(3,era),std::make_pair(3,0)})
		{
			auto it=styles.find(key);
			if(it!=styles.end() && ready(it->second.file)){village=&it->second;break;}
		}
		if(!village) return;
		static const float homes[][3]={{4,0,.2f},{8.7f,2.4f,-.24f},{4,-5,.1f},{4.6f,5.2f,-.33f},
		                               {9.2f,-3.1f,.52f},{9.7f,7.5f,.15f},{5.2f,-10,-.16f}};
		const int count=state==2?7:(state==1?2:3);
		for(int i=0;i<count;++i)
		{
			const int g=i%4;
			const float scale=village->scale[g]*.88f;
			const float angle=homes[i][2],cs=std::cos(angle),sn=std::sin(angle);
			const float u=bank-homes[i][0]-scale*(cs*village->cx[g]-sn*village->cy[g]);
			const float v=homes[i][1]-scale*(sn*village->cx[g]+cs*village->cy[g]);
			DrawItem draw=parent;
			draw.material=Material::Blocks;draw.file=uint32_t(village->file);
			draw.instRow=uint32_t(s.rows.size());draw.instanceCount=1;
			const float dx=(x*cs-y*sn)*scale,dy=(y*cs+x*sn)*scale;
			s.rows.push_back({dx,dy,0,0});s.rows.push_back({-dy,dx,0,0});
			s.rows.push_back({0,0,scale,0});
			s.rows.push_back({origin.x+u*x-v*y,origin.y+u*y+v*x,origin.z,origin.w});
			for(auto p:village->parts[g]){draw.part=p;s.items.push_back(draw);}
		}
	}
	void selectBoat(size_t slot,int index,const ModelFile& f)
	{
		if(!f.ok || slot>=boats.size() || f.layout.form!=VertexForm::Half20 ||
		   f.layout.parts.size()!=1 || f.layout.parts.front().skinned ||
		   f.layout.parts.front().t0.empty()) return;
		boats[slot]=index;
		resources.insert(index);
	}
	void appendBoats(ModelScene& s, DrawItem item, const Pose& pose, Float4 origin,
	                 float x, float y, float stretch, const std::vector<bool>& prepared, const Bridge& type) const
	{
		const bool crossing=type.ferry && pose.state==2;
		const bool wreck=pose.state==3;
		int slot=(std::min)(3,pose.era);
		if(!crossing && pose.state!=2) slot=slot>=2?2:0;
		while(slot>=0 && (boats[slot]<0 || !prepared[boats[slot]])) --slot;
		if(slot<0) return;
		// Half20 bind-pose lengths along local Y and centre offsets, in game units.
		static const float length[]={220.f,175.f,316.f,373.f};
		static const float centerY[]={-1.1f,-11.f,-.25f,-6.8f};
		const float size=(std::min)(pose.state==2?11.f:6.f,pose.width*.51f);
		// Ramps end at local +/-7. Leave space for the hull at both stops.
		const float crossingSize=(std::min)(size,(std::min)(9.f,stretch*8.f));
		static const float periods[]={13,12,10,9};
		item.ferryPeriod=crossing?periods[slot]:0.f;
		item.ferryTravel=crossing?(std::max)(0.f,7.f*stretch-crossingSize*.5f-.15f):0.f;
		item.file=(uint32_t)boats[slot];
		item.part=0;
		item.instRow=(uint32_t)s.rows.size();
		item.instanceCount=crossing?2:1;
		for(bool moored : {false,true})
		{
			if(!moored && !crossing) continue;
			// One crossing along the ramp axis, one alongside the +X landing
			// on its open side (the port occupies the opposite side).
			const float scale=(moored ? size : crossingSize)/length[slot];
			const float dx=moored ? -y : x, dy=moored ? x : y;
			const float u=moored ? pose.width*.5f-size*.43f : 0.f;
			const float v=moored ? -type.edge-1.f-size*.5f : 0.f;
			// A tipped workboat marks a raided landing even with smoke disabled.
			const float roll=wreck?1.05f:0.f;
			const float c=scale*std::cos(roll),sn=scale*std::sin(roll);
			s.rows.push_back({dy*c,-dx*c,sn,0});
			s.rows.push_back({dx*scale,dy*scale,0,0});
			s.rows.push_back({-dy*sn,dx*sn,c,0});
			s.rows.push_back({origin.x+u*x-v*y-dx*scale*centerY[slot],
			                  origin.y+u*y+v*x-dy*scale*centerY[slot],origin.z-(wreck?.35f:0.f),origin.w});
		}
		s.items.push_back(item);
	}
	void selectDock(size_t slot,int index,const ModelFile& f)
	{
		if(!f.ok || slot>=docks.size() || f.layout.form!=VertexForm::Half20 ||
		   f.layout.parts.size()!=1 || f.layout.parts.front().skinned) return;
		docks[slot]=index;
		resources.insert(index);
	}
	// The compositor handoff filters these with their parent. Width is recorded
	// only for poses successfully fitted to the river. Parts can share instance rows.
	void append(ModelScene& s, const std::vector<ModelFile>& files,
	            const Poses& widths, const std::vector<bool>& prepared) const
	{
		if(widths.empty() && std::none_of(s.items.begin(),s.items.end(),[&](const DrawItem& d){
			return d.file<files.size() && fishingState(files[d.file])!=0;
		})) return;
		std::set<std::pair<uint32_t,uint32_t>> seen;
		const size_t count = s.items.size();
		for(size_t i = 0; i < count; ++i)
		{
			// Keep a value copy: appending scenery may reallocate s.items.
			const DrawItem parent = s.items[i];
			if(parent.material != Material::Instanced || parent.file >= files.size()) continue;
			const auto& name = files[parent.file].gr2;
			const auto* type=bridge(name);
			if(!type) continue;
			const int fishing=fishingState(files[parent.file]);
			const uint32_t first = parent.instRow, instances = parent.instanceCount;
			for(uint32_t k = 0; k < instances; ++k)
			{
				const uint32_t at = first + 4*k;
				auto width = widths.find(at);
				if((width == widths.end() && !fishing) || !seen.emplace(parent.target, at).second) continue;
				// Never inherit the preceding instance's city-block material or mesh.
				DrawItem item = parent;
				const Float4 axis = s.rows[at], origin = s.rows[at+3];
				const float len = std::sqrt(axis.x*axis.x + axis.y*axis.y);
				if(!(len > 0.0001f)) continue;
				const float x = axis.x/len, y = axis.y/len;
				// Keep houses square, even where the placer stretches the bridge.
				// Leave the central approach and the stockade's wider palisades clear.
				const Pose pose=width==widths.end()?Pose{0,3,0}:width->second;
				if(pose.visible && (fishing?fishing:pose.state)==3)
				{
					// Use one unscaled local frame at the bank, independent of the
					// marker scale, bridge stretch and number of tapped mesh parts.
					DrawItem smoke=parent;
					smoke.riverSmokeOnly=smoke.canalSmoke=smoke.canalPillaged=true;
					smoke.instanceCount=1;
					smoke.instRow=uint32_t(s.rows.size());
					const float u=-pose.width*.5f, v=fishing?-3.f:type->edge*.5f;
					s.rows.push_back({x,y,0,0}); s.rows.push_back({-y,x,0,0});
					s.rows.push_back({0,0,1,0});
					s.rows.push_back({origin.x+x*u-y*v,origin.y+y*u+x*v,origin.z,origin.w});
					s.items.push_back(smoke);
				}
				if(fishing)
				{
					appendFishing(s,item,pose,origin,x,y,fishing,prepared);
					continue;
				}
				if(pose.width>0 && (pose.state==2 || pose.visible)) appendBoats(s,item,pose,origin,x,y,len,prepared,*type);
				const float edge = type->edge;
				float quaySetback = 11.8f;
				int slot=(std::min)(3,pose.era);
				while(slot>=0 && (docks[slot]<0 || !prepared[docks[slot]])) --slot;
				if(slot>=0 && pose.state==2)
				{
					// Native harbor footprints differ substantially. Fit +X (piers)
					// across the bank and leave at least 24% of the channel open.
					static const float depth[]={426.f,576.f,573.f,581.f};
					static const float breadth[]={441.f,442.f,437.f,698.f};
					const float scale=(std::min)(16.f/depth[slot],18.f/breadth[slot]);
					const float reach=(std::min)(scale*depth[slot]*.54f,pose.width*.38f);
					quaySetback=(std::max)(quaySetback,scale*depth[slot]-reach+2.8f);
					item.file=(uint32_t)docks[slot];
					item.material=Material::Instanced;
					item.part=0;
					item.instanceCount=2;
					item.instRow=(uint32_t)s.rows.size();
					for(int sign : {-1,1})
					{
						const float d=-sign*scale;
						const float u=sign*(pose.width*.5f+scale*depth[slot]*.5f-reach);
						const float v=sign*(edge+1.f+scale*breadth[slot]*.5f);
						s.rows.push_back({x*d,y*d,0,0});
						s.rows.push_back({-y*d,x*d,0,0});
						s.rows.push_back({0,0,scale,0});
						s.rows.push_back({origin.x+u*x-v*y,origin.y+u*y+v*x,origin.z,origin.w});
					}
					s.items.push_back(item);
				}
				const Set* chosen=nullptr;
				for(auto key:{std::make_pair(pose.culture,pose.era),std::make_pair(3,pose.era),std::make_pair(3,0)})
				{
					auto hit=styles.find(key);
					if(hit!=styles.end() && prepared[hit->second.file]) { chosen=&hit->second; break; }
				}
				if(!chosen) continue;
				item.file=(uint32_t)chosen->file;
				item.material=Material::Blocks;
				const unsigned seed = (unsigned)std::lround(origin.x) ^ ((unsigned)std::lround(origin.y)*31u);
				for(int a : {-1,1}) for(int b : {-1,1})
				{
					const int group = (a == b ? 0 : 2) + ((a > 0) ^ (int)(seed & 1u));
					item.instRow = (uint32_t)s.rows.size();
					// Two staggered rows per corner. Leave the waterside column
					// free on the quay diagonal. Batch five homes per mesh.
					item.instanceCount = pose.state==2 ? 5 : (pose.state==1 ? 1 : 2);
					// The two non-quay corners face the open water. Replace one
					// house on each bank only when the corresponding prop is ready.
					uint32_t firstHome=0;
					if(pose.state==2 && a!=b && pose.width>0 && (a<0 || pose.era>=1))
					{
						const auto& prop=shore[(a>0?0:2)+(pose.era>=2?1:0)];
						if(prop.file>=0 && size_t(prop.file)<prepared.size() && prepared[prop.file])
						{
							DrawItem landmark=parent;
							landmark.file=uint32_t(prop.file);
							landmark.instRow=uint32_t(s.rows.size());
							landmark.instanceCount=1;
							const float d=-a*prop.scale;
							const float u=a*(pose.width*.5f+6.4f)-d*prop.cx;
							const float v=b*(edge+3.f)-d*prop.cy;
							s.rows.push_back({x*d,y*d,0,0});
							s.rows.push_back({-y*d,x*d,0,0});
							s.rows.push_back({0,0,prop.scale,0});
							s.rows.push_back({origin.x+u*x-v*y,origin.y+u*y+v*x,origin.z-prop.base*prop.scale,origin.w});
							for(auto part:prop.parts){landmark.part=part; s.items.push_back(landmark);}
							firstHome=1;
							item.instRow=uint32_t(s.rows.size());
						}
					}
					item.instanceCount-=firstHome;
					for(uint32_t back = firstHome; back < item.instanceCount+firstHome; ++back)
					{
						const bool outer = back>=(a==b ? 2u : 3u);
						const int flank = outer ? -b : b;
						const bool quay = a==flank;
						const int column = outer ? (int)back-(a==b ? 2 : 3) : (int)back;
						const float setback = quay ? quaySetback : 6.4f;
						const float along = a*(pose.width*.5f+setback+column*5.1f+(outer ? .55f : 0.f));
						const float across = flank*(edge+3.f+(outer ? 5.1f : 0.f)+.28f*((column+seed)%3));
						const float scale = chosen->scale[group] * flank * (column==1 ? -.96f : 1.f);
						s.rows.push_back({x*scale,y*scale,0,0});
						s.rows.push_back({-y*scale,x*scale,0,0});
						s.rows.push_back({0,0,std::fabs(scale),0});
						s.rows.push_back({origin.x+(along-scale*chosen->cx[group])*x-(across-scale*chosen->cy[group])*y,
						                  origin.y+(along-scale*chosen->cx[group])*y+(across-scale*chosen->cy[group])*x,origin.z,origin.w});
					}
					for(uint32_t p : chosen->parts[group])
					{
						item.part = p;
						s.items.push_back(item);
					}
				}
			}
		}
		s.items.erase(std::remove_if(s.items.begin(),s.items.end(),[&](const DrawItem& d){
			return !d.riverSmokeOnly && d.file<files.size() && fishingState(files[d.file])!=0;
		}),s.items.end());
		// Split mixed batches only after placing bank scenery.
        if(std::none_of(widths.begin(),widths.end(),[](const auto& p){return p.second.state==1 || p.second.state==3;})) return;
        std::vector<DrawItem> result;
		result.reserve(s.items.size());
		for(const auto& d:s.items)
		{
			const auto* b=d.file<files.size()?bridge(files[d.file].gr2):nullptr;
			if(!b || b->ferry || crossingState(files[d.file].gr2)!=2 || d.material!=Material::Instanced || d.riverSmokeOnly)
			{
				result.push_back(d);
				continue;
			}
			// A batch can contain both finished and unfinished bridges.
			uint32_t start=0;
			auto keep=[&](uint32_t end){
				if(end<=start) return;
				auto copy=d;
				copy.instRow+=4*start;
				copy.instanceCount=end-start;
				result.push_back(copy);
			};
			for(uint32_t k=0;k<d.instanceCount;++k)
			{
				const uint32_t at=d.instRow+4*k;
				const auto pose=widths.find(at);
				if(pose==widths.end()) continue;
                if(pose->second.state!=1 && pose->second.state!=3) continue;
                keep(k);
                start=k+1;
                auto span=d;
                span.instRow=at;
                span.instanceCount=1;
                span.brokenSpan=pose->second.state==3;
                span.workSpan=pose->second.state==1;
                result.push_back(span);
			}
			keep(d.instanceCount);
		}
		s.items.swap(result);
	}
};
}}
