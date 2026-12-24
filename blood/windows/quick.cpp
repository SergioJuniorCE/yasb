// What Quick Launch asks of Windows. Each question gets its rows later, as nothing here may hold up the bar.
#define NOMINMAX
#include <winsock2.h> // before windows.h
#include "worker.h"
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icu.h>
#include <bcrypt.h>
#include <oleauto.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <winsqlite/winsqlite3.h>
#include <winver.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Management.Deployment.h>
#include <winrt/Windows.Storage.Streams.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <vector>
#pragma comment(lib, "bcrypt")
#pragma comment(lib, "icu")
#pragma comment(lib, "iphlpapi")
#pragma comment(lib, "runtimeobject")
#pragma comment(lib, "shlwapi")
#pragma comment(lib, "version")
#pragma comment(lib, "winsqlite3")
#pragma comment(lib, "ws2_32")

extern "C" unsigned yasb_start_apps(char*, unsigned);
namespace {
using std::string, std::wstring;
using Args = std::vector<wstring>;

struct Rows : yasb::Records {
    template<class T> Rows& add(const T& value) { Records::add(value); return *this; }
    // As it is, but for the two marks
    Rows& raw(string part) {
        for (char& c : part) if (c == '\x1f' || c == '\x1e' || c == '\0') c = ' ';
        text += part + '\x1f';
        return *this;
    }
    Rows& raw(std::wstring_view part) { return raw(yasb::utf8(part)); }
};
std::mutex lock;
std::deque<string> answers;
std::atomic<unsigned> looking = 0;

wstring wide(std::string_view text, UINT page = CP_UTF8) {
    if (text.empty()) return {};
    wstring out(size_t(MultiByteToWideChar(page, 0, text.data(), int(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(page, 0, text.data(), int(text.size()), out.data(), int(out.size()));
    return out;
}
wstring lower(wstring text) {
    if (!text.empty()) CharLowerBuffW(text.data(), DWORD(text.size()));
    return text;
}
Args split(std::wstring_view text, wchar_t at) {
    Args out;
    for (size_t from = 0;;) {
        const size_t to = text.find(at, from);
        out.emplace_back(text.substr(from, to == text.npos ? to : to - from));
        if (to == text.npos) return out;
        from = to + 1;
    }
}
wstring expanded(const wstring& path) {
    wchar_t out[4096];
    const DWORD n = ExpandEnvironmentStringsW(path.c_str(), out, _countof(out));
    return n && n <= _countof(out) ? wstring(out) : path;
}
// Milliseconds since 1970
long long when(const FILETIME& t) {
    return (long long)((ULARGE_INTEGER{{t.dwLowDateTime, t.dwHighDateTime}}.QuadPart - 116444736000000000ull) / 10000);
}
struct Handle {
    HANDLE h;
    explicit Handle(HANDLE h) : h(h) {}
    ~Handle() { if (*this) CloseHandle(h); }
    Handle(const Handle&) = delete;
    explicit operator bool() const { return h && h != INVALID_HANDLE_VALUE; }
};

// Files

const std::set<wstring> skippedFolders{
    L"windows", L"boot", L"recovery", L"perflogs", L"config.msi", L"msocache", L"documents and settings", L"system volume information",
    L"programdata", L"windows.old", L"node_modules", L"__pycache__", L".git", L".svn", L".hg", L".tox", L".nox", L".mypy_cache",
    L".pytest_cache", L".ruff_cache", L"site-packages", L"dist-packages", L".venv", L"venv", L"env", L".gradle", L".maven", L".cargo",
    L".rustup", L".cache", L".tmp", L".temp", L".vs", L".idea", L".vscode"};
const std::set<wstring> skippedFiles{
    L"pagefile.sys", L"swapfile.sys", L"hiberfil.sys", L"bootmgr", L"bootmgr.efi", L"bootnxt", L"ntldr", L"ntuser.dat", L"ntuser.dat.log",
    L"ntuser.ini", L"usrclass.dat", L"usrclass.dat.log", L"desktop.ini", L"thumbs.db"};

void addFile(Rows& r, const wstring& path, bool folder, unsigned long long size, const FILETIME& made, const FILETIME& changed) {
    r.add(path).add(int(folder)).add(size).add(when(made)).add(when(changed)).end();
}
void addFile(Rows& r, const wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (path.empty() || !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) return;
    addFile(r, path, d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY, (unsigned long long)d.nFileSizeHigh << 32 | d.nFileSizeLow, d.ftCreationTime, d.ftLastWriteTime);
}
wstring folder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    const wstring out = SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)) && path ? path : L"";
    CoTaskMemFree(path);
    return out;
}
// Breadth first from every start at once, so a near match on any drive comes before a deep one.
bool searchDisk(Rows& r, unsigned id, wstring query, unsigned most) {
    std::deque<wstring> queue;
    // "d: name" and "c:\users\ name" look in that folder only
    if (query.size() > 2 && query[1] == L':') {
        size_t gap = query.rfind(L"\\ ");
        gap = gap != query.npos ? gap + 1 : query[2] == L' ' ? 2 : query.npos;
        if (gap != query.npos) {
            const wstring at = query.substr(0, gap) + (query[gap - 1] == L'\\' ? L"" : L"\\");
            if (GetFileAttributesW(at.c_str()) != INVALID_FILE_ATTRIBUTES) { queue.push_back(at); query = query.substr(query.find_first_not_of(L' ', gap)); }
        }
    }
    if (queue.empty()) {
        for (const auto& known : {FOLDERID_Desktop, FOLDERID_Downloads, FOLDERID_Documents, FOLDERID_Pictures, FOLDERID_Videos, FOLDERID_Music})
            if (const wstring path = folder(known); !path.empty()) queue.push_back(path);
        const DWORD drives = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            const wstring drive{wchar_t(L'A' + i), L':', L'\\'};
            const UINT kind = drives >> i & 1 ? GetDriveTypeW(drive.c_str()) : DRIVE_NO_ROOT_DIR;
            if (kind == DRIVE_FIXED || kind == DRIVE_RAMDISK) queue.push_back(drive);
        }
        queue.push_back(folder(FOLDERID_Profile));
    }
    query = lower(query);
    const bool pattern = query.find_first_of(L"*?") != query.npos;
    const auto fits = [&](const wstring& name) { return pattern ? PathMatchSpecW(name.c_str(), query.c_str()) != FALSE : name.find(query) != name.npos; };
    std::set<wstring> seen;
    unsigned count = 0;
    while (!queue.empty()) {
        wstring path = queue.front();
        queue.pop_front();
        while (!path.empty() && path.back() == L'\\') path.pop_back();
        if (path.empty() || !seen.insert(lower(path)).second) continue;
        WIN32_FIND_DATAW d;
        const HANDLE find = FindFirstFileExW((path + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (find == INVALID_HANDLE_VALUE) continue;
        do {
            if (looking != id) { FindClose(find); return false; }
            const wstring name = lower(d.cFileName);
            if (name == L"." || name == L"..") continue;
            const bool inside = d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
            if (inside) {
                if (d.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM) || name[0] == L'$' || skippedFolders.contains(name)) continue;
                // Listed, but links are not followed round and round
                if (!(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) queue.push_back(path + L"\\" + d.cFileName);
            } else if (d.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM || skippedFiles.contains(name)) continue;
            if (!fits(name)) continue;
            addFile(r, path + L"\\" + d.cFileName, inside, (unsigned long long)d.nFileSizeHigh << 32 | d.nFileSizeLow, d.ftCreationTime, d.ftLastWriteTime);
            if (++count >= most) { FindClose(find); return true; }
        } while (FindNextFileW(find, &d));
        FindClose(find);
    }
    return true;
}
// voidtools' Everything, through its own library beside the bar
struct Everything {
    HMODULE dll;
    template<class F> F* get(const char* name) const { return dll ? reinterpret_cast<F*>(GetProcAddress(dll, name)) : nullptr; }
    Everything() {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(nullptr, path, _countof(path));
        PathRemoveFileSpecW(path);
        dll = LoadLibraryW((wstring(path) + L"\\ui\\Everything64.dll").c_str());
    }
    bool running() const {
        const auto version = get<DWORD()>("Everything_GetMajorVersion");
        return version && version();
    }
    static wstring program() {
        for (const auto* key : {L"SOFTWARE\\voidtools\\Everything", L"SOFTWARE\\WOW6432Node\\voidtools\\Everything"}) {
            wchar_t at[MAX_PATH];
            DWORD size = sizeof at;
            if (!RegGetValueW(HKEY_LOCAL_MACHINE, key, L"InstallFolder", RRF_RT_REG_SZ, nullptr, at, &size))
                if (const wstring exe = in(at); !exe.empty()) return exe;
        }
        for (const auto* at : {L"%SCOOP%\\apps\\everything\\current", L"%USERPROFILE%\\scoop\\apps\\everything\\current", L"%PROGRAMDATA%\\scoop\\apps\\everything\\current", L"%PROGRAMFILES%\\Everything", L"%PROGRAMFILES(X86)%\\Everything"})
            if (const wstring exe = in(expanded(at)); !exe.empty()) return exe;
        return {};
    }
    static wstring in(const wstring& at) {
        for (const auto* name : {L"\\Everything64.exe", L"\\Everything32.exe", L"\\Everything.exe"})
            if (PathFileExistsW((at + name).c_str())) return at + name;
        return {};
    }
    bool search(Rows& r, const wstring& query, unsigned most) const {
        const auto text = get<void(LPCWSTR)>("Everything_SetSearchW");
        const auto max = get<void(DWORD)>("Everything_SetMax"), flags = get<void(DWORD)>("Everything_SetRequestFlags"), sort = get<void(DWORD)>("Everything_SetSort");
        const auto ask = get<BOOL(BOOL)>("Everything_QueryW");
        const auto count = get<DWORD()>("Everything_GetNumResults");
        const auto path = get<DWORD(DWORD, LPWSTR, DWORD)>("Everything_GetResultFullPathNameW");
        if (!text || !max || !flags || !sort || !ask || !count || !path) return false;
        static std::mutex one;
        const std::lock_guard guard(one);
        text(query.c_str());
        max(most);
        flags(4);
        sort(1);
        if (!ask(TRUE)) return false;
        for (DWORD i = 0; i < count(); ++i) {
            wchar_t name[4096]{};
            path(i, name, _countof(name));
            addFile(r, name);
        }
        return true;
    }
};
const Everything& everything() { static const Everything only; return only; }

winrt::com_ptr<IDispatch> member(IDispatch* on, const wchar_t* name, WORD kind, std::vector<VARIANT> args, VARIANT* out) {
    DISPID id{};
    LPOLESTR text = const_cast<LPOLESTR>(name);
    winrt::check_hresult(on->GetIDsOfNames(IID_NULL, &text, 1, LOCALE_USER_DEFAULT, &id));
    std::reverse(args.begin(), args.end());
    DISPPARAMS params{args.data(), nullptr, UINT(args.size()), 0};
    winrt::check_hresult(on->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, kind, &params, out, nullptr, nullptr));
    winrt::com_ptr<IDispatch> made;
    if (out && out->vt == VT_DISPATCH && out->pdispVal) made.copy_from(out->pdispVal);
    return made;
}
struct Variant : VARIANT {
    Variant() { VariantInit(this); }
    explicit Variant(const wstring& text) { VariantInit(this); vt = VT_BSTR; bstrVal = SysAllocString(text.c_str()); }
    ~Variant() { VariantClear(this); }
    Variant(const Variant&) = delete;
};
// Windows' own index, through the only door it has: SQL
bool searchIndex(Rows& r, const wstring& query, unsigned most) {
    wstring safe;
    for (const wchar_t c : query) if (IsCharAlphaNumericW(c) || std::wstring_view(L" .-()*?").find(c) != std::wstring_view::npos || c == L'_') safe += c == L'*' ? L'%' : c == L'?' ? L'_' : c;
    if (safe.empty()) return true;
    if (query.find_first_of(L"*?") == query.npos) safe = L"%" + safe + L"%";
    CLSID id;
    winrt::check_hresult(CLSIDFromProgID(L"ADODB.Connection", &id));
    const auto link = winrt::create_instance<IDispatch>(id);
    Variant with(L"Provider=Search.CollatorDSO;Extended Properties='Application=Windows';"), none, found;
    member(link.get(), L"Open", DISPATCH_METHOD, {with}, &none);
    Variant sql(L"SELECT TOP " + std::to_wstring(most) + L" System.ItemPathDisplay FROM SystemIndex WHERE System.FileName LIKE '" + safe + L"' AND SCOPE='file:' ORDER BY System.Search.Rank DESC");
    const auto rows = member(link.get(), L"Execute", DISPATCH_METHOD, {sql}, &found);
    while (rows) {
        Variant end, fields, field, value, next, first;
        member(rows.get(), L"EOF", DISPATCH_PROPERTYGET, {}, &end);
        if (end.vt != VT_BOOL || end.boolVal) break;
        const auto all = member(rows.get(), L"Fields", DISPATCH_PROPERTYGET, {}, &fields);
        first.vt = VT_I4;
        first.lVal = 0;
        const auto one = member(all.get(), L"Item", DISPATCH_PROPERTYGET, {first}, &field);
        member(one.get(), L"Value", DISPATCH_PROPERTYGET, {}, &value);
        if (value.vt == VT_BSTR && value.bstrVal) addFile(r, value.bstrVal);
        member(rows.get(), L"MoveNext", DISPATCH_METHOD, {}, &next);
    }
    return true;
}
// What looked, and then the files
bool files(Rows& r, unsigned id, const Args& a) {
    const wstring& by = a.at(0);
    const unsigned most = std::clamp(_wtoi(a.at(1).c_str()), 1, 500);
    const wstring& query = a.at(2);
    if (by == L"everything" || by == L"auto") {
        const bool running = everything().running();
        if (running) {
            r.add(L"everything").end();
            if (query.empty() || everything().search(r, query, most)) return true;
            r.text.clear();
        }
        if (by == L"everything") {
            r.add(L"").add(Everything::program()).end();
            return true;
        }
    }
    if (by == L"index" || by == L"auto") {
        r.add(L"index").end();
        if (query.empty()) return true;
        const size_t before = r.text.size();
        try { if (searchIndex(r, query, most)) return true; } catch (const winrt::hresult_error&) {}
        r.text.resize(before);
        if (by == L"index") return true;
        r.text.clear();
    }
    r.add(L"disk").end();
    return query.empty() || searchDisk(r, id, query, most);
}

// Processes and ports

const std::set<wstring> kept{L"system", L"registry", L"smss.exe", L"csrss.exe", L"wininit.exe", L"services.exe", L"lsass.exe", L"winlogon.exe", L"dwm.exe", L"explorer.exe", L"svchost.exe"};
template<class F> void processes(F each) {
    const Handle all(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W p{sizeof p};
    if (all) for (BOOL ok = Process32FirstW(all.h, &p); ok; ok = Process32NextW(all.h, &p)) each(p.th32ProcessID, wstring(p.szExeFile));
}
void listProcesses(Rows& r) {
    processes([&](DWORD pid, const wstring& name) {
        if (!pid || kept.contains(lower(name))) return;
        const Handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
        PROCESS_MEMORY_COUNTERS m{sizeof m};
        const bool ok = h && GetProcessMemoryInfo(h.h, &m, sizeof m);
        r.add(pid).add(name).add((unsigned long long)(ok ? m.WorkingSetSize : 0)).end();
    });
}
// Each a process and the name it had, as Windows may since have given its number to another
void kill(Rows& r, const Args& a) {
    int count = 0;
    for (size_t i = 0; i + 1 < a.size(); i += 2) {
        const DWORD pid = wcstoul(a[i].c_str(), nullptr, 10);
        bool same = false;
        processes([&](DWORD p, const wstring& name) { same |= p == pid && name == a[i + 1]; });
        if (!same || pid == GetCurrentProcessId() || kept.contains(lower(a[i + 1]))) continue;
        const Handle h(OpenProcess(PROCESS_TERMINATE, FALSE, pid));
        if (h && TerminateProcess(h.h, 1)) ++count;
    }
    r.add(count).end();
}
wstring host(int family, const void* address) {
    wchar_t text[64]{};
    InetNtopW(family, address, text, _countof(text));
    return family == AF_INET6 ? L"[" + wstring(text) + L"]" : text;
}
void ports(Rows& r) {
    std::map<DWORD, wstring> names;
    processes([&](DWORD pid, const wstring& name) { names[pid] = name; });
    const wchar_t* states[]{L"", L"CLOSED", L"LISTENING", L"SYN_SENT", L"SYN_RECEIVED", L"ESTABLISHED", L"FIN_WAIT_1", L"FIN_WAIT_2", L"CLOSE_WAIT", L"CLOSING", L"LAST_ACK", L"TIME_WAIT", L"DELETE_TCB"};
    const auto table = [](bool tcp, ULONG family) {
        std::vector<BYTE> data(65536);
        DWORD size = DWORD(data.size());
        for (int i = 0; i < 5; ++i) {
            const DWORD e = tcp ? GetExtendedTcpTable(data.data(), &size, TRUE, family, TCP_TABLE_OWNER_PID_ALL, 0) : GetExtendedUdpTable(data.data(), &size, TRUE, family, UDP_TABLE_OWNER_PID, 0);
            if (!e) return data;
            if (e != ERROR_INSUFFICIENT_BUFFER) break;
            size += 4096;
            data.resize(size);
        }
        return std::vector<BYTE>(sizeof(DWORD));
    };
    const auto port = [](DWORD p) { return ntohs(u_short(p)); };
    const auto row = [&](const wchar_t* kind, const wstring& local, unsigned lp, const wstring& remote, unsigned rp, DWORD state, DWORD pid) {
        r.add(kind).add(local + L":" + std::to_wstring(lp)).add(lp).add(remote.empty() ? L"*:*" : remote + L":" + std::to_wstring(rp)).add(rp).add(states[state < std::size(states) ? state : 0]).add(pid).add(names[pid]).end();
    };
    const auto tcp4 = table(true, AF_INET), tcp6 = table(true, AF_INET6), udp4 = table(false, AF_INET), udp6 = table(false, AF_INET6);
    const auto* a = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(tcp4.data());
    for (DWORD i = 0; i < a->dwNumEntries; ++i) { const auto& e = a->table[i]; row(L"tcp", host(AF_INET, &e.dwLocalAddr), port(e.dwLocalPort), host(AF_INET, &e.dwRemoteAddr), e.dwState == 2 ? 0 : port(e.dwRemotePort), e.dwState, e.dwOwningPid); }
    const auto* b = reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID*>(tcp6.data());
    for (DWORD i = 0; i < b->dwNumEntries; ++i) { const auto& e = b->table[i]; row(L"tcp", host(AF_INET6, e.ucLocalAddr), port(e.dwLocalPort), host(AF_INET6, e.ucRemoteAddr), e.dwState == 2 ? 0 : port(e.dwRemotePort), e.dwState, e.dwOwningPid); }
    const auto* c = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(udp4.data());
    for (DWORD i = 0; i < c->dwNumEntries; ++i) { const auto& e = c->table[i]; row(L"udp", host(AF_INET, &e.dwLocalAddr), port(e.dwLocalPort), L"", 0, 0, e.dwOwningPid); }
    const auto* d = reinterpret_cast<const MIB_UDP6TABLE_OWNER_PID*>(udp6.data());
    for (DWORD i = 0; i < d->dwNumEntries; ++i) { const auto& e = d->table[i]; row(L"udp", host(AF_INET6, e.ucLocalAddr), port(e.dwLocalPort), L"", 0, 0, e.dwOwningPid); }
}

// The network

struct Sockets { WSADATA data{}; Sockets() { WSAStartup(MAKEWORD(2, 2), &data); } ~Sockets() { WSACleanup(); } };
void adapters(Rows& r) {
    wchar_t name[256]{};
    DWORD n = _countof(name);
    GetComputerNameExW(ComputerNameDnsHostname, name, &n);
    r.add(name).end();
    std::vector<BYTE> data(32768);
    ULONG size = ULONG(data.size());
    const auto ask = [&] { return GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(data.data()), &size); };
    ULONG e = ask();
    if (e == ERROR_BUFFER_OVERFLOW) { data.resize(size); e = ask(); }
    if (e) return;
    for (const auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(data.data()); a; a = a->Next) {
        if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        wstring v4, v6, mask, mac;
        for (const auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            const auto* at = u->Address.lpSockaddr;
            if (at->sa_family == AF_INET && v4.empty()) {
                v4 = host(AF_INET, &reinterpret_cast<const sockaddr_in*>(at)->sin_addr);
                ULONG bits = 0;
                ConvertLengthToIpv4Mask(u->OnLinkPrefixLength, &bits);
                mask = host(AF_INET, &bits);
            } else if (at->sa_family == AF_INET6 && v6.empty()) {
                v6 = host(AF_INET6, &reinterpret_cast<const sockaddr_in6*>(at)->sin6_addr);
                v6 = v6.substr(1, v6.size() - 2);
            }
        }
        for (ULONG i = 0; i < a->PhysicalAddressLength; ++i) {
            wchar_t part[4];
            swprintf_s(part, i ? L"-%02X" : L"%02X", a->PhysicalAddress[i]);
            mac += part;
        }
        if (!v4.empty() || !mac.empty()) r.add(a->FriendlyName).add(a->Description).add(v4).add(mask).add(v6).add(mac).end();
    }
}
void lookup(Rows& r, const wstring& name) {
    const Sockets sockets;
    ADDRINFOW* all = nullptr;
    if (GetAddrInfoW(name.c_str(), nullptr, nullptr, &all)) return;
    std::set<wstring> seen;
    for (const auto* i = all; i; i = i->ai_next) {
        if (i->ai_family != AF_INET && i->ai_family != AF_INET6) continue;
        const bool four = i->ai_family == AF_INET;
        const wstring text = four ? host(AF_INET, &reinterpret_cast<sockaddr_in*>(i->ai_addr)->sin_addr) : host(AF_INET6, &reinterpret_cast<sockaddr_in6*>(i->ai_addr)->sin6_addr);
        if (seen.insert(text).second) r.add(four ? 4 : 6).add(four ? text : text.substr(1, text.size() - 2)).end();
    }
    FreeAddrInfoW(all);
}

// Files' contents, other programs and the clipboard

constexpr size_t MOST = 16 << 20;
void readFile(Rows& r, const wstring& path) {
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in) return;
    string text;
    char part[65536];
    while (text.size() < MOST && (in.read(part, sizeof part) || in.gcount())) text.append(part, size_t(in.gcount()));
    if (text.starts_with("\xef\xbb\xbf")) text.erase(0, 3);
    if (text.size() < MOST) r.raw(std::move(text)).end();
}
void listFolder(Rows& r, const wstring& path) {
    WIN32_FIND_DATAW d;
    const HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &d);
    if (find == INVALID_HANDLE_VALUE) return;
    do if (wcscmp(d.cFileName, L".") && wcscmp(d.cFileName, L"..")) r.add(d.cFileName).add(int((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)).add(when(d.ftLastWriteTime)).end();
    while (FindNextFileW(find, &d));
    FindClose(find);
}
// Rows of an SQLite file, from a copy, as its program may hold it.
void query(Rows& r, const wstring& path, const wstring& sql) {
    wchar_t temp[MAX_PATH], copy[MAX_PATH];
    if (!GetTempPathW(_countof(temp), temp) || !GetTempFileNameW(temp, L"ysb", 0, copy)) return;
    const wstring at = copy;
    if (CopyFileW(path.c_str(), copy, FALSE)) {
        CopyFileW((path + L"-wal").c_str(), (at + L"-wal").c_str(), FALSE);
        sqlite3* db = nullptr;
        if (sqlite3_open16(copy, &db) == SQLITE_OK) {
            sqlite3_stmt* rows = nullptr;
            if (sqlite3_prepare16_v2(db, sql.c_str(), -1, &rows, nullptr) == SQLITE_OK) {
                while (r.text.size() < MOST && sqlite3_step(rows) == SQLITE_ROW) {
                    for (int i = 0; i < sqlite3_column_count(rows); ++i) {
                        const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(rows, i));
                        r.raw(string(text ? text : ""));
                    }
                    r.end();
                }
            }
            sqlite3_finalize(rows);
        }
        sqlite3_close(db);
    }
    for (const auto* end : {L"", L"-wal", L"-shm"}) DeleteFileW((at + end).c_str());
}
// How a hidden command ended, and what it printed.
void run(Rows& r, wstring command, DWORD ms) {
    SECURITY_ATTRIBUTES shared{sizeof shared, nullptr, TRUE};
    HANDLE from = nullptr, to = nullptr;
    if (!CreatePipe(&from, &to, &shared, 0)) return;
    SetHandleInformation(from, HANDLE_FLAG_INHERIT, 0);
    const Handle reading(from);
    STARTUPINFOW startup{sizeof startup};
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = startup.hStdError = to;
    PROCESS_INFORMATION p{};
    const BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &p);
    CloseHandle(to);
    if (!ok) return;
    const Handle process(p.hProcess), thread(p.hThread);
    string out;
    const ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        DWORD there = 0, got = 0;
        if (!PeekNamedPipe(from, nullptr, 0, nullptr, &there, nullptr)) break;
        if (there) {
            char part[4096];
            if (!ReadFile(from, part, sizeof part, &got, nullptr)) break;
            if (out.size() < MOST) out.append(part, got);
        } else {
            if (GetTickCount64() > end) { TerminateProcess(p.hProcess, 1); break; }
            Sleep(10);
        }
    }
    WaitForSingleObject(p.hProcess, 2000);
    DWORD code = 1;
    GetExitCodeProcess(p.hProcess, &code);
    // wsl.exe writes UTF-16
    const size_t zeros = size_t(std::count(out.begin(), out.end(), '\0'));
    wstring text = zeros * 4 > out.size() ? wstring(reinterpret_cast<const wchar_t*>(out.data()), out.size() / 2) : wide(out);
    std::erase(text, L'\xfeff');
    r.add(int(code)).raw(text).end();
}
void typeText(const wstring& text) {
    std::vector<INPUT> keys;
    for (const wchar_t c : text) {
        if (c == L'\r') continue;
        INPUT i{INPUT_KEYBOARD};
        if (c == L'\n') i.ki.wVk = VK_RETURN;
        else { i.ki.wScan = c; i.ki.dwFlags = KEYEVENTF_UNICODE; }
        keys.push_back(i);
        i.ki.dwFlags |= KEYEVENTF_KEYUP;
        keys.push_back(i);
    }
    if (!keys.empty()) SendInput(UINT(keys.size()), keys.data(), sizeof(INPUT));
}
// Like Explorer's Copy
void copyFile(const wstring& path) {
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    const size_t bytes = (path.size() + 2) * sizeof(wchar_t);
    const HGLOBAL memory = GlobalAlloc(GHND, sizeof(DROPFILES) + bytes);
    if (!memory) return;
    auto* head = static_cast<DROPFILES*>(GlobalLock(memory));
    head->pFiles = sizeof(DROPFILES);
    head->fWide = TRUE;
    std::memcpy(head + 1, path.c_str(), (path.size() + 1) * sizeof(wchar_t));
    GlobalUnlock(memory);
    bool given = false;
    if (OpenClipboard(nullptr)) {
        EmptyClipboard();
        given = SetClipboardData(CF_HDROP, memory) != nullptr;
        CloseClipboard();
    }
    if (!given) GlobalFree(memory);
}
namespace clip {
using namespace winrt::Windows::ApplicationModel::DataTransfer;
std::mutex lock;
std::map<wstring, ClipboardHistoryItem> items;

string base64(const std::vector<BYTE>& data) {
    const char* set = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    string out;
    out.reserve(data.size() * 4 / 3 + 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        const unsigned v = data[i] << 16 | (i + 1 < data.size() ? data[i + 1] << 8 : 0) | (i + 2 < data.size() ? data[i + 2] : 0);
        out += {set[v >> 18], set[v >> 12 & 63], i + 1 < data.size() ? set[v >> 6 & 63] : '=', i + 2 < data.size() ? set[v & 63] : '='};
    }
    return out;
}
void image(Rows& r, const DataPackageView& content) {
    const auto stream = content.GetBitmapAsync().get().OpenReadAsync().get();
    const auto size = unsigned(std::min<unsigned long long>(stream.Size(), MOST));
    const auto shape = winrt::Windows::Graphics::Imaging::BitmapDecoder::CreateAsync(stream).get();
    stream.Seek(0);
    std::vector<BYTE> data;
    // A larger one is told of, and not shown
    if (size && size < MOST / 4) {
        winrt::Windows::Storage::Streams::DataReader reader(stream);
        reader.LoadAsync(size).get();
        data.resize(size);
        reader.ReadBytes(data);
    }
    r.add(L"image").raw(data.empty() ? string() : "data:" + string(data[0] == 'B' ? "image/bmp" : "image/png") + ";base64," + base64(data)).add(shape.PixelWidth()).add(shape.PixelHeight()).add(size);
}
// Whether Windows keeps a history, and then what is in it
void list(Rows& r, unsigned most) {
    const auto found = Clipboard::GetHistoryItemsAsync().get();
    const auto status = found.Status();
    r.add(status == ClipboardHistoryItemsResultStatus::Success ? L"success" : status == ClipboardHistoryItemsResultStatus::AccessDenied ? L"denied" : L"disabled").end();
    if (status != ClipboardHistoryItemsResultStatus::Success) return;
    const std::lock_guard guard(lock);
    items.clear();
    for (const auto& item : found.Items()) {
        if (items.size() >= most) break;
        const auto content = item.Content();
        const wstring id(item.Id());
        items.emplace(id, item);
        wstring formats;
        for (const auto& f : content.AvailableFormats()) formats += (formats.empty() ? L"" : L", ") + wstring(f);
        r.add(id).add((long long)(winrt::clock::to_sys(item.Timestamp()).time_since_epoch() / std::chrono::milliseconds(1))).add(formats);
        const size_t before = r.text.size();
        try {
            if (content.Contains(StandardDataFormats::Text())) r.add(L"text").raw(wstring(content.GetTextAsync().get()));
            else if (content.Contains(StandardDataFormats::Bitmap()) && r.text.size() < MOST) image(r, content);
            else r.add(L"");
        } catch (const winrt::hresult_error&) { r.text.resize(before); r.add(L""); }
        r.end();
    }
}
void act(const wstring& what, const wstring& id) {
    if (what == L"clear") { Clipboard::ClearHistory(); return; }
    const std::lock_guard guard(lock);
    const auto it = items.find(id);
    if (it == items.end()) return;
    if (what == L"use") Clipboard::SetHistoryItemAsContent(it->second);
    else if (what == L"delete") Clipboard::DeleteItemFromHistory(it->second);
}
} // namespace clip

// Apps

wstring about(const wstring& path) {
    DWORD none = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &none);
    std::vector<BYTE> data(size);
    if (!size || !GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return {};
    struct Language { WORD language, page; }* languages = nullptr;
    UINT bytes = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&languages), &bytes) || bytes < sizeof(Language)) return {};
    wstring out;
    for (const auto* field : {L"FileDescription", L"CompanyName"}) {
        wchar_t key[80];
        swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\%s", languages->language, languages->page, field);
        wchar_t* text = nullptr;
        if (!VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&text), &bytes) || !bytes || !*text) continue;
        wstring part(text);
        part.erase(part.find_last_not_of(L" \t\r\n") + 1);
        if (!part.empty()) out += (out.empty() ? L"" : L" - ") + part;
    }
    return out;
}
// Squirrel's apps start through Update.exe --processStart Real.exe, which is in the newest app-* folder.
wstring real(const wstring& target, const wstring& arguments) {
    const size_t flag = lower(arguments).find(L"--processstart");
    if (lower(yasb::basename(target)) != L"update.exe" || flag == arguments.npos) return target;
    wstring name = arguments.substr(std::min(arguments.size(), arguments.find_first_not_of(L" \"=", flag + 14)));
    name = name.substr(0, name.find_first_of(L" \","));
    wstring best;
    std::error_code e;
    for (const auto& at : std::filesystem::directory_iterator(std::filesystem::path(target).parent_path(), e)) {
        const auto exe = at.path() / name;
        if (at.path().filename().wstring().starts_with(L"app-") && std::filesystem::exists(exe, e) && exe.wstring() > best) best = exe.wstring();
    }
    return best.empty() ? target : best;
}
// What each app of Start is, by its id.
void describe(Rows& r) {
    std::vector<char> data(1048576);
    data.resize(yasb_start_apps(data.data(), unsigned(data.size())));
    std::map<wstring, wstring> store;
    try {
        for (const auto& p : winrt::Windows::Management::Deployment::PackageManager().FindPackagesForUser(L"")) {
            try {
                const wstring name(p.DisplayName()), by(p.PublisherDisplayName());
                if (!name.empty()) store[wstring(p.Id().FamilyName())] = by.empty() ? name : name + L" - " + by;
            } catch (const winrt::hresult_error&) {}
        }
    } catch (const winrt::hresult_error&) {}
    for (const wstring& row : split(wide({data.data(), data.size()}), L'\x1e')) {
        const Args f = split(row, L'\x1f');
        if (f.size() < 5) continue;
        const size_t mark = f[0].find(L'!');
        wstring text;
        if (mark != wstring::npos) {
            const auto it = store.find(f[0].substr(0, mark));
            text = it == store.end() ? L"Windows App" : it->second;
        } else if (!f[2].empty()) {
            const wstring target = real(f[2], f[3]);
            text = about(target);
            if (text.empty()) text = target;
        }
        if (!text.empty()) r.add(f[0]).add(text).end();
    }
}
wstring registered(HKEY root, const wstring& key, PCWSTR name) {
    wchar_t text[1024];
    DWORD size = sizeof text;
    if (RegGetValueW(root, key.c_str(), name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, text, &size)) return {};
    wchar_t shown[1024];
    return text[0] == L'@' ? SUCCEEDED(SHLoadIndirectString(text, shown, _countof(shown), nullptr)) ? shown : L"" : text;
}
// Control Panel's items that have a name to open them by.
void controlPanel(Rows& r) {
    const wstring at = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ControlPanel\\NameSpace";
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, at.c_str(), 0, KEY_READ, &key)) return;
    wchar_t id[256];
    for (DWORD i = 0, n = _countof(id); !RegEnumKeyExW(key, i, id, &n, nullptr, nullptr, nullptr, nullptr); ++i, n = _countof(id)) {
        const wstring item = L"CLSID\\" + wstring(id);
        const wstring opens = registered(HKEY_CLASSES_ROOT, item, L"System.ApplicationName");
        wstring name = registered(HKEY_CLASSES_ROOT, item, L"LocalizedString");
        if (name.empty()) name = registered(HKEY_CLASSES_ROOT, item, nullptr);
        if (!opens.empty() && !name.empty()) r.add(opens).add(name).add(registered(HKEY_CLASSES_ROOT, item, L"InfoTip")).end();
    }
    RegCloseKey(key);
}

// Minutes from UTC now, in each of these IANA zones; the first is this PC's own
void zones(Rows& r, const Args& names) {
    const auto offset = [&](const UChar* name) {
        UErrorCode e = U_ZERO_ERROR;
        UCalendar* c = ucal_open(name, -1, nullptr, UCAL_GREGORIAN, &e);
        const int ms = U_FAILURE(e) ? 0 : ucal_get(c, UCAL_ZONE_OFFSET, &e) + ucal_get(c, UCAL_DST_OFFSET, &e);
        if (c) ucal_close(c);
        r.add(ms / 60000);
    };
    offset(nullptr);
    for (const wstring& name : names) offset(reinterpret_cast<const UChar*>(name.c_str()));
    r.end();
}

// The colour picker

// The pixels around the mouse, row by row
void colors(Rows& r, int size) {
    POINT p{};
    if (size < 1 || size > 99 || !GetCursorPos(&p)) return;
    const HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
    const BITMAPINFO info{{sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB}};
    DWORD* pixels = nullptr;
    const HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
    if (bitmap) {
        const HGDIOBJ old = SelectObject(memory, bitmap);
        BitBlt(memory, 0, 0, size, size, screen, p.x - size / 2, p.y - size / 2, SRCCOPY);
        GdiFlush();
        wstring all;
        for (int i = 0; i < size * size; ++i) {
            wchar_t one[9];
            swprintf_s(one, i ? L",#%06X" : L"#%06X", unsigned(pixels[i] & 0xffffff));
            all += one;
        }
        r.add(all).end();
        SelectObject(memory, old);
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
}
// The bar's own windows with this title stay out of what is read from the screen. They may still be on their way.
void hide(const wstring& title) {
    struct Look { const wstring& title; int found; } look{title, 0};
    for (int i = 0; i < 40 && !look.found; ++i) {
        EnumWindows([](HWND h, LPARAM l) {
            auto& look = *reinterpret_cast<Look*>(l);
            DWORD pid = 0;
            wchar_t text[128]{};
            GetWindowThreadProcessId(h, &pid);
            if (pid == GetCurrentProcessId() && GetWindowTextW(h, text, _countof(text)) && look.title == text) { SetWindowDisplayAffinity(h, WDA_EXCLUDEFROMCAPTURE); ++look.found; }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&look));
        if (!look.found) Sleep(25);
    }
}

wstring hex(const std::vector<BYTE>& data) {
    wstring out;
    for (const BYTE b : data) { wchar_t t[3]; swprintf_s(t, L"%02x", b); out += t; }
    return out;
}
void hashes(Rows& r, const wstring& text) {
    string data = yasb::utf8(text);
    const std::pair<BCRYPT_ALG_HANDLE, ULONG> kinds[]{{BCRYPT_MD5_ALG_HANDLE, 16}, {BCRYPT_SHA1_ALG_HANDLE, 20}, {BCRYPT_SHA256_ALG_HANDLE, 32}, {BCRYPT_SHA512_ALG_HANDLE, 64}};
    for (const auto& [kind, size] : kinds) {
        std::vector<BYTE> out(size);
        if (BCryptHash(kind, nullptr, 0, reinterpret_cast<PUCHAR>(data.data()), ULONG(data.size()), out.data(), size) < 0) return;
        r.add(hex(out));
    }
    r.end();
}

// False for no answer at all: another question took its place.
bool answer(Rows& r, unsigned id, const wstring& what, const Args& a) {
    if (what == L"files") return files(r, id, a);
    if (what == L"processes") listProcesses(r);
    else if (what == L"kill") kill(r, a);
    else if (what == L"ports") ports(r);
    else if (what == L"adapters") adapters(r);
    else if (what == L"dns") lookup(r, a[0]);
    else if (what == L"read") readFile(r, expanded(a[0]));
    else if (what == L"write") {
        const std::filesystem::path path = expanded(a[0]);
        std::error_code e;
        std::filesystem::create_directories(path.parent_path(), e);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << yasb::utf8(a.at(1));
        r.add(int(bool(out.flush()))).end();
    }
    else if (what == L"list") listFolder(r, expanded(a[0]));
    else if (what == L"sqlite") query(r, expanded(a[0]), a.at(1));
    else if (what == L"run") run(r, a[0], DWORD(std::clamp(_wtoi(a.at(1).c_str()), 100, 120000)));
    else if (what == L"open") {
        const wstring file = expanded(a.at(1)), with = expanded(a.at(2));
        r.add(int(reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, a[0].empty() ? nullptr : a[0].c_str(), file.c_str(), with.empty() ? nullptr : with.c_str(), nullptr, a.at(3) == L"1" ? SW_HIDE : SW_SHOWNORMAL)) > 32)).end();
    }
    else if (what == L"type") { Sleep(DWORD(std::clamp(_wtoi(a[0].c_str()), 0, 5000))); typeText(a.at(1)); }
    else if (what == L"copy-file") copyFile(a[0]);
    else if (what == L"clipboard") {
        if (a[0] != L"list") clip::act(a[0], a.at(1));
        else clip::list(r, unsigned(std::clamp(_wtoi(a.at(1).c_str()), 1, 200)));
    }
    else if (what == L"describe") describe(r);
    else if (what == L"control-panel") controlPanel(r);
    else if (what == L"zones") zones(r, a);
    else if (what == L"colors") colors(r, _wtoi(a[0].c_str()));
    else if (what == L"hide") hide(a[0]);
    else if (what == L"hash") hashes(r, a[0]);
    else if (what == L"random") {
        std::vector<BYTE> out(size_t(std::clamp(_wtoi(a[0].c_str()), 1, 4096)));
        BCryptGenRandom(nullptr, out.data(), ULONG(out.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        r.add(hex(out)).end();
    }
    else if (what == L"user") {
        wchar_t name[256]{};
        DWORD n = _countof(name);
        GetUserNameW(name, &n);
        r.add(name).end();
    }
    return true;
}
} // namespace

// `with` is apart by U+001F. Another search for files ends the one before, which then has no answer.
extern "C" void yasb_quick_ask(unsigned id, PCWSTR what, PCWSTR with) {
    if (!wcscmp(what, L"files")) looking = id;
    if (!wcscmp(what, L"files-stop")) { looking = 0; return; }
    const auto task = [id, kind = wstring(what), args = split(with, L'\x1f')] {
        Rows r;
        r.add(id).end();
        bool told = true;
        const size_t head = r.text.size();
        // Shorter than it should be: nothing to show
        try { told = answer(r, id, kind, args); } catch (const winrt::hresult_error&) { r.text.resize(head); } catch (const std::exception&) { r.text.resize(head); }
        if (!told) return;
        const std::lock_guard guard(lock);
        answers.push_back(std::move(r.text));
        yasb::wake();
    };
    // The mouse asks often, and in order
    static yasb::Worker& picker = *new yasb::Worker;
    if (!wcscmp(what, L"colors")) picker.submit(task);
    else if (!wcscmp(what, L"open") || !wcscmp(what, L"copy-file") || !wcscmp(what, L"kill")) {
        static yasb::Worker& acts = *new yasb::Worker;
        acts.submit(task);
    } else yasb::aside(task);
}
// The next answer: its number, and then its rows. More than `cap` when it needs that much; it then waits.
extern "C" unsigned yasb_quick_answer(char* out, unsigned cap) {
    const std::lock_guard guard(lock);
    if (answers.empty()) return 0;
    const unsigned size = unsigned(answers.front().size());
    if (size > cap) return size;
    std::memcpy(out, answers.front().data(), size);
    answers.pop_front();
    return size;
}
