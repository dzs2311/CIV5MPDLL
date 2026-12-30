// Standalone C++14 regression; no renderer, game install or data assets.
#include "../../../src/extras/units/srv_river_ship_motion.h"
#include <cstdio>
#include <cstdlib>

namespace rm = srvextras::river_motion;
#define CHECK(e) do { if(!(e)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#e); std::exit(1); } } while(false)

static bool near(rm::Point a, rm::Point b) { return rm::Dist(a,b) < .001f; }
static rm::Point course(double t) { return {float(.2*t),float(-.1*t)}; }

int main()
{
	rm::Samples sparse, redraw;
	CHECK(sparse.push(0,{0,0}));
	CHECK(redraw.push(0,{0,0}));
	for(int t=1; t<=100; ++t)
	{
		const rm::Point p{float(t/10),0};
		if(t%10==0) CHECK(!sparse.push(t,p));
		CHECK(!redraw.push(t,p));
		CHECK(near(sparse.position(t),redraw.position(t)));
	}
	const double settled=100+rm::kDelay+rm::kHeadingWindow;
	CHECK(redraw.pending(settled-1));
	CHECK(!redraw.pending(settled+1));
	CHECK(near(redraw.position(200),{10,0}));
	float yaw=0;
	CHECK(!redraw.heading(200,yaw));

	rm::Samples motion;
	for(const int t : {0,5,13,23,35,44,54,64,73,83,93,103,113,123})
	{
		CHECK(motion.push(t,course(t))==(t==0));
		if(t<rm::kDelay+rm::kHeadingWindow) continue;
		CHECK(near(motion.position(t),course(t-rm::kDelay)));
		CHECK(motion.heading(t,yaw));
		CHECK(std::fabs(yaw-(std::atan2(-.1f,.2f)+.5f*rm::kPi))<.001f);
	}

	motion.clear();
	CHECK(motion.push(0,{0,0}));
	CHECK(!motion.push(10,{4,2}));
	const double restart=10+rm::kGap+50, ramp=restart-rm::kDelay;
	CHECK(!motion.push(restart,{8,4}));
	CHECK(near(motion.atTime(ramp),{4,2}));
	CHECK(near(motion.atTime(ramp+rm::kDelay/2),{6,3}));
	const rm::Point jump{8+rm::kDiscontinuity,4};
	CHECK(motion.push(restart+1,jump));
	CHECK(near(motion.position(restart+1),jump));
	CHECK(!motion.pending(restart+1));

	motion.clear();
	CHECK(motion.push(10,{0,0}));
	CHECK(!motion.push(20,{10,0}));
	CHECK(!motion.push(20,{8,0}));
	CHECK(near(motion.atTime(15),{4,0}));
	CHECK(motion.push(19,{8,0}));
	CHECK(near(motion.atTime(-1000),{8,0}));

	motion.clear();
	CHECK(motion.push(0,{0,0}));
	CHECK(!motion.push(10,{4,0}));
	CHECK(!motion.push(20,{4,5}));
	CHECK(!motion.push(34,{7,5}));
	rm::Point prev{};
	for(int t=-20; t<=100; ++t)
	{
		const rm::Point p=motion.position(t);
		CHECK(p.x>=0 && p.x<=7 && p.y>=0 && p.y<=5);
		CHECK(p.x+.001f>=prev.x && p.y+.001f>=prev.y);
		prev=p;
	}
	CHECK(near(prev,{7,5}));
	motion.clear();
	for(int t=0; t<160; ++t) CHECK(motion.push(t,{float(t),0})==(t==0));
	CHECK(near(motion.atTime(140.5),{140.5f,0}));
	CHECK(near(motion.atTime(200),{159,0}));

	const float turn=rm::TurnToward(0,rm::kPi,10);
	CHECK(std::fabs(turn)>.05f && std::fabs(turn)<.16f);
	CHECK(rm::TurnToward(rm::kPi-.01f,-rm::kPi+.05f,12)>rm::kPi-.01f);
	CHECK(std::fabs(rm::TurnToward(0,.4f,10))<=.053f);
	std::puts("test_river_ship_motion: PASS");
}
