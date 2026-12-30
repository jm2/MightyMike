#pragma once

// Durable copies of the player's files (prefs, high scores, saved games).
//
// On tvOS, the only app-writable directory (SDL_GetPrefPath resolves to the app's Caches folder)
// is purgeable: the OS can reclaim it at any time, silently wiping the player's prefs, scores and
// saved games. Apps are expected to persist small amounts of state in NSUserDefaults instead.
//
// The game keeps reading and writing its files as usual; these hooks mirror each file into
// NSUserDefaults after it is written, and write missing files back from it at boot.
// On every other platform they do nothing.
//
// Paths are relative to the preferences folder, in Mac colon notation (":MightyMike:Prefs").

void BackupUserDataFile(const char* path);
void ForgetUserDataFile(const char* path);
void RestoreUserDataFiles(void);
