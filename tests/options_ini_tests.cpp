#include "../src/netplay/hooks/options_ini.h"
#include "netplay/core/mod_settings.h"

#include <windows.h>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <thread>

namespace mod
{
void Log(const char*, ...) {}
}

int main()
{
    using namespace netplay::options;
    int failures = 0;
    const auto expect = [&](bool ok, const char* message) {
        if (!ok)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    };

    char tempDir[MAX_PATH] = {};
    char path[MAX_PATH] = {};
    if (!GetTempPathA(MAX_PATH, tempDir) || !GetTempFileNameA(tempDir, "efz", 0, path))
    {
        return 1;
    }
    const auto writeBytes = [&](const std::string& bytes) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), bytes.size());
        out.close();
        return out.good();
    };
    const auto readBytes = [&]() {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };

    const std::string original = "[Network]\r\nPort=10800\r\n[Others]\r\nLanguage=English";
    expect(writeBytes(original), "fixture must be writable");
    auto lines = SplitLines(Utf8ToWide(original));
    Item language;
    language.sectionName = "Others";
    language.rawKeyName = L"Language";
    language.currentValue = "Japanese";
    language.lineIndex = 3;
    Item console;
    console.sectionName = "Others";
    console.rawKeyName = L"EnableConsole";
    console.currentValue = "0";
    std::vector<Item> items = {language, console};
    HANDLE reader = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (reader == INVALID_HANDLE_VALUE) return 1;
    expect(WriteEditedItemsToDisk(path, FileEncoding::Utf8, lines, items) == IniSaveResult::Failed, "save must report a blocked replacement");
    CloseHandle(reader);
    expect(readBytes() == original, "failed save must preserve the original bytes");
    expect(items[0].lineIndex == 3 && items[1].lineIndex == -1,
           "failed save must preserve indices for both existing and newly inserted keys");
    expect(WriteEditedItemsToDisk(path, FileEncoding::Utf8, lines, items) == IniSaveResult::Saved, "save must succeed on retry after the reader closes");
    for (const Item& item : items)
    {
        expect(item.lineIndex >= 0 && static_cast<size_t>(item.lineIndex) < lines.size()
               && lines[item.lineIndex].find(item.rawKeyName + L" ") == 0,
               "retry must associate each option with its saved key");
    }
    expect(readBytes().find("Japanese") != std::string::npos, "retry must persist the edited language");

    const auto saved = readBytes();
    expect(WriteEditedItemsToDisk(path, FileEncoding::Utf8, lines, items) == IniSaveResult::Saved && readBytes() == saved,
           "repeated saves must preserve the same file bytes");
    expect(writeBytes(saved + "\r\n[External]\r\nKey=1"), "concurrent edit fixture must be writable");
    expect(WriteEditedItemsToDisk(path, FileEncoding::Utf8, lines, items) == IniSaveResult::FileChanged
           && readBytes() == saved + "\r\n[External]\r\nKey=1",
           "save must preserve a newer on-disk version while Options is open");

    const std::string duplicates = "[Others]\r\nLanguage=English\r\nLanguage=Japanese";
    expect(writeBytes(duplicates), "duplicate key fixture must be writable");
    lines = SplitLines(Utf8ToWide(duplicates));
    items = {language, language};
    items[0].lineIndex = 1;
    items[0].currentValue = "English";
    items[1].lineIndex = 2;
    expect(WriteEditedItemsToDisk(path, FileEncoding::Utf8, lines, items) == IniSaveResult::Saved
           && items[0].lineIndex != items[1].lineIndex,
           "reformatting must keep duplicate keys associated with their own lines");

    {
        netplay::mod_settings::ScopedIniWriteLock owner;
        bool wrote = false;
        std::thread contender([&] {
            wrote = WriteWideTextFile(path, L"changed", FileEncoding::Utf8);
        });
        contender.join();
        expect(!wrote && readBytes().find("Japanese") != std::string::npos,
               "timed-out INI writer must leave the file untouched");
    }
    expect(WriteWideTextFile(path, L"after release", FileEncoding::Utf8),
           "a later writer must succeed after the lock is released");

    expect(!WriteWideTextFile(path, std::wstring(524288, L'x'), FileEncoding::Utf16Le)
           && readBytes() == "after release",
           "a rewrite over the editor size limit must preserve the readable original");

    std::wstring text;
    FileEncoding encoding{};
    expect(writeBytes(std::string("\xff\xfe[\x00x", 5)), "truncated UTF-16 fixture must be writable");
    expect(!ReadWideTextFile(path, &text, &encoding), "a partial UTF-16 code unit must reject the file");
    for (const auto sampleEncoding : {FileEncoding::Utf8, FileEncoding::Utf8Bom, FileEncoding::Utf16Le})
    {
        const std::wstring sample = L"[Network]\r\nName=\u65e5\u672c\r\n";
        expect(WriteWideTextFile(path, sample, sampleEncoding)
               && ReadWideTextFile(path, &text, &encoding) && text == sample && encoding == sampleEncoding,
               "all supported output encodings must round trip");
        expect(JoinLines(SplitLines(sample)) == sample,
               "formatting must preserve the number of trailing newlines");
    }
    expect(writeBytes(""), "empty fixture must be writable");
    expect(!ReadWideTextFile(path, &text, &encoding), "an empty file must be rejected");
    DeleteFileA(path);
    return failures == 0 ? 0 : 1;
}
