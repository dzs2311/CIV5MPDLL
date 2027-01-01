// Run the x64 build with the x86 build's path as its only argument.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../common/shell_river.h"
#include <cstdio>
#define CHECK(x) do { if(!(x)) { std::printf("river wire failure %d\n",__LINE__); return 1; } } while(false)
int wmain(int argc,wchar_t** argv) {
    CHECK(argc==2);
    wchar_t name[80];
    swprintf_s(name,L"Local\\RiverWireTest_%lu",GetCurrentProcessId());
    HANDLE section=sizeof(void*)==8 ?
        CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,SP64SHELL_SECTION_BYTES,name) :
        OpenFileMappingW(FILE_MAP_ALL_ACCESS,FALSE,argv[1]);
    CHECK(section);
    auto* h=static_cast<VPShellHeader*>(MapViewOfFile(section,FILE_MAP_ALL_ACCESS,0,0,SP64SHELL_SECTION_BYTES));
    CHECK(h);
    wchar_t frameName[128];
    swprintf_s(frameName,L"%ls.Frame",sizeof(void*)==8 ? name : argv[1]);
    HANDLE fs=sizeof(void*)==8 ?
        CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,VPFRAME_SECTION_BYTES,frameName) :
        OpenFileMappingW(FILE_MAP_READ,FALSE,frameName);
    CHECK(fs);
    auto* frame=static_cast<VPFrameServer*>(MapViewOfFile(fs,sizeof(void*)==8 ? FILE_MAP_ALL_ACCESS : FILE_MAP_READ,0,0,VPFRAME_SECTION_BYTES));
    CHECK(frame);
    const auto pid=[&](){return RiverWire::serverId(h,true,frame);};
    RiverWire::Snapshot s{};
#ifdef _WIN64
        h->serverPid=123;
        CHECK(RiverWire::serverId(h,false,nullptr)==123 && !pid());
        frame->serverPid=GetCurrentProcessId();
        frame->version=VPFRAME_VERSION;
        frame->magic=VPFRAME_MAGIC;
        frame->state=VPFS_STOPPED;
        CHECK(!pid());
        frame->state=VPFS_READY;
        h->serverPid=0;
        CHECK(pid()==GetCurrentProcessId());
        wchar_t cmd[1024];
        swprintf_s(cmd,L"\"%ls\" %ls",argv[1],name);
        STARTUPINFOW start{}; start.cb=sizeof(start);
        PROCESS_INFORMATION proc{};
        CHECK(CreateProcessW(argv[1],cmd,nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&start,&proc));
        for(int i=0;i<3000 && !h->clientPid;++i) Sleep(1);
        CHECK(h->clientPid==proc.dwProcessId);
        s.grid=7; s.count=1; s.rows[0]={2,23,91,1,123.f,456.f,7.f,.5f};
        RiverWire::publish(h,pid()+1,s);
        CHECK(!RiverWire::block(h)->sequence);
        RiverWire::publish(h,pid(),s);
        CHECK(WaitForSingleObject(proc.hProcess,5000)==WAIT_OBJECT_0);
        DWORD code=1; CHECK(GetExitCodeProcess(proc.hProcess,&code) && !code);
        CloseHandle(proc.hThread); CloseHandle(proc.hProcess);
        std::puts("river wire x64 -> x86 PASS");
#else
        CHECK(!RiverWire::snapshot(h,pid(),7,s));
        h->clientPid=GetCurrentProcessId();
        for(int i=0;i<3000 && !RiverWire::snapshot(h,pid(),7,s);++i) Sleep(1);
        CHECK(!h->serverPid && pid()!=0 && s.server==pid());
        CHECK(!RiverWire::snapshot(h,pid()+1,7,s));
        CHECK(s.count==1 && s.rows[0].owner==2 && s.rows[0].id==23 && s.rows[0].yaw==.5f);
        CHECK(!RiverWire::snapshot(h,pid(),8,s));
        auto b=RiverWire::block(h);
        InterlockedIncrement(&b->sequence);
        CHECK(!RiverWire::snapshot(h,pid(),7,s));
        InterlockedIncrement(&b->sequence);
        b->data.tick=GetTickCount()-501;
        CHECK(!RiverWire::snapshot(h,pid(),7,s));
        b->data.tick=GetTickCount(); b->data.count=RiverWire::capacity+1;
        CHECK(!RiverWire::snapshot(h,pid(),7,s));
#endif
    UnmapViewOfFile(frame); CloseHandle(fs);
    UnmapViewOfFile(h); CloseHandle(section);
    return 0;
}
