#include "net/http.h"

#include <windows.h>
#include <winhttp.h>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

namespace {

const int kResolveTimeoutMs = 5000;
const int kConnectTimeoutMs = 5000;
const int kTransferTimeoutMs = 10000;
const std::size_t kMaxBody = 1024 * 1024;  // an answer is a few hundred bytes

// Closes a WinHTTP handle when it goes out of scope.
struct Handle {
    HINTERNET value = nullptr;
    ~Handle() {
        if (value) {
            WinHttpCloseHandle(value);
        }
    }
    explicit operator bool() const { return value != nullptr; }
};

}  // namespace

HttpResponse HttpSend(const wchar_t* method, const std::wstring& url,
                      const std::vector<std::wstring>& headers, const std::string& body) {
    HttpResponse response;

    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    URL_COMPONENTS parts = {};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) {
        return response;
    }

    Handle session{WinHttpOpen(L"IdeCAD", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) {
        return response;
    }
    WinHttpSetTimeouts(session.value, kResolveTimeoutMs, kConnectTimeoutMs, kTransferTimeoutMs,
                       kTransferTimeoutMs);

    Handle connection{WinHttpConnect(session.value, host, parts.nPort, 0)};
    if (!connection) {
        return response;
    }
    const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    Handle request{WinHttpOpenRequest(connection.value, method, path[0] ? path : L"/", nullptr,
                                      WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags)};
    if (!request) {
        return response;
    }

    std::wstring headerLines;
    for (const std::wstring& header : headers) {
        headerLines += header + L"\r\n";
    }
    const DWORD bodySize = static_cast<DWORD>(body.size());
    if (!WinHttpSendRequest(request.value,
                            headerLines.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headerLines.c_str(),
                            headerLines.empty() ? 0 : static_cast<DWORD>(-1),
                            body.empty() ? WINHTTP_NO_REQUEST_DATA
                                         : const_cast<char*>(body.data()),
                            bodySize, bodySize, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr)) {
        return response;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                             WINHTTP_NO_HEADER_INDEX)) {
        return response;
    }

    char buffer[4096];
    DWORD read = 0;
    while (WinHttpReadData(request.value, buffer, sizeof(buffer), &read) && read > 0) {
        response.body.append(buffer, read);
        if (response.body.size() > kMaxBody) {
            return HttpResponse();  // not an answer of ours
        }
    }
    response.status = static_cast<int>(status);
    return response;
}
