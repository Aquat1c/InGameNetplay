#include "options_ini.h"

#include "logger.h"
#include "netplay/core/mod_settings.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <utility>

namespace netplay::options
{
constexpr size_t kMaxIniBytes = 1024 * 1024;

std::wstring TrimWide(std::wstring_view value)
{
    size_t begin = 0;
    while (begin < value.size() && iswspace(value[begin]) != 0)
    {
        ++begin;
    }

    size_t end = value.size();
    while (end > begin && iswspace(value[end - 1]) != 0)
    {
        --end;
    }

    return std::wstring(value.substr(begin, end - begin));
}

std::string WideToUtf8(const std::wstring& wide)
{
    if (wide.empty())
    {
        return {};
    }

    const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (bytes <= 0)
    {
        return {};
    }

    std::string utf8(static_cast<size_t>(bytes), '\0');
    (void)WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), utf8.data(), bytes, nullptr, nullptr);
    return utf8;
}

std::wstring Utf8ToWide(const std::string& utf8)
{
    if (utf8.empty())
    {
        return {};
    }

    const int chars = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (chars <= 0)
    {
        return {};
    }

    std::wstring wide(static_cast<size_t>(chars), L'\0');
    (void)MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), wide.data(), chars);
    return wide;
}

static bool DecodeUtf8(const std::vector<uint8_t>& bytes, size_t offset, std::wstring* outWide)
{
    if (outWide == nullptr)
    {
        return false;
    }

    const char* data = reinterpret_cast<const char*>(bytes.data() + offset);
    const int size = static_cast<int>(bytes.size() - offset);
    const int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, size, nullptr, 0);
    if (chars <= 0)
    {
        return false;
    }

    outWide->assign(static_cast<size_t>(chars), L'\0');
    (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, size, outWide->data(), chars);
    return true;
}

static bool DecodeAnsi(const std::vector<uint8_t>& bytes, size_t offset, std::wstring* outWide)
{
    if (outWide == nullptr)
    {
        return false;
    }

    const char* data = reinterpret_cast<const char*>(bytes.data() + offset);
    const int size = static_cast<int>(bytes.size() - offset);
    const int chars = MultiByteToWideChar(CP_ACP, 0, data, size, nullptr, 0);
    if (chars <= 0)
    {
        return false;
    }

    outWide->assign(static_cast<size_t>(chars), L'\0');
    (void)MultiByteToWideChar(CP_ACP, 0, data, size, outWide->data(), chars);
    return true;
}

bool ReadWideTextFile(const std::string& path, std::wstring* outText, FileEncoding* outEncoding)
{
    if (outText == nullptr || outEncoding == nullptr)
    {
        return false;
    }

    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        return false;
    }

    // The editor holds several copies of the text; a real EfzRevival.ini is a few KB.
    file.seekg(0, std::ios::end);
    const std::streamoff fileBytes = file.tellg();
    if (fileBytes <= 0 || fileBytes > static_cast<std::streamoff>(kMaxIniBytes))
    {
        mod::Log("OptionsMenu: refusing '%s', size %lld is not a plausible INI", path.c_str(), static_cast<long long>(fileBytes));
        return false;
    }
    file.seekg(0, std::ios::beg);

    std::vector<uint8_t> bytes(static_cast<size_t>(fileBytes));
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(fileBytes))
        || file.peek() != std::char_traits<char>::eof() || file.bad())
    {
        return false;
    }
    if (bytes.size() >= 2 && bytes[0] == 0xFFu && bytes[1] == 0xFEu)
    {
        const size_t payloadBytes = bytes.size() - 2;
        if (payloadBytes == 0 || payloadBytes % sizeof(wchar_t) != 0)
        {
            return false;
        }
        *outEncoding = FileEncoding::Utf16Le;
        outText->resize(payloadBytes / sizeof(wchar_t));
        std::memcpy(outText->data(), bytes.data() + 2, payloadBytes);
        return true;
    }

    if (bytes.size() >= 3 && bytes[0] == 0xEFu && bytes[1] == 0xBBu && bytes[2] == 0xBFu)
    {
        *outEncoding = FileEncoding::Utf8Bom;
        return DecodeUtf8(bytes, 3, outText);
    }

    *outEncoding = FileEncoding::Utf8;
    if (DecodeUtf8(bytes, 0, outText))
    {
        return true;
    }
    return DecodeAnsi(bytes, 0, outText);
}

bool WriteWideTextFile(const std::string& path, const std::wstring& text, FileEncoding encoding)
{
    if (text.empty() || text.size() > kMaxIniBytes)
    {
        return false;
    }
    const bool utf16 = encoding == FileEncoding::Utf16Le;
    const std::string utf8 = utf16 ? std::string{} : WideToUtf8(text);
    const size_t bomBytes = utf16 ? 2 : (encoding == FileEncoding::Utf8Bom ? 3 : 0);
    const size_t payloadBytes = utf16 ? text.size() * sizeof(wchar_t) : utf8.size();
    if (payloadBytes == 0 || payloadBytes + bomBytes > kMaxIniBytes)
    {
        return false;
    }

    const netplay::mod_settings::ScopedIniWriteLock writeLock;
    if (!writeLock.Acquired())
    {
        return false;
    }
    const std::string temporaryPath = path + ".tmp";
    std::ofstream file(temporaryPath, std::ios::binary | std::ios::trunc);
    if (!file)
    {
        return false;
    }
    if (utf16)
    {
        file.write("\xff\xfe", 2);
        file.write(reinterpret_cast<const char*>(text.data()), payloadBytes);
    }
    else
    {
        if (encoding == FileEncoding::Utf8Bom)
        {
            file.write("\xef\xbb\xbf", 3);
        }
        file.write(utf8.data(), payloadBytes);
    }
    file.close();
    const bool written = file.good();

    // Another reader can hold the INI open for a moment; the original stays intact until the swap succeeds.
    for (int attempt = 0; written && attempt < 5; ++attempt)
    {
        if (MoveFileExA(temporaryPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE)
        {
            return true;
        }
        Sleep(20);
    }
    (void)DeleteFileA(temporaryPath.c_str());
    return false;
}

std::vector<std::wstring> SplitLines(const std::wstring& text)
{
    std::vector<std::wstring> lines;
    std::wstring current;
    for (size_t i = 0; i < text.size(); ++i)
    {
        const wchar_t ch = text[i];
        if (ch == L'\r')
        {
            if (i + 1 < text.size() && text[i + 1] == L'\n')
            {
                ++i;
            }
            lines.push_back(current);
            current.clear();
            continue;
        }
        if (ch == L'\n')
        {
            lines.push_back(current);
            current.clear();
            continue;
        }
        current.push_back(ch);
    }
    lines.push_back(current);
    return lines;
}

std::wstring JoinLines(const std::vector<std::wstring>& lines)
{
    std::wstring text;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        text += lines[i];
        if (i + 1 < lines.size())
        {
            text += L"\r\n";
        }
    }
    return text;
}

bool IsDirty(const Item& item)
{
    return item.currentValue != item.originalValue;
}

struct OthersIniDoc
{
    const wchar_t* key;
    const wchar_t* comment;
};

constexpr OthersIniDoc kOthersIniDocs[] = {
    {L"Language", L"Language of the mod's menus: English or Japanese."},
    {L"OfflineVsHumanMode", L"What \"VS Human\" on the title screen starts: VS Human or Tournament."},
    {L"OnlineCustomColors",
     L"Show your EDIT COLOR palettes to your opponent online, and see theirs.\n"
     L"Opponents without the mod are not affected."},
    {L"AsyncHostReturnKey",
     L"Key that brings the netplay menu back while you wait for an opponent in-game.\n"
     L"Uses the DIK_ key names listed in this file."},
    {L"CheckForUpdates", L"Look for a newer mod release on GitHub once per launch. Nothing is downloaded."},
    {L"ConnectionCheck", L"While hosting over IPv4, ask a test server whether other players can reach you."},
    {L"MenuTtfText", L"Draw menu text with a smooth TTF font instead of the pixel font."},
    {L"MenuTtfFont", L"Font used for menu text."},
    {L"HostingTipFont", L"Font used for the \"Hosting...\" tip shown in-game."},
    {L"HideEmptySetsInBattleLog", L"Hide sets that ended 0-0 in the Battle Log."},
    {L"WriteLogFile", L"Write efz_netplay_mod.log while the mod is running."},
    {L"PreserveModLogAcrossLaunches", L"Keep the old efz_netplay_mod.log instead of starting a fresh one each launch."},
    {L"PreserveRevivalLogsAcrossLaunches", L"Keep the old logEfz.txt instead of starting a fresh one each launch."},
    {L"EnableConsole", L"Open a console window showing the mod log when the game starts."},
    {L"EnableDebugMenu", L"Enable the debug overlay. Toggle it with the \\ (backslash) key."},
};

static std::wstring IniLineKey(const std::wstring& line)
{
    const std::wstring trimmed = TrimWide(line);
    const size_t equals = trimmed.find(L'=');
    if (trimmed.empty() || trimmed[0] == L';' || trimmed[0] == L'[' || equals == std::wstring::npos)
    {
        return {};
    }
    return TrimWide(std::wstring_view(trimmed).substr(0, equals));
}

// Rewrites [Others] from its header to its last key. Comments inside that range are regenerated, so the result is stable across saves.
void FormatOthersIniSection(std::vector<std::wstring>& lines, std::vector<int>* itemLines)
{
    int header = -1;
    int lastKey = -1;
    for (int index = 0; index < static_cast<int>(lines.size()); ++index)
    {
        const std::wstring trimmed = TrimWide(lines[static_cast<size_t>(index)]);
        if (!trimmed.empty() && trimmed[0] == L'[')
        {
            if (header >= 0)
            {
                break;
            }
            if (_wcsicmp(trimmed.c_str(), L"[Others]") == 0)
            {
                header = index;
            }
            continue;
        }
        if (header >= 0 && !IniLineKey(trimmed).empty())
        {
            lastKey = index;
        }
    }
    if (lastKey < 0)
    {
        return;
    }

    struct IniEntry
    {
        std::wstring key;
        std::wstring value;
        int lineIndex;
    };
    std::vector<IniEntry> pairs;
    for (int index = header + 1; index <= lastKey; ++index)
    {
        const std::wstring& line = lines[static_cast<size_t>(index)];
        const std::wstring key = IniLineKey(line);
        if (!key.empty())
        {
            pairs.push_back({key, TrimWide(std::wstring_view(line).substr(line.find(L'=') + 1)), index});
        }
    }

    std::vector<std::wstring> out;
    const auto emitComment = [&](const std::wstring& text)
    {
        out.emplace_back();
        out.emplace_back(L";/*");
        size_t start = 0;
        while (start <= text.size())
        {
            const size_t end = (std::min)(text.find(L'\n', start), text.size());
            out.push_back(L"; * " + text.substr(start, end - start));
            start = end + 1;
        }
        out.emplace_back(L"; */");
    };
    const int begin = header + 1;
    std::vector<int> newKeyLines(itemLines ? lastKey - header : 0, -1);
    const auto emitPair = [&](const IniEntry& pair)
    {
        if (itemLines)
        {
            newKeyLines[pair.lineIndex - begin] = begin + static_cast<int>(out.size());
        }
        std::wstring line = pair.key;
        if (line.size() < 34)
        {
            line.resize(34, L' ');
        }
        out.push_back(line + L" = " + pair.value);
    };

    emitComment(
        L"Settings of the In-game Netplay mod. EfzRevival itself does not read this section.\n"
        L"Most of them can also be changed in-game under OPTIONS.");
    std::vector<bool> used(pairs.size(), false);
    for (const OthersIniDoc& doc : kOthersIniDocs)
    {
        for (size_t index = 0; index < pairs.size(); ++index)
        {
            if (!used[index] && _wcsicmp(pairs[index].key.c_str(), doc.key) == 0)
            {
                used[index] = true;
                emitComment(doc.comment);
                emitPair(pairs[index]);
                break;
            }
        }
    }
    bool wroteInternalHeader = false;
    for (size_t index = 0; index < pairs.size(); ++index)
    {
        if (used[index])
        {
            continue;
        }
        if (!wroteInternalHeader)
        {
            emitComment(L"Internal and experimental keys. Leave them alone unless you were asked to change one.");
            wroteInternalHeader = true;
        }
        emitPair(pairs[index]);
    }

    const int oldEnd = lastKey + 1;
    lines.erase(lines.begin() + begin, lines.begin() + oldEnd);
    lines.insert(lines.begin() + begin, out.begin(), out.end());
    if (itemLines)
    {
        for (int& index : *itemLines)
        {
            if (index >= oldEnd)
            {
                index += static_cast<int>(out.size()) - (oldEnd - begin);
            }
            else if (index >= begin)
            {
                index = newKeyLines[index - begin];
            }
        }
    }
}

IniSaveResult WriteEditedItemsToDisk(const std::string& path, FileEncoding encoding,
                            std::vector<std::wstring>& lines, std::vector<Item>& items)
{
    std::vector<std::wstring> updatedLines = lines;
    std::vector<int> itemLines;
    itemLines.reserve(items.size());
    for (const Item& item : items)
    {
        itemLines.push_back(item.lineIndex);
        if (item.lineIndex >= static_cast<int>(updatedLines.size()))
        {
            return IniSaveResult::Failed;
        }
        if (item.persistToIni && item.lineIndex >= 0)
        {
            const auto& value = item.kind == ItemKind::Protocol && !IsDirty(item)
                ? item.originalIniValue : item.currentValue;
            updatedLines[item.lineIndex] = item.rawKeyName + L"=" + Utf8ToWide(value);
        }
    }

    int syntheticOthersInsertLine = -1;
    for (const Item& item : items)
    {
        if (item.persistToIni && item.sectionName == "Others" && item.lineIndex >= 0)
        {
            syntheticOthersInsertLine = (std::max)(syntheticOthersInsertLine, item.lineIndex + 1);
        }
    }

    if (syntheticOthersInsertLine < 0)
    {
        bool insideOthers = false;
        for (int lineIndex = 0; lineIndex < static_cast<int>(updatedLines.size()); ++lineIndex)
        {
            const std::wstring trimmed = TrimWide(updatedLines[static_cast<size_t>(lineIndex)]);
            if (!trimmed.empty() && trimmed.front() == L'[' && trimmed.back() == L']')
            {
                const std::wstring sectionName = TrimWide(std::wstring_view(trimmed).substr(1, trimmed.size() - 2));
                if (insideOthers)
                {
                    syntheticOthersInsertLine = lineIndex;
                    break;
                }
                insideOthers = (sectionName == L"Others");
                if (insideOthers)
                {
                    syntheticOthersInsertLine = lineIndex + 1;
                }
                continue;
            }

            if (insideOthers)
            {
                syntheticOthersInsertLine = lineIndex + 1;
            }
        }
    }

    if (syntheticOthersInsertLine < 0)
    {
        syntheticOthersInsertLine = static_cast<int>(updatedLines.size());
        if (!updatedLines.empty() && !TrimWide(updatedLines.back()).empty())
        {
            updatedLines.push_back(L"");
            ++syntheticOthersInsertLine;
        }
        updatedLines.push_back(L"[Others]");
        syntheticOthersInsertLine = static_cast<int>(updatedLines.size());
    }

    for (size_t index = 0; index < items.size(); ++index)
    {
        const Item& item = items[index];
        if (!item.persistToIni || item.sectionName != "Others" || item.lineIndex >= 0)
        {
            continue;
        }
        updatedLines.insert(updatedLines.begin() + syntheticOthersInsertLine,
                            item.rawKeyName + L"=" + Utf8ToWide(item.currentValue));
        for (int& line : itemLines)
        {
            if (line >= syntheticOthersInsertLine)
            {
                ++line;
            }
        }
        itemLines[index] = syntheticOthersInsertLine++;
    }

    FormatOthersIniSection(updatedLines, &itemLines);
    const std::wstring joined = JoinLines(updatedLines);
    const mod_settings::ScopedIniWriteLock writeLock;
    if (!writeLock.Acquired())
    {
        return IniSaveResult::Failed;
    }
    std::wstring currentText;
    FileEncoding currentEncoding{};
    if (!ReadWideTextFile(path, &currentText, &currentEncoding))
    {
        return IniSaveResult::Failed;
    }
    if (currentEncoding != encoding || SplitLines(currentText) != lines)
    {
        return IniSaveResult::FileChanged;
    }
    if (!WriteWideTextFile(path, joined, encoding))
    {
        mod::Log("OptionsMenu: failed to save '%s'", path.c_str());
        return IniSaveResult::Failed;
    }

    for (size_t index = 0; index < items.size(); ++index)
    {
        items[index].lineIndex = itemLines[index];
    }
    lines = std::move(updatedLines);
    return IniSaveResult::Saved;
}

}
