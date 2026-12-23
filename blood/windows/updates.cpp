// What Windows Update, winget and Scoop can update. winget cuts its table to the width of its console, so it gets a
// wide pseudo-console. Blood reads the tables.
#include "worker.h"
#include <wuapi.h>
#include <algorithm>
#include <chrono>
#include <vector>

namespace {
constexpr DWORD Patience = 120000;
enum { WindowsUpdate = 1, Winget, Scoop };
struct Source {
    bool looked = false, installed = false, checking = false, installing = false, restart = false;
    std::wstring program, error;
    long long checked = 0;
    // Records after the first: an update of Windows, or a line of a table
    std::string found;
};
std::mutex lock;
Source sources[4];

struct Handle {
    HANDLE value = nullptr;
    ~Handle() { close(); }
    void close() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); value = nullptr; }
};
struct Text {
    BSTR value = nullptr;
    ~Text() { SysFreeString(value); }
    std::wstring str() const { return value ? std::wstring(value, SysStringLen(value)) : std::wstring(); }
};
struct Failure { const wchar_t* text; };

std::wstring variable(PCWSTR name) {
    std::wstring out(32767, L'\0');
    out.resize(GetEnvironmentVariableW(name, out.data(), DWORD(out.size())));
    return out;
}
std::wstring onPath(PCWSTR name) {
    // Not SearchPath without a path: that looks in the current folder too
    const std::wstring path = variable(L"PATH");
    wchar_t out[2048];
    const DWORD n = path.empty() ? 0 : SearchPathW(path.c_str(), name, nullptr, _countof(out), out, nullptr);
    return n && n < _countof(out) ? out : L"";
}
std::wstring program(unsigned source) {
    if (source == Winget) return onPath(L"winget.exe");
    if (source != Scoop) return {};
    if (const std::wstring found = onPath(L"scoop.cmd"); !found.empty()) return found;
    std::wstring root = variable(L"SCOOP");
    if (root.empty()) root = variable(L"USERPROFILE") + L"\\scoop";
    root += L"\\shims\\scoop.cmd";
    return GetFileAttributesW(root.c_str()) == INVALID_FILE_ATTRIBUTES ? L"" : root;
}

// Text as a console shows it: without escape sequences, and with what a carriage return wrote over.
std::wstring shown(const std::string& bytes) {
    std::wstring in(bytes.size(), L'\0');
    in.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, bytes.data(), int(bytes.size()), in.data(), int(in.size()))));
    std::wstring out, line;
    size_t at = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        const wchar_t c = in[i];
        if (c == L'\x1b') {
            if (++i >= in.size()) break;
            if (in[i] == L'[') {
                while (++i < in.size() && !(in[i] >= 0x40 && in[i] <= 0x7e)) {}
            } else if (in[i] == L']') {
                while (++i < in.size() && in[i] != 7 && in[i] != L'\x1b') {}
                if (i < in.size() && in[i] == L'\x1b') ++i;
            } else if (in[i] == L'(' || in[i] == L')') ++i;
        } else if (c == L'\n') {
            out += line + L'\n';
            line.clear();
            at = 0;
        } else if (c == L'\r') at = 0;
        else {
            if (at < line.size()) line[at] = c; else line += c;
            ++at;
        }
    }
    return out + line;
}
std::string lines(const std::wstring& text) {
    yasb::Records out;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = std::min(text.find(L'\n', start), text.size());
        out.add(std::wstring_view(text).substr(start, end - start)).end();
        start = end + 1;
    }
    return out.text;
}
std::string drain(HANDLE pipe) {
    std::string out;
    char part[4096];
    DWORD got = 0;
    while (ReadFile(pipe, part, sizeof part, &got, nullptr) && got) if (out.size() < 4'000'000) out.append(part, got);
    return out;
}

std::wstring inConsole(std::wstring command) {
    Handle inRead, inWrite, outRead, outWrite;
    if (!CreatePipe(&inRead.value, &inWrite.value, nullptr, 0) || !CreatePipe(&outRead.value, &outWrite.value, nullptr, 0)) throw Failure{L"Could not run winget."};
    HPCON console = nullptr;
    if (FAILED(CreatePseudoConsole({500, 30}, inRead.value, outWrite.value, 0, &console))) throw Failure{L"Could not run winget."};
    inRead.close();
    outWrite.close();
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<BYTE> space(size);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof startup;
    // No handles, or winget writes to the bar's instead of the console
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(space.data());
    InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size);
    UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, console, sizeof console, nullptr, nullptr);
    PROCESS_INFORMATION process{};
    const bool ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &process);
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    std::string bytes;
    std::thread reader([&] { bytes = drain(outRead.value); });
    bool late = false;
    if (ok) {
        late = WaitForSingleObject(process.hProcess, Patience) != WAIT_OBJECT_0;
        if (late) TerminateProcess(process.hProcess, 1);
        CloseHandle(process.hProcess);
        CloseHandle(process.hThread);
    }
    // Ends what is still attached, and with it the reader's pipe
    ClosePseudoConsole(console);
    reader.join();
    if (!ok) throw Failure{L"Could not run winget."};
    if (late) throw Failure{L"winget took longer than 2 minutes to answer."};
    return shown(bytes);
}
// scoop.cmd starts PowerShell, so all of its processes go in one job, which can end them.
std::wstring hidden(const std::wstring& file, PCWSTR argument) {
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    Handle read, write, job, none;
    if (!CreatePipe(&read.value, &write.value, &inherit, 0)) throw Failure{L"Could not run Scoop."};
    SetHandleInformation(read.value, HANDLE_FLAG_INHERIT, 0);
    none.value = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    job.value = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    STARTUPINFOW startup{sizeof startup};
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = none.value;
    startup.hStdOutput = startup.hStdError = write.value;
    PROCESS_INFORMATION process{};
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, _countof(system));
    const std::wstring shell = std::wstring(system) + L"\\cmd.exe";
    std::wstring command = L"cmd.exe /d /s /c \"\"" + file + L"\" " + argument + L"\"";
    if (!CreateProcessW(shell.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &startup, &process))
        throw Failure{L"Could not run Scoop."};
    AssignProcessToJobObject(job.value, process.hProcess);
    ResumeThread(process.hThread);
    write.close();
    std::string bytes;
    std::thread reader([&] { bytes = drain(read.value); });
    const bool late = WaitForSingleObject(process.hProcess, Patience) != WAIT_OBJECT_0;
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    job.close();
    reader.join();
    if (late) throw Failure{L"Scoop took longer than 2 minutes to answer."};
    return shown(bytes);
}

std::string pending(bool& restart) {
    const auto must = [](HRESULT result) {
        if (FAILED(result)) throw Failure{result == DISP_E_EXCEPTION || HRESULT_FACILITY(result) == FACILITY_WINDOWSUPDATE || HRESULT_FACILITY(result) == FACILITY_WIN32
            ? L"Could not reach Windows Update. Check the internet connection." : L"Could not check Windows Update."};
    };
    const auto session = winrt::create_instance<IUpdateSession>(__uuidof(UpdateSession));
    winrt::com_ptr<IUpdateSearcher> searcher;
    must(session->CreateUpdateSearcher(searcher.put()));
    Text query{SysAllocString(L"IsInstalled=0 and IsHidden=0")};
    winrt::com_ptr<ISearchResult> result;
    must(searcher->Search(query.value, result.put()));
    winrt::com_ptr<IUpdateCollection> found;
    must(result->get_Updates(found.put()));
    LONG count = 0;
    found->get_Count(&count);
    yasb::Records out;
    for (LONG i = 0; i < count; ++i) {
        winrt::com_ptr<IUpdate> update;
        if (FAILED(found->get_Item(i, update.put()))) continue;
        winrt::com_ptr<IUpdateIdentity> identity;
        Text id, title, severity;
        if (SUCCEEDED(update->get_Identity(identity.put()))) identity->get_UpdateID(&id.value);
        update->get_Title(&title.value);
        update->get_MsrcSeverity(&severity.value);
        VARIANT_BOOL downloaded = VARIANT_FALSE;
        update->get_IsDownloaded(&downloaded);
        std::wstring kb, category;
        winrt::com_ptr<IStringCollection> articles;
        LONG n = 0;
        if (SUCCEEDED(update->get_KBArticleIDs(articles.put()))) articles->get_Count(&n);
        for (LONG a = 0; a < n; ++a) {
            Text article;
            articles->get_Item(a, &article.value);
            kb += (a ? L", KB" : L"KB") + article.str();
        }
        winrt::com_ptr<ICategoryCollection> categories;
        n = 0;
        if (SUCCEEDED(update->get_Categories(categories.put()))) categories->get_Count(&n);
        for (LONG c = 0; c < n && category.empty(); ++c) {
            winrt::com_ptr<ICategory> one;
            Text type, name;
            if (FAILED(categories->get_Item(c, one.put()))) continue;
            one->get_Type(&type.value);
            one->get_Name(&name.value);
            // The others name products
            if (type.str() == L"UpdateClassification") category = name.str();
        }
        out.add(id.str()).add(title.str()).add(category).add(kb).add(severity.str()).add(int(downloaded != VARIANT_FALSE)).end();
    }
    VARIANT_BOOL reboot = VARIANT_FALSE;
    if (const auto system = winrt::try_create_instance<ISystemInformation>(__uuidof(SystemInformation))) system->get_RebootRequired(&reboot);
    restart = reboot != VARIANT_FALSE;
    return out.text;
}

void look(unsigned source) {
    std::wstring file, error;
    std::string found;
    bool restart = false;
    {
        const std::lock_guard guard(lock);
        file = sources[source].program;
    }
    try {
        if (source == WindowsUpdate) found = pending(restart);
        else if (source == Winget) found = lines(inConsole(L"\"" + file + L"\" upgrade --include-unknown --accept-source-agreements --disable-interactivity"));
        else {
            hidden(file, L"update");
            found = lines(hidden(file, L"status"));
        }
    } catch (const Failure& failure) { error = failure.text; }
    catch (const winrt::hresult_error&) { error = L"Could not check for updates."; }
    catch (const std::exception&) { error = L"Could not check for updates."; }
    const std::lock_guard guard(lock);
    Source& s = sources[source];
    s.checking = false;
    s.error = error;
    // A failed check keeps what was found before
    if (!error.empty()) return;
    s.found = std::move(found);
    s.restart = restart;
    s.checked = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
void locate(unsigned source) {
    Source& s = sources[source];
    if (s.looked && s.installed) return;
    s.looked = true;
    s.program = program(source);
    s.installed = source == WindowsUpdate || !s.program.empty();
}
bool known(unsigned source) { return source >= WindowsUpdate && source <= Scoop; }

// One argument, the way a program's command line is split.
std::wstring argument(std::wstring_view text) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (const wchar_t c : text) {
        if (c == L'\\') { ++slashes; continue; }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L'"';
}
} // namespace

extern "C" {
// Whether one began.
unsigned yasb_updates_check(unsigned source) {
    if (!known(source)) return 0;
    {
        const std::lock_guard guard(lock);
        locate(source);
        Source& s = sources[source];
        if (!s.installed || s.checking || s.installing) return 0;
        s.checking = true;
    }
    yasb::aside([source] { look(source); });
    return 1;
}
unsigned yasb_updates(unsigned source, char* out, unsigned cap) {
    if (!known(source)) return 0;
    const std::lock_guard guard(lock);
    if (!sources[source].looked) locate(source);
    const Source& s = sources[source];
    yasb::Records r;
    r.add(int(s.installed)).add(int(s.checking)).add(int(s.installing)).add(s.error).add(s.checked).add(int(s.restart)).add(s.program).end();
    r.text += s.found;
    return yasb::give(r.text.data(), r.text.size(), out, cap);
}
// Runs a PowerShell script in a console people see, and looks for updates again once it closes.
void yasb_updates_run(unsigned source, PCWSTR script) {
    if (source != Winget && source != Scoop) return;
    {
        const std::lock_guard guard(lock);
        if (sources[source].installing || sources[source].checking) return;
        sources[source].installing = true;
    }
    yasb::aside([source, text = std::wstring(script)] {
        wchar_t system[MAX_PATH];
        GetSystemDirectoryW(system, _countof(system));
        std::wstring shell = onPath(L"pwsh.exe");
        if (shell.empty()) shell = std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
        std::wstring command = argument(shell) + L" -NoLogo -NoProfile -Command " + argument(text);
        STARTUPINFOW startup{sizeof startup};
        PROCESS_INFORMATION process{};
        const bool ok = CreateProcessW(shell.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr, &startup, &process);
        if (ok) {
            WaitForSingleObject(process.hProcess, INFINITE);
            CloseHandle(process.hProcess);
            CloseHandle(process.hThread);
        }
        {
            const std::lock_guard guard(lock);
            sources[source].installing = false;
            if (!ok) sources[source].error = L"Could not open a terminal to update in.";
        }
        if (ok) yasb_updates_check(source);
    });
}
}
