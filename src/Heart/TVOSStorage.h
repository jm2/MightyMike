#pragma once

// tvOS-only persistent storage bridge (NSUserDefaults). See userdatabackup.h.
// Implemented in TVOSStorage.m (compiled only for the tvOS target).

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

bool TVOS_StoreBlob(const char* key, const void* data, long length);
void TVOS_RemoveBlob(const char* key);

// Calls `callback` once per stored blob. The data pointer is only valid during the call.
void TVOS_ForEachBlob(void (*callback)(const char* key, const void* data, long length, void* userdata), void* userdata);

#ifdef __cplusplus
}
#endif
