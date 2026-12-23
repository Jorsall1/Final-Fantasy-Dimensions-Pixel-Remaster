// samedir.cpp -- samedir.exe A B [ignored name]...: do two folders (or two files A and B) hold the same files with the same bytes? (run on Windows: through /mnt/c it takes
// minutes.) The names are ignored at the top level of A only. Exit status 0: the same.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
namespace fs = std::filesystem;
static std::map<std::wstring, fs::path> files(const fs::path &r) {
    std::map<std::wstring, fs::path> m;
    for (const auto &e : fs::recursive_directory_iterator(r)) m[fs::relative(e.path(), r).wstring() + (e.is_directory() ? L"\\" : L"")] = e.path();
    return m;
}
static std::string all(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    std::string s(static_cast<size_t>(fs::file_size(p)), 0);
    f.read(s.data(), static_cast<std::streamsize>(s.size()));
    return f ? s : "unreadable " + p.string();
}
int wmain(int n, wchar_t **a) {
    if (n == 3 && a[1] == std::wstring(L"--empty")) {  // (the test's own folder before a run: all but "in" and the folder this program runs from)
        if (fs::path(a[2]).filename() != L"ffdb_android_test") return 1;
        for (const auto &e : fs::directory_iterator(a[2]))
            if (std::error_code c; e.path().filename() != L"in" && e.path().filename() != L"b") fs::remove_all(e.path(), c);
        return 0;
    }
    if (n == 3 && fs::is_regular_file(a[1])) return !fs::is_regular_file(a[2]) || all(a[1]) != all(a[2]);
    auto x = files(a[1]), y = files(a[2]);
    for (int i = 3; i < n; ++i)
        for (auto it = x.begin(); it != x.end();) it = it->first == a[i] || it->first.rfind(std::wstring(a[i]) + L"\\", 0) == 0 ? x.erase(it) : std::next(it);
    int bad = 0;
    for (const auto &[k, p] : x)
        if (!y.count(k) || (k.back() != L'\\' && all(p) != all(y[k]))) ++bad, std::printf("differs: %ls\n", k.c_str());
    for (const auto &[k, p] : y)
        if (!x.count(k)) ++bad, std::printf("only in the second: %ls\n", k.c_str());
    std::printf("%d and %d entries, %d differ\n", int(x.size()), int(y.size()), bad);
    return bad || x.size() < 100;
}
