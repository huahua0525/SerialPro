#define _WIN32_WINNT 0x0A00
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <objbase.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <memory>
#include <vector>
#include <type_traits>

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
        // Only this launcher owns the job. If it dies, its serial worker cannot be orphaned.
        std::unique_ptr<void,decltype(&CloseHandle)> job(CreateJobObjectW(nullptr,nullptr),CloseHandle);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags =
            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
        if (!job || !SetInformationJobObject(job.get(),JobObjectExtendedLimitInformation,&limits,sizeof(limits)))
            throw std::runtime_error("Cannot create SerialPro process group");

        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr,1,0,&size);
        std::vector<unsigned char> storage(size);
        auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(list,1,0,&size))
            throw std::runtime_error("Cannot initialize SerialPro process attributes");
        std::unique_ptr<std::remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>,decltype(&DeleteProcThreadAttributeList)>
            attributes(list,DeleteProcThreadAttributeList);
        HANDLE group = job.get();
        if (!UpdateProcThreadAttribute(list,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,&group,sizeof(group),nullptr,nullptr))
            throw std::runtime_error("Cannot attach SerialPro process group");

        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
        startup.StartupInfo.wShowWindow = show;
        startup.lpAttributeList = attributes.get();
        PROCESS_INFORMATION child{};
        auto app = directory / L"SerialPro.exe";
        if (!CreateProcessW(app.c_str(), nullptr, nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT,
                            nullptr, directory.c_str(), &startup.StartupInfo, &child))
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
