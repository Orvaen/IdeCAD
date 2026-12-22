#pragma once

#include <string>
#include <vector>

// One HTTP request, sent with Windows' own client (WinHTTP): nothing to
// install beside the application.
struct HttpResponse {
    int status = 0;    // HTTP status; 0 when the server could not be reached
    std::string body;  // as received (UTF-8 for JSON)
};

// "url" is complete (http://host:port/path or https://...). Each header is a
// line "Name: value". Blocks until the answer or a timeout of a few seconds:
// call it from a thread that is not the one of the window.
HttpResponse HttpSend(const wchar_t* method, const std::wstring& url,
                      const std::vector<std::wstring>& headers, const std::string& body);
