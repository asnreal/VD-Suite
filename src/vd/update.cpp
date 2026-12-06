// Asks GitHub once, at start, whether VD Suite has a newer release, so the launcher can say so with a link to it.
// It only reads the release list's newest entry: nothing is downloaded or installed.

#include "net/update.h"

#include "app/log.h"

#include <windows.h>
#include <winhttp.h>

#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr wchar_t kHost[] = L"api.github.com";
constexpr wchar_t kPath[] = L"/repos/asnreal/VD-Suite/releases/latest";
constexpr char kReleases[] = "https://github.com/asnreal/VD-Suite/releases/latest";

std::mutex mutex;
Update found;

std::string Get()
{
    std::string body;
    HINTERNET session = WinHttpOpen(L"VD-Suite", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET connection = session ? WinHttpConnect(session, kHost, INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET request = connection ? WinHttpOpenRequest(connection, L"GET", kPath, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                   : nullptr;
    if (request)
    {
        WinHttpSetTimeouts(request, 5000, 5000, 5000, 10000);
        DWORD status = 0, size = sizeof(status);
        if (WinHttpSendRequest(request, L"Accept: application/vnd.github+json\r\n", static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(request, nullptr) &&
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                WINHTTP_NO_HEADER_INDEX) &&
            status == 200)
        {
            // A release's entry is a few kilobytes. Anything far larger is not one.
            for (DWORD available = 0; WinHttpQueryDataAvailable(request, &available) && available && body.size() < (1u << 20);)
            {
                std::vector<char> chunk(available);
                DWORD read = 0;
                if (!WinHttpReadData(request, chunk.data(), available, &read) || !read)
                    break;
                body.append(chunk.data(), read);
            }
        }
    }
    for (HINTERNET handle : { request, connection, session })
        if (handle)
            WinHttpCloseHandle(handle);
    return body;
}

// "v1.2.3" or "1.2.3" as numbers, missing parts as 0.
std::vector<int> Numbers(const std::string& version)
{
    std::vector<int> numbers;
    size_t at = version.find_first_of("0123456789");
    while (at != std::string::npos && at < version.size() && numbers.size() < 4)
    {
        numbers.push_back(atoi(version.c_str() + at));
        at = version.find_first_not_of("0123456789", at);
        if (at == std::string::npos || version[at] != '.')
            break;
        ++at;
    }
    numbers.resize(4);
    return numbers;
}

void Check()
{
    const std::string json = Get();
    const size_t key = json.find("\"tag_name\"");
    const size_t open = key == std::string::npos ? key : json.find('"', json.find(':', key) + 1);
    const size_t close = open == std::string::npos ? open : json.find('"', open + 1);
    if (close == std::string::npos)
    {
        Log(LogLevel::Info, "Could not check for a newer VD Suite.");
        return;
    }
    const std::string tag = json.substr(open + 1, close - open - 1);
    if (Numbers(tag) <= Numbers(UNISHADE_VERSION))
    {
        Log(LogLevel::Info, "VD Suite is up to date (newest release %s).", tag.c_str());
        return;
    }
    Log(LogLevel::Info, "VD Suite %s is available.", tag.c_str());
    std::lock_guard lock(mutex);
    found = { tag.substr(tag.find_first_of("0123456789")), kReleases, false };
}
} // namespace

void CheckForUpdate()
{
    std::thread(Check).detach();
}

Update AvailableUpdate()
{
    std::lock_guard lock(mutex);
    return found;
}
