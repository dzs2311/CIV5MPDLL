#pragma once

// Optional lightweight turn profiler for headless performance tests.
// Enabled only when CIV5_TURN_PROFILE is set in the process environment; otherwise every
// Scope is a cheap no-op. Output goes to turn-profile.tsv in the process working directory.
// Nested scopes are intentional: callers subtract child totals to get exclusive time.

#include <windows.h>
#include <stdio.h>

namespace CvTurnProfile
{
	inline bool Enabled()
	{
		static int s_iEnabled = -1;
		if (s_iEnabled < 0)
		{
			char szValue[8] = { 0 };
			const DWORD nChars = GetEnvironmentVariableA("CIV5_TURN_PROFILE", szValue, sizeof(szValue));
			s_iEnabled = (nChars > 0 && szValue[0] != '0') ? 1 : 0;
		}
		return s_iEnabled == 1;
	}

	inline double NowSeconds()
	{
		LARGE_INTEGER liFrequency;
		LARGE_INTEGER liNow;
		QueryPerformanceFrequency(&liFrequency);
		QueryPerformanceCounter(&liNow);
		return (double)liNow.QuadPart / (double)liFrequency.QuadPart;
	}

	inline FILE* Output()
	{
		static FILE* s_pFile = NULL;
		static bool s_bOpened = false;
		if (!s_bOpened)
		{
			s_bOpened = true;
			s_pFile = fopen("turn-profile.tsv", "w");
			if (s_pFile != NULL)
			{
				setvbuf(s_pFile, NULL, _IOFBF, 64 * 1024);
				fputs("turn\tphase\tplayer\tseconds\n", s_pFile);
				fflush(s_pFile);
			}
		}
		return s_pFile;
	}

	class Scope
	{
	public:
		Scope(const char* szPhase, int iTurn, int iPlayer)
			: m_szPhase(szPhase), m_iTurn(iTurn), m_iPlayer(iPlayer), m_dbStart(0.0), m_bActive(false)
		{
			if (Enabled())
			{
				m_dbStart = NowSeconds();
				m_bActive = true;
			}
		}

		~Scope()
		{
			if (m_bActive)
			{
				const double dbSeconds = NowSeconds() - m_dbStart;
				FILE* pFile = Output();
				if (pFile != NULL)
				{
					fprintf(pFile, "%d\t%s\t%d\t%.6f\n", m_iTurn, m_szPhase, m_iPlayer, dbSeconds);
					// Do not flush every row: that would add tens of thousands of synchronous
					// writes to the very timings being measured. Flush occasionally for safety.
					static unsigned s_iRows = 0;
					if ((++s_iRows % 256u) == 0)
						fflush(pFile);
				}
			}
		}

	private:
		Scope(const Scope&);
		Scope& operator=(const Scope&);

		const char* m_szPhase;
		int m_iTurn;
		int m_iPlayer;
		double m_dbStart;
		bool m_bActive;
	};
}
