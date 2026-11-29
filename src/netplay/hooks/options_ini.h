#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace netplay::options
{
enum class FileEncoding : uint8_t
{
    Utf16Le = 0,
    Utf8Bom,
    Utf8,
};

enum class ItemKind : uint8_t
{
    SectionHeader = 0,
    String,
    Integer,
    KeyBinding,
    Choice,
    BoolText,
    BoolInt,
    Protocol,
    Action,
};

struct Item
{
    ItemKind kind = ItemKind::String;
    std::string sectionName;
    std::string keyName;
    std::wstring rawKeyName;
    std::string currentValue;
    std::string originalValue;
    std::string originalIniValue;
    std::string tooltipSummary;
    std::vector<std::string> choiceValues;
    int lineIndex = -1;
    bool persistToIni = true;
};

std::wstring TrimWide(std::wstring_view value);
std::string WideToUtf8(const std::wstring& wide);
std::wstring Utf8ToWide(const std::string& utf8);
bool ReadWideTextFile(const std::string& path, std::wstring* outText, FileEncoding* outEncoding);
bool WriteWideTextFile(const std::string& path, const std::wstring& text, FileEncoding encoding);
std::vector<std::wstring> SplitLines(const std::wstring& text);
std::wstring JoinLines(const std::vector<std::wstring>& lines);
bool IsDirty(const Item& item);
void FormatOthersIniSection(std::vector<std::wstring>& lines, std::vector<int>* itemLines = nullptr);
enum class IniSaveResult { Saved, FileChanged, Failed };

IniSaveResult WriteEditedItemsToDisk(const std::string& path, FileEncoding encoding,
                            std::vector<std::wstring>& lines, std::vector<Item>& items);
}
