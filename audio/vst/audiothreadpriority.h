// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <avrt.h>

namespace Ms { namespace VstHost {
// Construct and release on the audio worker itself. Offline work uses its old priority.
class AudioThreadPriority {
  HMODULE library=LoadLibraryExW(L"avrt.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
  using Register=decltype(&AvSetMmThreadCharacteristicsW);
  using Prioritize=decltype(&AvSetMmThreadPriority);
  using Revert=decltype(&AvRevertMmThreadCharacteristics);
  Register registerTask=library?reinterpret_cast<Register>(GetProcAddress(library,"AvSetMmThreadCharacteristicsW")):nullptr;
  Prioritize prioritize=library?reinterpret_cast<Prioritize>(GetProcAddress(library,"AvSetMmThreadPriority")):nullptr;
  Revert revert=library?reinterpret_cast<Revert>(GetProcAddress(library,"AvRevertMmThreadCharacteristics")):nullptr;
  HANDLE task=nullptr;
  int oldPriority=GetThreadPriority(GetCurrentThread());
  bool fallback=false;
public:
  AudioThreadPriority()=default;
  AudioThreadPriority(const AudioThreadPriority&)=delete;
  AudioThreadPriority& operator=(const AudioThreadPriority&)=delete;
  ~AudioThreadPriority() { setRealtime(false);if(library)FreeLibrary(library); }
  void setRealtime(bool enabled) {
    if(enabled) {
      if(task||fallback)return;
      DWORD index=0;
      if(registerTask&&revert)task=registerTask(L"Pro Audio",&index);
      if(task) { if(prioritize)prioritize(task,AVRT_PRIORITY_HIGH); }
      else fallback=SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_HIGHEST)!=0;
    } else {
      if(task){revert(task);task=nullptr;}
      if(fallback){SetThreadPriority(GetCurrentThread(),oldPriority);fallback=false;}
    }
  }
  int mode() const { return task?2:fallback?1:0; }
};
}}
