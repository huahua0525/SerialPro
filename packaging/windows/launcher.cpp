#define UNICODE
#define _UNICODE
#include <windows.h>
#include <objbase.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;

struct Entry {
    int id;
    const wchar_t *path;
};

static const Entry files[] = {
#include "payload.inc"
};

class Session {
public:
    Session()
    {
        GUID guid;
        wchar_t name[40];
        if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, name, 40))
            throw std::runtime_error("Cannot generate a session ID");
        directory = fs::temp_directory_path() / (std::wstring(L"SerialPro-") + name);
        if (!fs::create_directory(directory))
            throw std::runtime_error("Cannot create temporary directory");
    }

    ~Session()
    {
        std::error_code error;
        for (const auto &entry : files) {
            auto file = directory / entry.path;
            fs::remove(file, error);
            if (file.parent_path() != directory) fs::remove(file.parent_path(), error);
        }
        fs::remove(directory, error);
    }

    void unpack()
    {
        for (const auto &entry : files) {
            auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(entry.id), RT_RCDATA);
            if (!resource) throw std::runtime_error("Missing embedded file");
            auto data = LockResource(LoadResource(nullptr, resource));
            auto size = SizeofResource(nullptr, resource);
            if (!data || !size) throw std::runtime_error("Cannot read embedded file");
            auto file = directory / entry.path;
            fs::create_directories(file.parent_path());
            std::ofstream output(file, std::ios::binary);
            output.write(static_cast<const char *>(data), size);
            output.close();
            if (!output) throw std::runtime_error("Cannot write temporary files");
        }
    }

    int run(int show) const
    {
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = show;
        PROCESS_INFORMATION child{};
        auto app = directory / L"SerialPro.exe";
        if (!CreateProcessW(app.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr,
                            directory.c_str(), &startup, &child))
            throw std::runtime_error("Cannot launch SerialPro");
        CloseHandle(child.hThread);
        WaitForSingleObject(child.hProcess, INFINITE);
        DWORD result = 1;
        GetExitCodeProcess(child.hProcess, &result);
        CloseHandle(child.hProcess);
        return static_cast<int>(result);
    }

private:
    fs::path directory;
};

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int show)
{
    try {
        Session session;
        session.unpack();
        return session.run(show);
    } catch (const std::exception &error) {
        MessageBoxA(nullptr, error.what(), "SerialPro", MB_OK | MB_ICONERROR);
        return 1;
    }
}
