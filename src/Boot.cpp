// MIGHTY MIKE ENTRY POINT
// (C) 2025 Iliyas Jorio
// This file is part of Mighty Mike. https://github.com/jorio/mightymike

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "Pomme.h"
#include "PommeFiles.h"
#include "PommeInit.h"

#if defined(__ANDROID__)
#include "assetextract.h"
#endif

extern "C"
{
	#include "externs.h"
	#include "renderdrivers.h"
	#include "framebufferfilter.h"
	#include "version.h"

	SDL_Window* gSDLWindow = nullptr;
	FSSpec gDataSpec;
	Boolean gPrefsFolderOverride = false;
	int gSmokeTestFrames = 0;
	Boolean gSmokeTestTouchOverlay = false;

	void GameMain(void);
}

#if defined(__ANDROID__)
// Where the APK's assets are unpacked. This must NOT be the root of internal storage:
// SDL resolves a relative path like "Data/foo" against internal storage before it looks
// in the APK, so files unpacked to <internal>/Data would shadow the APK's own copies and
// an app update could never refresh them.
static fs::path GetAndroidAssetRoot(void)
{
	char* prefPath = SDL_GetPrefPath("Pangea Software", GAME_NAME);
	if (!prefPath)
		throw std::runtime_error("Couldn't locate Android asset storage.");
	fs::path internalStorage(prefPath);
	SDL_free(prefPath);

	// Builds that unpacked straight into <internal>/Data left a tree that would shadow
	// the APK: remove it (only if our extraction marker says we created it).
	std::error_code ec;
	if (fs::exists(internalStorage / "Data" / ".asset-content", ec))
		fs::remove_all(internalStorage / "Data", ec);

	return AndroidAssetExtractionRoot(internalStorage);
}
#endif

#if defined(__TVOS__)
// tvOS apps may only write to their (purgeable) Caches folder, which SDL_GetPrefPath
// points to. Durable copies of the player's files live in NSUserDefaults (see userdatabackup.h).
static void SetUpTVOSPrefsFolder(void)
{
	char* prefPath = SDL_GetPrefPath("Pangea Software", GAME_NAME);
	if (!prefPath)
		return;

	fs::path folder(prefPath);
	SDL_free(prefPath);

	std::error_code ec;
	fs::create_directories(folder, ec);

	// HostPathToFSSpec gives us the spec of an item inside `folder`: its parID is the folder's dirID.
	FSSpec spec = Pomme::Files::HostPathToFSSpec(folder / "MightyMike");
	gPrefsFolderVRefNum = spec.vRefNum;
	gPrefsFolderDirID = spec.parID;
	gPrefsFolderOverride = true;
}
#endif

static fs::path FindGameData(const char* executablePath)
{
	fs::path dataPath;

	int attemptNum = 0;

#if defined(__ANDROID__)
	// The APK's assets were extracted to internal storage at boot (see ExtractAndroidAssets)
	dataPath = GetAndroidAssetRoot() / "Data";
	attemptNum = 3;		// don't look anywhere else
	goto verify;
#endif

#if !(__APPLE__)
	attemptNum++;		// skip macOS special case #0
#endif

	if (!executablePath)
		attemptNum = 2;

tryAgain:
	switch (attemptNum)
	{
		case 0:			// special case for app bundles
			dataPath = executablePath;
#if defined(__IOS__) || defined(__TVOS__)
			dataPath = dataPath.parent_path() / "Data";						// flat iOS/tvOS bundle
#else
			dataPath = dataPath.parent_path().parent_path() / "Resources";	// macOS bundle
#endif
			break;

		case 1:
			dataPath = executablePath;
			dataPath = dataPath.parent_path() / "Data";
			break;

		case 2:
			dataPath = "Data";
			break;

		default:
			throw std::runtime_error("Couldn't find the Data folder.");
	}

#if defined(__ANDROID__)
verify:
#endif
	attemptNum++;

	dataPath = dataPath.lexically_normal();

	// Set data spec -- Lets the game know where to find its asset files
	gDataSpec = Pomme::Files::HostPathToFSSpec(dataPath / "System");

	// Use application resource file
	auto applicationSpec = Pomme::Files::HostPathToFSSpec(dataPath / "System" / "Application");
	short resFileRefNum = FSpOpenResFile(&applicationSpec, fsRdPerm);

	if (resFileRefNum == -1)
	{
		goto tryAgain;
	}

	UseResFile(resFileRefNum);

	return dataPath;
}

#if !MM_MOBILE
// Command-line flags for automated tests:
//   --smoke-test-frames N    quit cleanly after presenting N frames
//   --smoke-touch-overlay    show the on-screen touch controls from the start
static void ParseCommandLine(int argc, char** argv)
{
	for (int i = 1; i < argc; i++)
	{
		std::string arg = argv[i];

		if (arg == "--smoke-test-frames")
		{
			if (i + 1 >= argc)
				throw std::runtime_error("--smoke-test-frames requires a value");
			const char* value = argv[++i];
			char* end = nullptr;
			long frames = strtol(value, &end, 10);
			if (end == value || *end != '\0' || frames < 1 || frames > 36000)
				throw std::runtime_error(std::string("Invalid --smoke-test-frames value '") + value + "' (expected 1..36000)");
			gSmokeTestFrames = (int) frames;
		}
		else if (arg == "--smoke-touch-overlay")
		{
			gSmokeTestTouchOverlay = true;
		}
	}

	if (gSmokeTestTouchOverlay && !gSmokeTestFrames)
		throw std::runtime_error("--smoke-touch-overlay requires --smoke-test-frames");
}
#endif

static void Boot(int argc, char** argv)
{
	const char* executablePath = argc > 0 ? argv[0] : NULL;

#if !MM_MOBILE
	ParseCommandLine(argc, argv);
#endif

	SDL_SetAppMetadata(GAME_FULL_NAME, GAME_VERSION, GAME_IDENTIFIER);
#if _DEBUG
	SDL_SetLogPriorities(SDL_LOG_PRIORITY_VERBOSE);
#else
	SDL_SetLogPriorities(SDL_LOG_PRIORITY_INFO);
#endif

	// Start our "machine"
	Pomme::Init();

#if defined(__TVOS__)
	SetUpTVOSPrefsFolder();
#endif

	// Keep touch and mouse/pen input streams strictly separated so that desktop mice,
	// pens, trackpads, and synthetic touch-to-mouse events never spuriously
	// activate or dismiss the touch overlay.
	SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
	SDL_SetHint(SDL_HINT_PEN_TOUCH_EVENTS, "0");
	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");

#if MM_MOBILE
	// The game is designed for a landscape screen
	SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
	// Let the Android back button reach the game as a key press
	SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#endif

#if defined(__TVOS__)
	// The Siri Remote acts as a gamepad (menu button = back)
	SDL_SetHint(SDL_HINT_TV_REMOTE_AS_JOYSTICK, "1");
#endif

	// Initialize SDL video subsystem
	if (!SDL_Init(SDL_INIT_VIDEO))
	{
		throw std::runtime_error("Couldn't initialize SDL video subsystem.");
	}

#if GLRENDER
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
#endif // GLRENDER

	// Create window
	SDL_WindowFlags windowFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#if GLRENDER
	windowFlags |= SDL_WINDOW_OPENGL;
#endif
#if MM_MOBILE
	windowFlags |= SDL_WINDOW_FULLSCREEN;
#endif
	gSDLWindow = SDL_CreateWindow(GAME_FULL_NAME " " GAME_VERSION, VISIBLE_WIDTH, VISIBLE_HEIGHT, windowFlags);
	if (!gSDLWindow)
		throw std::runtime_error("Couldn't create SDL window.");

#if GLRENDER
	GLRender_Init();
#else
	if (!SDLRender_Init())
		throw std::runtime_error("Couldn't create SDL renderer.");
#endif // GLRENDER

#if defined(__ANDROID__)
	// Android apps can't read their assets through regular file APIs: unpack them
	// to internal storage (only when the APK's asset content has changed).
	ExtractAndroidAssets(GetAndroidAssetRoot());
#endif

	// Find path to game data folder
	fs::path dataPath = FindGameData(executablePath);

	// Init joystick subsystem
	{
		SDL_Init(SDL_INIT_GAMEPAD);
		auto gamecontrollerdbPath8 = (dataPath / "System" / "gamecontrollerdb.txt").u8string();
		if (-1 == SDL_AddGamepadMappingsFromFile((const char*)gamecontrollerdbPath8.c_str()))
		{
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, GAME_FULL_NAME, "Couldn't load gamecontrollerdb.txt!", gSDLWindow);
		}
	}
}

static void Shutdown()
{
	// Always restore the user's mouse acceleration before exiting.
	// SetMacLinearMouse(false);

	Pomme::Shutdown();

	if (gSDLWindow)
	{
		SDL_DestroyWindow(gSDLWindow);
		gSDLWindow = NULL;
	}

	SDL_Quit();
}

int main(int argc, char** argv)
{
	bool success = true;
	std::string uncaught = "";

	try
	{
		Boot(argc, argv);
		GameMain();
	}
	catch (Pomme::QuitRequest&)
	{
		// no-op, the game may throw this exception to shut us down cleanly
	}
#if !(_DEBUG)
	// In release builds, catch anything that might be thrown by GameMain
	// so we can show an error dialog to the user.
	catch (std::exception& ex)		// Last-resort catch
	{
		success = false;
		uncaught = ex.what();
	}
	catch (...)						// Last-resort catch
	{
		success = false;
		uncaught = "unknown";
	}
#endif

	Shutdown();

	if (!success)
	{
		SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Uncaught exception: %s", uncaught.c_str());
		SDL_ShowSimpleMessageBox(0, GAME_FULL_NAME, uncaught.c_str(), nullptr);
	}

	return success ? 0 : 1;
}
