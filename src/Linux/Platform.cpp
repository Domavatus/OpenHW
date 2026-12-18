// Start-up, data discovery and services that Windows builds get from
// WindowsInstall.cpp, WindowsDiagnostics.cpp and WinHTTP.
#include <windows.h>
#include "WindowsDiagnostics.h"
#include "WindowsInstall.h"
#include "../Network/OnlineClient.h"
#include "OnlineBuild.h"
#include <SDL2/SDL.h>
#include <csignal>
#include <execinfo.h>
#include <filesystem>
#include <fstream>
#include <unistd.h>

extern "C" void fileHomeworldDataPathSet(char *path);
extern "C" int fileOverrideBigPathSet(char *path);
extern "C" int fileUserSettingsPathSet(char *path);

namespace fs = std::filesystem;

namespace {
// Accepts the installation root or its Data directory, in any letter case.
std::string dataDirectory(const std::string &candidate)
{
    if (candidate.empty()) return {};
    for (const char *suffix : {"", "/Data", "/Homeworld1Classic/Data"}) {
        const std::string archive = hwlinux::path((candidate + suffix + "/Homeworld.big").c_str());
        std::error_code error;
        if (fs::is_regular_file(archive, error)) return fs::absolute(archive, error).parent_path().string();
    }
    return {};
}
std::string remembered(const fs::path &config)
{
    std::ifstream file(config);
    for (std::string line; std::getline(file, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("DataDirectory=", 0) == 0) return line.substr(14);
    }
    return {};
}
void crash(int signal)
{
    void *frames[64];
    const char text[] = "\n[OpenHW] Fatal signal; backtrace follows (resolve with addr2line -e openhw).\n";
    if (write(STDERR_FILENO, text, sizeof(text) - 1) < 0) {}
    backtrace_symbols_fd(frames, backtrace(frames, 64), STDERR_FILENO);
    std::signal(signal, SIG_DFL);
    raise(signal);
}
}

extern "C" int hwWindowsInstallPrepare(void)
{
    const char *home = getenv("HOME");
    const fs::path settings = fs::path(home && *home ? home : ".") / ".homeworld";
    const fs::path config = settings / "installation.ini";
    const fs::path executable = fs::path(hwlinux::executablePath()).parent_path();
    std::error_code error;
    for (const char *directory : {"SavedGames/SinglePlayer", "SavedGames/MultiPlayer", "SavedGames/Training",
                                  "SavedGames/RecordedGames", "Logs"})
        fs::create_directories(settings / directory, error);

    const char *requested = getenv("HW_Data");
    std::string data = dataDirectory(requested ? requested : "");
    if (data.empty() && requested && *requested)
        fprintf(stderr, "[Install] HW_Data does not contain Homeworld.big: %s\n", requested);
    if (data.empty()) data = dataDirectory(remembered(config));
    for (fs::path at = executable; data.empty() && at.has_relative_path(); at = at.parent_path())
        data = dataDirectory(at.string());
    if (data.empty()) {
        MessageBoxA(nullptr, "OpenHW needs the original Homeworld 1 Classic data (Homeworld.big).\n\n"
            "Set HW_Data to the directory that contains it, for example:\n"
            "HW_Data=\"/path/to/Homeworld1Classic/Data\" ./openhw\n\n"
            "The directory is remembered for later launches.", "Homeworld data not found", MB_OK | MB_ICONERROR);
        return 0;
    }
    std::ofstream(config, std::ios::trunc) << "[OpenHW]\nDataDirectory=" << data << '\n';

    std::string overrides = executable.string(), user = settings.string();
    fileHomeworldDataPathSet(data.data());
    fileOverrideBigPathSet(overrides.data());
    fileUserSettingsPathSet(user.data());
    setenv("HW_Data", data.c_str(), 1);
    setenv("HW_CRASH_DIR", (settings / "Logs").c_str(), 0);
    fprintf(stderr, "[Install] Homeworld data: %s\n[Install] Loose-file overrides: %s\n[Install] Player data: %s\n",
        data.c_str(), overrides.c_str(), user.c_str());
    hwWindowsDiagnosticsInstall();
    return 1;
}
extern "C" int hwWindowsDiagnosticsReportOpen(void) { return 0; }

extern "C" void hwWindowsDiagnosticsInstall(void)
{
    void *warm[1];
    backtrace(warm, 1); // Loads libgcc now; the handler must not allocate.
    for (int signal : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) std::signal(signal, crash);
}
#if HW_ENABLE_DIAGNOSTICS
extern "C" int hwDiagnosticsDisabled(void) { return 0; }
#endif

// The internet lobby uses WinHTTP WebSockets. Until a Linux transport exists,
// the menu reports that plainly instead of pretending to connect.
namespace { const char *onlineStatus = "Offline"; }
extern "C" void hwOnlineFingerprint(unsigned char output[32])
{
    const char *hex = OH_BUILD_FINGERPRINT;
    for (unsigned i = 0; i < 32; ++i) {
        unsigned value = 0;
        std::sscanf(hex + i * 2, "%2x", &value);
        output[i] = static_cast<unsigned char>(value);
    }
}
extern "C" void hwOnlineConnect(const char *) { onlineStatus = "Online play is not available on Linux yet"; }
extern "C" void hwOnlineDisconnect(void) { onlineStatus = "Offline"; }
extern "C" int hwOnlineConnected(void) { return 0; }
extern "C" int hwOnlineSend(unsigned, const void *, size_t) { return 0; }
extern "C" int hwOnlineReceive(unsigned *, void *, size_t *) { return 0; }
extern "C" void hwOnlineStatus(char *text, size_t capacity) { std::snprintf(text, capacity, "%s", onlineStatus); }
extern "C" int hwOnlineProbeRequested(int, char **) { return 0; }
extern "C" int hwOnlineProbeMain(void) { return 1; }
