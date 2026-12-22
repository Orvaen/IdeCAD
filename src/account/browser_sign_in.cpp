// <winsock2.h> must come before <windows.h>, which our own header includes.
#include <winsock2.h>
#include <ws2tcpip.h>

#include "account/browser_sign_in.h"

#include <bcrypt.h>

#include <vector>

#include "core/text.h"

namespace {

const ULONGLONG kWaitMs = 10 * 60 * 1000;  // time left to the person to sign in
const int kPollMs = 250;                   // how often "cancelled" is looked at
const std::size_t kMaxRequest = 8192;

std::string ToHex(const unsigned char* bytes, std::size_t count) {
    static const char digits[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(count * 2);
    for (std::size_t i = 0; i < count; ++i) {
        hex.push_back(digits[bytes[i] >> 4]);
        hex.push_back(digits[bytes[i] & 0x0F]);
    }
    return hex;
}

// Random bytes from Windows, written as hexadecimal digits. Empty on failure.
std::string RandomHex(std::size_t bytes) {
    std::vector<unsigned char> buffer(bytes);
    if (BCryptGenRandom(nullptr, buffer.data(), static_cast<ULONG>(buffer.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        return {};
    }
    return ToHex(buffer.data(), buffer.size());
}

// SHA-256 of a text, as hexadecimal digits. Empty on failure.
std::string Sha256Hex(const std::string& text) {
    std::string hex;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        return hex;
    }
    BCRYPT_HASH_HANDLE hash = nullptr;
    unsigned char digest[32];
    if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(text.data())),
                           static_cast<ULONG>(text.size()), 0) == 0 &&
            BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
            hex = ToHex(digest, sizeof(digest));
        }
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return hex;
}

bool IsHex(const std::string& text, std::size_t length) {
    if (text.size() != length) {
        return false;
    }
    for (const char c : text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
            return false;
        }
    }
    return true;
}

// The value of "name" in "a=1&b=2". Ours are hexadecimal: nothing to decode.
std::string QueryValue(const std::string& query, const std::string& name) {
    std::size_t start = 0;
    while (start < query.size()) {
        std::size_t end = query.find('&', start);
        if (end == std::string::npos) {
            end = query.size();
        }
        const std::string pair = query.substr(start, end - start);
        if (pair.compare(0, name.size() + 1, name + "=") == 0) {
            return pair.substr(name.size() + 1);
        }
        start = end + 1;
    }
    return {};
}

std::string EscapeHtml(const std::string& text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default:  out.push_back(c);
        }
    }
    return out;
}

// The page the browser shows once it is back from the site.
std::string Page(bool success, const std::string& title, const std::string& text) {
    return "<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
           "<title>IdeCAD</title><style>"
           "body{margin:0;min-height:100vh;display:flex;align-items:center;justify-content:center;"
           "background:#1E1E22;color:#E6E4EE;font-family:'Segoe UI',system-ui,sans-serif}"
           "main{max-width:420px;padding:36px 40px;border-radius:10px;background:#2A2A30;"
           "border:1px solid #3A3843;text-align:center}"
           "h1{margin:0 0 10px;font-size:20px;font-weight:600;color:" +
           std::string(success ? "#A394D6" : "#E86A6A") +
           "}p{margin:0;font-size:14px;line-height:1.5;color:#9A98A6}"
           "</style></head><body><main><h1>" +
           EscapeHtml(title) + "</h1><p>" + EscapeHtml(text) + "</p></main></body></html>";
}

void Respond(SOCKET client, const char* status, const std::string& body) {
    const std::string response = std::string("HTTP/1.1 ") + status +
                                 "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " +
                                 std::to_string(body.size()) +
                                 "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + body;
    std::size_t sent = 0;
    while (sent < response.size()) {
        const int count = send(client, response.data() + sent,
                               static_cast<int>(response.size() - sent), 0);
        if (count <= 0) {
            break;
        }
        sent += static_cast<std::size_t>(count);
    }
    shutdown(client, SD_SEND);
}

// Reads the head of a request and returns what follows "GET " on its first
// line ("/retour?code=..."). Empty when it is not a GET we can read.
std::string ReadTarget(SOCKET client) {
    DWORD timeout = 3000;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout),
               sizeof(timeout));
    std::string request;
    char buffer[1024];
    while (request.find("\r\n\r\n") == std::string::npos && request.size() < kMaxRequest) {
        const int count = recv(client, buffer, sizeof(buffer), 0);
        if (count <= 0) {
            break;
        }
        request.append(buffer, static_cast<std::size_t>(count));
    }
    if (request.compare(0, 4, "GET ") != 0) {
        return {};
    }
    const std::size_t end = request.find(' ', 4);
    return end == std::string::npos ? std::string() : request.substr(4, end - 4);
}

AuthResult Failure(AuthResult::Status status, const std::wstring& message) {
    AuthResult result;
    result.status = status;
    result.message = message;
    return result;
}

}  // namespace

BrowserSignIn::~BrowserSignIn() {
    if (listener_ != INVALID_SOCKET) {
        closesocket(listener_);
    }
    if (winsock_) {
        WSACleanup();
    }
}

bool BrowserSignIn::Listen() {
    state_ = RandomHex(16);
    verifier_ = RandomHex(32);
    challenge_ = Sha256Hex(verifier_);
    if (state_.empty() || verifier_.empty() || challenge_.empty()) {
        return false;
    }

    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        return false;
    }
    winsock_ = true;

    listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener_ == INVALID_SOCKET) {
        return false;
    }
    // This computer only, on a port Windows picks among the free ones.
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    int size = sizeof(address);
    if (bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
        listen(listener_, 4) != 0 ||
        getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size) != 0) {
        return false;
    }
    port_ = ntohs(address.sin_port);
    return port_ != 0;
}

std::wstring BrowserSignIn::PageUrl(const std::wstring& server) const {
    std::wstring base = server;
    while (!base.empty() && (base.back() == L'/' || base.back() == L' ')) {
        base.pop_back();
    }
    return base + L"/auth/idecad.php?port=" + std::to_wstring(port_) + L"&etat=" +
           std::wstring(state_.begin(), state_.end()) + L"&defi=" +
           std::wstring(challenge_.begin(), challenge_.end());
}

AuthResult BrowserSignIn::Wait(const std::wstring& server, const std::atomic<bool>& cancelled) {
    const ULONGLONG deadline = GetTickCount64() + kWaitMs;
    while (GetTickCount64() < deadline) {
        if (cancelled.load()) {
            return Failure(AuthResult::Status::Cancelled, L"");
        }
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(listener_, &readable);
        timeval wait = {0, kPollMs * 1000};
        if (select(0, &readable, nullptr, nullptr, &wait) <= 0) {
            continue;
        }
        const SOCKET client = accept(listener_, nullptr, nullptr);
        if (client == INVALID_SOCKET) {
            continue;
        }

        const std::string target = ReadTarget(client);
        const std::size_t question = target.find('?');
        const std::string path = target.substr(0, question);
        const std::string query =
            question == std::string::npos ? std::string() : target.substr(question + 1);
        const std::string code = QueryValue(query, "code");

        // Anything that is not our return, with our state, is turned away and
        // the wait goes on: a browser asking for an icon, another program...
        if (path != "/retour" || QueryValue(query, "etat") != state_ || !IsHex(code, 64)) {
            Respond(client, "404 Not Found",
                    Page(false, "Rien ici",
                         "Cette adresse ne sert qu'\xC3\xA0 la connexion d'IdeCAD."));
            closesocket(client);
            continue;
        }

        AuthResult result = IdemExchangeCode(server, code, verifier_);
        if (result.status == AuthResult::Status::Ok) {
            Respond(client, "200 OK",
                    Page(true, "Vous \xC3\xAAtes connect\xC3\xA9 \xC3\xA0 IdeCAD",
                         "Vous pouvez fermer cet onglet et revenir \xC3\xA0 l'application."));
        } else {
            Respond(client, "200 OK", Page(false, "Connexion impossible", ToUtf8(result.message)));
        }
        closesocket(client);
        return result;
    }
    return Failure(AuthResult::Status::ServerError,
                   L"Personne ne s'est connect\u00E9 depuis le navigateur \u00E0 temps. "
                   L"R\u00E9essayez.");
}
