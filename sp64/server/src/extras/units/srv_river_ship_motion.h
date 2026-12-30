// Ship motion in world units and milliseconds, independent of the renderer.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace srvextras { namespace river_motion {

struct Point { float x = 0, y = 0; };
inline Point Mix(Point a, Point b, float t) { return {a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t}; }
inline float Dist(Point a, Point b) { return std::hypot(a.x-b.x, a.y-b.y); }
inline float Clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
inline float Ease(float v) { v = Clamp01(v); return v*v*(3-2*v); }

constexpr double kDelay = 20.0;
constexpr double kPositionWindow = 10.0;
constexpr double kHeadingWindow = 18.0;
constexpr double kGap = 65.0;
constexpr float kDiscontinuity = 30.0f;
constexpr float kPi = 3.14159265358979323846f;

inline float Angle(float a) { return std::remainder(a,2*kPi); }

inline float TurnToward(float yaw, float target, float dt)
{
	const float delta = Angle(target-yaw);
	const float degrees = std::fabs(delta)*180.0f/kPi;
	// Ordinary bends keep the lower cap. A substantial course reversal is
	// allowed to catch up faster, but still never snaps to the target.
	const float rate = 300.0f+600.0f*Ease((degrees-24.0f)/40.0f);
	const float cap = rate*kPi/180.0f*dt/1000.0f;
	const float step = delta*(-std::expm1(-dt/28.0f));
	return yaw + (std::fabs(delta)<0.001f ? delta : (step < -cap ? -cap : (step > cap ? cap : step)));
}

class Samples
{
public:
	void clear() { m_start = m_size = 0; }
	bool empty() const { return !m_size; }
	bool pending(double now) const { return m_size > 1 && now <= at(m_size-1).t+kDelay+kHeadingWindow; }

	// True on initialisation or a discontinuity. Never integrate the same held
	// input once per draw. An old stationary position must not create a ramp
	// from the beginning of that stop, nor a ramp across a re-root/map wrap.
	bool push(double t, Point p)
	{
		if(!empty())
		{
			const Sample last = at(m_size-1);
			if(t < last.t || Dist(p, last.p) >= kDiscontinuity)
				clear();
			else if(Dist(p, last.p) <= 0.0001f)
				return false;
			else if(t == last.t)
			{
				at(m_size-1).p = p;
				return false;
			}
			else if(t-last.t > kGap)
				append({t-kDelay, last.p});
		}
		const bool reset = empty();
		append({t, p});
		return reset;
	}

	Point atTime(double t) const
	{
		if(empty()) return {};
		for(size_t i=m_size-1; i>0; --i)
		{
			const Sample& a = at(i-1);
			const Sample& b = at(i);
			if(t >= a.t) return Mix(a.p, b.p, Clamp01(static_cast<float>((t-a.t)/(b.t-a.t))));
		}
		return at(0).p;
	}

	Point position(double now) const
	{
		const double t = now-kDelay;
		// Compact, symmetric kernel over the same polyline. It softens local
		// sample bursts without a velocity prediction or a change in route.
		return Mix(Mix(atTime(t-kPositionWindow), atTime(t+kPositionWindow), 0.5f), atTime(t), 0.5f);
	}

	bool heading(double now, float& yaw) const
	{
		const double t = now-kDelay;
		const Point a = atTime(t-kHeadingWindow), b = atTime(t+kHeadingWindow);
		if(Dist(a,b) < 0.36f) return false;
		yaw = std::atan2(b.y-a.y, b.x-a.x)+0.5f*kPi;
		return true;
	}

private:
	struct Sample { double t = 0; Point p; };
	std::array<Sample, 64> m_data{};
	size_t m_start = 0, m_size = 0;
	const Sample& at(size_t i) const { return m_data[(m_start+i)%m_data.size()]; }
	Sample& at(size_t i) { return m_data[(m_start+i)%m_data.size()]; }
	void append(Sample s)
	{
		if(m_size == m_data.size()) { m_start = (m_start+1)%m_data.size(); --m_size; }
		at(m_size++) = s;
	}
};

} } // namespace srvextras::river_motion
