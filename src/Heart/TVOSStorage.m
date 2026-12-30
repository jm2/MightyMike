// tvOS-only persistent storage bridge. See userdatabackup.h.

#import <Foundation/Foundation.h>
#include "TVOSStorage.h"

static NSString* const kUserDataKey = @"MightyMikeUserDataFiles";

static NSMutableDictionary* CopyStore(void)
{
	NSDictionary* dict = [[NSUserDefaults standardUserDefaults] dictionaryForKey:kUserDataKey];
	return dict ? [dict mutableCopy] : [NSMutableDictionary dictionary];
}

bool TVOS_StoreBlob(const char* key, const void* data, long length)
{
	if (!key || length < 0 || (!data && length != 0))
		return false;

	@autoreleasepool
	{
		NSString* nsKey = [NSString stringWithUTF8String:key];
		if (!nsKey)
			return false;

		NSMutableDictionary* store = CopyStore();
		store[nsKey] = [NSData dataWithBytes:data length:(NSUInteger) length];
		[[NSUserDefaults standardUserDefaults] setObject:store forKey:kUserDataKey];
		return true;
	}
}

void TVOS_RemoveBlob(const char* key)
{
	if (!key)
		return;

	@autoreleasepool
	{
		NSString* nsKey = [NSString stringWithUTF8String:key];
		if (!nsKey)
			return;

		NSMutableDictionary* store = CopyStore();
		if (store[nsKey])
		{
			[store removeObjectForKey:nsKey];
			[[NSUserDefaults standardUserDefaults] setObject:store forKey:kUserDataKey];
		}
	}
}

void TVOS_ForEachBlob(void (*callback)(const char* key, const void* data, long length, void* userdata), void* userdata)
{
	if (!callback)
		return;

	@autoreleasepool
	{
		NSDictionary* dict = [[NSUserDefaults standardUserDefaults] dictionaryForKey:kUserDataKey];
		for (NSString* key in dict)
		{
			id value = dict[key];
			if (![value isKindOfClass:[NSData class]])
				continue;
			NSData* data = (NSData*) value;
			callback(key.UTF8String, data.bytes, (long) data.length, userdata);
		}
	}
}
