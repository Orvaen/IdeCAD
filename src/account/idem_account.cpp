#include "account/idem_account.h"

#include <windows.h>
#include <shlobj.h>
#include <wincrypt.h>

#include <vector>

#include "core/json.h"
#include "core/text.h"
#include "net/http.h"

namespace {

const std::size_t kTokenLength = 64;

std::wstring AuthUrl(std::wstring server) {
    while (!server.empty() && (server.back() == L'/' || server.back() == L' ')) {
        server.pop_back();
    }
    return server + L"/api/auth";
}

// A token is 64 hexadecimal digits: anything else is not sent in a header.
bool WellFormed(const std::string& token) {
    if (token.size() != kTokenLength) {
        return false;
    }
    for (const char c : token) {
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!hex) {
            return false;
        }
    }
    return true;
}

std::wstring Bearer(const std::string& token) {
    return L"Authorization: Bearer " + std::wstring(token.begin(), token.end());
}

// The name of this computer: the site shows it beside the session.
std::wstring ComputerName() {
    wchar_t name[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = MAX_COMPUTERNAME_LENGTH + 1;
    return GetComputerNameW(name, &size) ? std::wstring(name, size) : std::wstring();
}

// Turns an answer of /api/auth into a result. The server always answers
// { "ok": true, "donnees": ... } or { "ok": false, "erreur": { "code", "message" } }.
AuthResult Read(const HttpResponse& response, const std::wstring& server) {
    AuthResult result;
    if (response.status == 0) {
        result.status = AuthResult::Status::Unreachable;
        result.message = L"Le serveur Idem est injoignable (" + server + L").";
        return result;
    }

    JsonValue json;
    const bool parsed = ParseJson(response.body, json);
    const JsonValue* error = parsed ? json.Find("erreur") : nullptr;
    const std::string code = error ? error->String("code") : std::string();

    if (response.status == 200 && parsed) {
        const JsonValue* data = json.Find("donnees");
        const JsonValue* user = data ? data->Find("utilisateur") : nullptr;
        if (user) {
            result.status = AuthResult::Status::Ok;
            result.token = data->String("jeton");  // absent from the answer to a check
            result.expiresIn = static_cast<long long>(data->Number("expire_dans", 0.0));
            result.user.login = FromUtf8(user->String("identifiant"));
            result.user.firstName = FromUtf8(user->String("prenom"));
            result.user.lastName = FromUtf8(user->String("nom"));
            result.user.email = FromUtf8(user->String("email"));
            if (const JsonValue* role = user->Find("role")) {
                result.user.role = FromUtf8(role->String("metier"));
            }
            return result;
        }
    }

    if (response.status == 401 && code == "code_invalide") {
        result.status = AuthResult::Status::ServerError;
        result.message =
            L"La connexion a pris trop de temps ou a d\u00E9j\u00E0 servi. R\u00E9essayez.";
    } else if (response.status == 401) {
        result.status = AuthResult::Status::Expired;
        result.message = L"Votre session a expir\u00E9. Reconnectez-vous.";
    } else if (response.status == 403) {
        result.status = AuthResult::Status::NotAllowed;
        result.message = L"IdeCAD est r\u00E9serv\u00E9 aux comptes Dessinateur.";
    } else if (response.status == 503) {
        result.status = AuthResult::Status::ServerError;
        result.message =
            L"La connexion depuis IdeCAD n'est pas encore install\u00E9e sur ce serveur.";
    } else {
        result.status = AuthResult::Status::ServerError;
        // The server writes its messages for the person in front of the screen.
        const std::wstring said = error ? FromUtf8(error->String("message")) : std::wstring();
        result.message = !said.empty() ? said
                                       : L"R\u00E9ponse inattendue du serveur Idem (HTTP " +
                                             std::to_wstring(response.status) + L").";
    }
    return result;
}

// %LOCALAPPDATA%\IdeCAD\session.bin, or empty when the profile has no such folder.
std::wstring TokenFile(bool createFolder) {
    wchar_t base[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, base))) {
        return {};
    }
    const std::wstring folder = std::wstring(base) + L"\\IdeCAD";
    if (createFolder) {
        CreateDirectoryW(folder.c_str(), nullptr);  // fails when it exists: fine
    }
    return folder + L"\\session.bin";
}

}  // namespace

std::wstring IdemUser::DisplayName() const {
    std::wstring name = firstName;
    if (!name.empty() && !lastName.empty()) {
        name += L" ";
    }
    name += lastName;
    return name.empty() ? login : name;
}

AuthResult IdemExchangeCode(const std::wstring& server, const std::string& code,
                            const std::string& verifier) {
    std::string body =
        "{\"code\":" + JsonQuote(code) + ",\"verificateur\":" + JsonQuote(verifier);
    const std::wstring device = ComputerName();
    if (!device.empty()) {
        body += ",\"appareil\":" + JsonQuote(ToUtf8(L"IdeCAD - " + device));
    }
    body += "}";

    AuthResult result = Read(
        HttpSend(L"POST", AuthUrl(server), {L"Content-Type: application/json"}, body), server);
    if (result.status == AuthResult::Status::Ok && !WellFormed(result.token)) {
        result.status = AuthResult::Status::ServerError;
        result.message = L"Le serveur Idem a r\u00E9pondu sans jeton valide.";
    }
    return result;
}

AuthResult IdemCheck(const std::wstring& server, const std::string& token) {
    if (!WellFormed(token)) {
        AuthResult result;
        result.status = AuthResult::Status::Expired;
        result.message = L"Votre session a expir\u00E9. Reconnectez-vous.";
        return result;
    }
    AuthResult result = Read(HttpSend(L"GET", AuthUrl(server), {Bearer(token)}, {}), server);
    result.token = token;  // the answer to a check does not repeat it
    return result;
}

void IdemSignOut(const std::wstring& server, const std::string& token) {
    if (WellFormed(token)) {
        HttpSend(L"DELETE", AuthUrl(server), {Bearer(token)}, {});
    }
}

bool SaveIdemToken(const std::string& token) {
    const std::wstring file = TokenFile(true);
    if (file.empty() || !WellFormed(token)) {
        return false;
    }
    DATA_BLOB plain = {static_cast<DWORD>(token.size()),
                       reinterpret_cast<BYTE*>(const_cast<char*>(token.data()))};
    DATA_BLOB sealed = {};
    if (!CryptProtectData(&plain, L"IdeCAD session", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &sealed)) {
        return false;
    }
    bool saved = false;
    const HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        saved = WriteFile(handle, sealed.pbData, sealed.cbData, &written, nullptr) &&
                written == sealed.cbData;
        CloseHandle(handle);
    }
    LocalFree(sealed.pbData);
    if (!saved) {
        DeleteFileW(file.c_str());
    }
    return saved;
}

std::string LoadIdemToken() {
    const std::wstring file = TokenFile(false);
    if (file.empty()) {
        return {};
    }
    const HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return {};
    }
    std::vector<BYTE> sealed(4096);
    DWORD read = 0;
    const bool ok = ReadFile(handle, sealed.data(), static_cast<DWORD>(sealed.size()), &read,
                             nullptr) != FALSE;
    CloseHandle(handle);
    if (!ok || read == 0) {
        return {};
    }
    DATA_BLOB in = {read, sealed.data()};
    DATA_BLOB plain = {};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                            &plain)) {
        return {};
    }
    std::string token(reinterpret_cast<const char*>(plain.pbData), plain.cbData);
    SecureZeroMemory(plain.pbData, plain.cbData);
    LocalFree(plain.pbData);
    return WellFormed(token) ? token : std::string();
}

void ForgetIdemToken() {
    const std::wstring file = TokenFile(false);
    if (!file.empty()) {
        DeleteFileW(file.c_str());
    }
}
