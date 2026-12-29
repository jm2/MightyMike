// Mirror the player's files into durable storage on platforms whose
// app-writable folder is purgeable (tvOS). See userdatabackup.h.

#include "myglobals.h"
#include "externs.h"
#include "userdatabackup.h"

#if MM_USE_TVOS_STORAGE

#include "TVOSStorage.h"

#define kMaxUserDataFileSize (512 * 1024)

void BackupUserDataFile(const char* path)
{
	FSSpec spec;
	short refNum = 0;
	long size = 0;

	if (noErr != FSMakeFSSpec(gPrefsFolderVRefNum, gPrefsFolderDirID, path, &spec)
		|| noErr != FSpOpenDF(&spec, fsRdPerm, &refNum))
	{
		return;
	}

	if (noErr != GetEOF(refNum, &size) || size < 0 || size > kMaxUserDataFileSize)
	{
		FSClose(refNum);
		return;
	}

	Ptr buffer = NewPtr(size > 0 ? size : 1);
	long count = size;
	OSErr err = FSRead(refNum, &count, buffer);
	FSClose(refNum);

	if (err == noErr && count == size)
	{
		if (!TVOS_StoreBlob(path, buffer, size))
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Couldn't back up '%s' to user defaults", path);
	}

	DisposePtr(buffer);
}

void ForgetUserDataFile(const char* path)
{
	TVOS_RemoveBlob(path);
}

static void RestoreOne(const char* path, const void* data, long length, void* userdata)
{
	(void) userdata;

	// Only accept paths inside our own subfolder
	if (!path || SDL_strncmp(path, ":MightyMike:", 12) != 0 || SDL_strstr(path, "::"))
		return;

	FSSpec spec;
	OSErr err = FSMakeFSSpec(gPrefsFolderVRefNum, gPrefsFolderDirID, path, &spec);
	if (err == noErr)
		return;			// the file survived; it's at least as recent as the backup

	if (err != fnfErr)
		return;

	if (noErr != FSpCreate(&spec, 'MMik', 'data', smSystemScript))
		return;

	short refNum = 0;
	if (noErr != FSpOpenDF(&spec, fsWrPerm, &refNum))
	{
		FSpDelete(&spec);		// an empty file would block every later restore attempt
		return;
	}

	long count = length;
	err = FSWrite(refNum, &count, (Ptr) data);
	FSClose(refNum);

	if (err != noErr || count != length)
		FSpDelete(&spec);
	else
		SDL_Log("Restored '%s' from user defaults", path);
}

void RestoreUserDataFiles(void)
{
	TVOS_ForEachBlob(RestoreOne, NULL);
}

#else

void BackupUserDataFile(const char* path) { (void) path; }
void ForgetUserDataFile(const char* path) { (void) path; }
void RestoreUserDataFiles(void) { }

#endif
