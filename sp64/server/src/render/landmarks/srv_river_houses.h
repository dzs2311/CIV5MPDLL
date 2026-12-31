#pragma once
#include "c5r/landmarks/tap.h"
#include <cmath>
#include <array>
#include <iterator>
#include <cstring>
#include <algorithm>
#include <set>
#include <map>

namespace srvmodels { namespace riverhouses {
using namespace c5r::landmarks;

struct Bridge { const char* name; float edge; int defaultEra; bool ferry=false; };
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
	for(const auto& type:types) if(name==type.name) return &type;
	return nullptr;
}

struct Pose { float width; int culture, era; };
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
	std::map<std::pair<int,int>,Set> styles;
	std::set<int> resources;
	std::array<int,4> docks{{-1,-1,-1,-1}};
	std::array<int,4> boats{{-1,-1,-1,-1}};
	void selectBoat(size_t slot,int index,const ModelFile& f)
	{
		if(!f.ok || slot>=boats.size() || f.layout.form!=VertexForm::Half20 ||
		   f.layout.parts.size()!=1 || f.layout.parts.front().skinned ||
		   f.layout.parts.front().t0.empty()) return;
		boats[slot]=index;
		resources.insert(index);
	}
	void appendBoats(ModelScene& s, DrawItem item, const Pose& pose, Float4 origin,
	                 float x, float y, float stretch, const std::vector<bool>& prepared) const
	{
		int slot=(std::min)(3,pose.era);
		while(slot>=0 && (boats[slot]<0 || !prepared[boats[slot]])) --slot;
		if(slot<0) return;
		// Half20 bind-pose lengths along local Y and centre offsets, in game units.
		static const float length[]={220.f,175.f,316.f,373.f};
		static const float centerY[]={-1.1f,-11.f,-.25f,-6.8f};
		const float size=(std::min)(11.f,pose.width*.51f);
		// Ramps end at local +/-7. Leave space for the hull at both stops.
		const float crossingSize=(std::min)(size,(std::min)(9.f,stretch*8.f));
		static const float periods[]={13,12,10,9};
		item.ferryPeriod=periods[slot];
		item.ferryTravel=(std::max)(0.f,7.f*stretch-crossingSize*.5f-.15f);
		item.file=(uint32_t)boats[slot];
		item.part=0;
		item.instRow=(uint32_t)s.rows.size();
		item.instanceCount=2;
		for(bool moored : {false,true})
		{
			// One crossing along the ramp axis, one alongside the +X landing
			// on its open side (the port occupies the opposite side).
			const float scale=(moored ? size : crossingSize)/length[slot];
			const float dx=moored ? -y : x, dy=moored ? x : y;
			const float u=moored ? pose.width*.5f-size*.43f : 0.f;
			const float v=moored ? -5.f-size*.5f : 0.f;
			s.rows.push_back({dy*scale,-dx*scale,0,0});
			s.rows.push_back({dx*scale,dy*scale,0,0});
			s.rows.push_back({0,0,scale,0});
			s.rows.push_back({origin.x+u*x-v*y-dx*scale*centerY[slot],
			                  origin.y+u*y+v*x-dy*scale*centerY[slot],origin.z,origin.w});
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
		if(widths.empty()) return;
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
			const uint32_t first = parent.instRow, instances = parent.instanceCount;
			for(uint32_t k = 0; k < instances; ++k)
			{
				const uint32_t at = first + 4*k;
				auto width = widths.find(at);
				if(width == widths.end() || !seen.emplace(parent.target, at).second) continue;
				// Never inherit the preceding instance's city-block material or mesh.
				DrawItem item = parent;
				const Float4 axis = s.rows[at], origin = s.rows[at+3];
				const float len = std::sqrt(axis.x*axis.x + axis.y*axis.y);
				if(!(len > 0.0001f)) continue;
				const float x = axis.x/len, y = axis.y/len;
				// Keep houses square, even where the placer stretches the bridge.
				// Leave the central approach and the stockade's wider palisades clear.
				const Pose& pose=width->second;
				if(type->ferry) appendBoats(s,item,pose,origin,x,y,len,prepared);
				const float edge = type->edge;
				float quaySetback = 11.8f;
				int slot=(std::min)(3,pose.era);
				while(slot>=0 && (docks[slot]<0 || !prepared[docks[slot]])) --slot;
				if(slot>=0)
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
					item.instanceCount = 5;
					for(uint32_t back = 0; back < item.instanceCount; ++back)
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
	}
};
}}
