// DriverForge — I/O manager simulado (compartido entre kapi.cpp e io.cpp)
#pragma once
#include "interp.h"
namespace df {
struct DispatchResult { u32 status = 0; bool ok = false; int completions = 0; bool pending = false, markedPending = false, hung = false, bsod = false, codeError = false; u8 irqlAfter = 0; };
DispatchResult CallDispatch(World& w, Drv& d, Proc& p, u64 dev, u64 irp, int mj);
Drv* DriverOfDevice(World& w, u64 dev);
std::shared_ptr<Unit> ParseDriver(World& w, Drv& d);
bool KernelCall(World& w, Drv& d, Proc& p, const std::wstring& fn, std::vector<Value> args, Value& ret, bool systemThread, std::wstring* error);
void ScriptStepAll(World& w, Proc& p);
void CompletePendingUnload(World& w, Drv& d);
void CloseHandleInternal(World& w, Proc& p, u64 h, bool byExit);
extern const wchar_t* kDefaultDeviceSddl;
}
