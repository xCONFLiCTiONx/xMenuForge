#include "FileTypes.h"
#include <cwctype>
#include <unordered_map>

namespace xmf {

static std::wstring ExtractExtensionLower(const std::wstring& s) {
    if (s.empty()) return {};
    size_t sep = s.find_last_of(L"\\/");
    size_t start = (sep == std::wstring::npos) ? 0 : sep + 1;
    size_t dot = s.find_last_of(L'.');
    std::wstring ext;
    if (sep != std::wstring::npos) {
        // Full/relative path: only take extension after last separator
        if (dot == std::wstring::npos || dot <= start) return {};
        ext = s.substr(dot);
    } else if (dot != std::wstring::npos) {
        ext = s.substr(dot);
    } else {
        ext.reserve(s.size() + 1);
        ext.push_back(L'.');
        ext.append(s);
    }
    for (wchar_t& c : ext) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return ext;
}

std::wstring NormalizeExtension(const std::wstring& extOrPath) {
    return ExtractExtensionLower(extOrPath);
}

std::wstring GetFileCategoryForExtension(const std::wstring& rawExt) {
    static const std::unordered_map<std::wstring, std::wstring> kMap = {
        // Images
        {L".jpg", L"Images"}, {L".jpeg", L"Images"}, {L".png", L"Images"}, {L".gif", L"Images"},
        {L".bmp", L"Images"}, {L".webp", L"Images"}, {L".tif", L"Images"}, {L".tiff", L"Images"},
        {L".ico", L"Images"}, {L".svg", L"Images"}, {L".avif", L"Images"}, {L".heic", L"Images"},
        // Text
        {L".txt", L"Text"}, {L".log", L"Text"}, {L".ini", L"Text"}, {L".cfg", L"Text"},
        {L".conf", L"Text"}, {L".md", L"Text"}, {L".csv", L"Text"}, {L".tsv", L"Text"},
        // Code
        {L".c", L"Code"}, {L".h", L"Code"}, {L".cpp", L"Code"}, {L".hpp", L"Code"}, {L".cc", L"Code"},
        {L".cs", L"Code"}, {L".py", L"Code"}, {L".js", L"Code"}, {L".ts", L"Code"}, {L".jsx", L"Code"},
        {L".tsx", L"Code"}, {L".json", L"Code"}, {L".xml", L"Code"}, {L".yaml", L"Code"}, {L".yml", L"Code"},
        {L".toml", L"Code"}, {L".html", L"Code"}, {L".css", L"Code"}, {L".scss", L"Code"}, {L".rs", L"Code"},
        {L".go", L"Code"}, {L".java", L"Code"}, {L".kt", L"Code"}, {L".sql", L"Code"}, {L".sh", L"Code"},
        {L".ps1", L"Code"}, {L".psm1", L"Code"}, {L".psd1", L"Code"}, {L".bat", L"Code"}, {L".cmd", L"Code"},
        // Documents
        {L".pdf", L"Documents"}, {L".doc", L"Documents"}, {L".docx", L"Documents"}, {L".xls", L"Documents"},
        {L".xlsx", L"Documents"}, {L".ppt", L"Documents"}, {L".pptx", L"Documents"}, {L".odt", L"Documents"},
        {L".ods", L"Documents"}, {L".odp", L"Documents"}, {L".rtf", L"Documents"},
        // Audio
        {L".mp3", L"Audio"}, {L".wav", L"Audio"}, {L".flac", L"Audio"}, {L".ogg", L"Audio"},
        {L".opus", L"Audio"}, {L".m4a", L"Audio"}, {L".aac", L"Audio"}, {L".wma", L"Audio"},
        // Video
        {L".mp4", L"Video"}, {L".mkv", L"Video"}, {L".avi", L"Video"}, {L".mov", L"Video"},
        {L".webm", L"Video"}, {L".wmv", L"Video"}, {L".m4v", L"Video"}, {L".mpeg", L"Video"}, {L".mpg", L"Video"},
        // Archives
        {L".zip", L"Archives"}, {L".7z", L"Archives"}, {L".rar", L"Archives"}, {L".tar", L"Archives"},
        {L".gz", L"Archives"}, {L".bz2", L"Archives"}, {L".xz", L"Archives"}, {L".zst", L"Archives"},
        // Disk Images
        {L".iso", L"DiskImages"}, {L".img", L"DiskImages"}, {L".vhd", L"DiskImages"}, {L".vhdx", L"DiskImages"},
        {L".vmdk", L"DiskImages"}, {L".vdi", L"DiskImages"}, {L".qcow", L"DiskImages"}, {L".qcow2", L"DiskImages"},
        // Executables
        {L".exe", L"Executables"}, {L".msi", L"Executables"}, {L".msix", L"Executables"},
        {L".com", L"Executables"}, {L".scr", L"Executables"}, {L".dll", L"Executables"}
    };

    std::wstring ext = ExtractExtensionLower(rawExt);
    auto it = kMap.find(ext);
    return it != kMap.end() ? it->second : L"Other";
}

std::wstring GetFileCategoryForPath(const std::wstring& path) {
    return GetFileCategoryForExtension(path);
}

std::vector<std::wstring> GetAllFileCategories() {
    return {L"Images", L"Text", L"Code", L"Documents", L"Audio", L"Video", L"Archives", L"DiskImages", L"Executables", L"Other"};
}

} // namespace xmf
