#include <windows.h>

#include <charconv>
#include <cstdio>
#include <string_view>

int main(int argc, char** argv) {
    unsigned seconds = 30;
    if (argc == 2) {
        const std::string_view argument(argv[1]);
        const auto parsed = std::from_chars(argument.data(), argument.data() + argument.size(), seconds);
        if (parsed.ec != std::errc{} || parsed.ptr != argument.data() + argument.size() ||
            seconds == 0 || seconds > 300) {
            return 2;
        }
    }

    const HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, L"DBWIN_BUFFER_READY");
    if (!ready || GetLastError() == ERROR_ALREADY_EXISTS) {
        std::fputs("A debug listener is already active or its event could not be opened.\n", stderr);
        return 3;
    }
    const HANDLE data = CreateEventW(nullptr, FALSE, FALSE, L"DBWIN_DATA_READY");
    if (!data || GetLastError() == ERROR_ALREADY_EXISTS) return 3;
    const HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                              0, 4096, L"DBWIN_BUFFER");
    if (!mapping || GetLastError() == ERROR_ALREADY_EXISTS) return 3;
    struct Buffer { DWORD pid; char message[4096 - sizeof(DWORD)]; };
    const auto buffer = static_cast<const Buffer*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 4096));
    if (!buffer) return 3;

    std::puts("Listening for Win11Glass Dock messages");
    std::fflush(stdout);
    const auto deadline = GetTickCount64() + seconds * 1000ULL;
    while (GetTickCount64() < deadline) {
        SetEvent(ready);
        if (WaitForSingleObject(data, 250) == WAIT_OBJECT_0) {
            const std::string_view message(buffer->message, strnlen(buffer->message, sizeof(buffer->message)));
            if (message.find("[WH]") != std::string_view::npos &&
                message.find("win11glass-dock") != std::string_view::npos) {
                std::printf("%lu %.*s\n", buffer->pid, static_cast<int>(message.size()), message.data());
                std::fflush(stdout);
            }
        }
    }
    UnmapViewOfFile(buffer);
    CloseHandle(mapping);
    CloseHandle(data);
    CloseHandle(ready);
}
