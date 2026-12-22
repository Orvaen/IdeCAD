#pragma once

#include <string>

// The Idem account. IdeCAD is opened with the accounts of the Idem Prefa
// site: the person signs in on the site, in the browser (see
// account/browser_sign_in.h), and IdeCAD receives a token from /api/auth.
// Only the token is kept; the password never comes here.
// The server accepts draftsman accounts only (role "Dessinateur").
//
// Every function that talks to the server blocks for up to a few seconds:
// call them from a thread that is not the one of the window.

struct IdemUser {
    std::wstring login;
    std::wstring firstName;
    std::wstring lastName;
    std::wstring email;  // empty when the account has none
    std::wstring role;  // the word to show, e.g. "Dessinateur"

    // "Jean Dupont", or the login when the account has no name.
    std::wstring DisplayName() const;
};

struct AuthResult {
    enum class Status {
        Ok,
        NotAllowed,      // the account is not a draftsman
        Expired,         // the token is no longer valid: sign in again
        Unreachable,     // no answer from the server
        ServerError,     // an answer we do not understand, or a sign-in not completed
        Cancelled,       // the person gave up signing in
    };
    Status status = Status::Unreachable;
    std::wstring message;     // ready to show, when status is not Ok
    std::string token;        // 64 hexadecimal digits
    long long expiresIn = 0;  // seconds the token is still valid for
    IdemUser user;
};

// POST /api/auth: exchanges the one-time code the browser brought back, and
// the verifier that goes with it, for a token.
AuthResult IdemExchangeCode(const std::wstring& server, const std::string& code,
                            const std::string& verifier);
// GET /api/auth: tells whose token this is and how long it still lasts.
AuthResult IdemCheck(const std::wstring& server, const std::string& token);
// DELETE /api/auth: the server forgets the token.
void IdemSignOut(const std::wstring& server, const std::string& token);

// The token of the session, kept between two runs of the application in the
// user's profile, encrypted by Windows for this Windows account (DPAPI).
bool SaveIdemToken(const std::string& token);
std::string LoadIdemToken();  // empty when there is none
void ForgetIdemToken();
