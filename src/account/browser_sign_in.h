#pragma once

#include <windows.h>

#include <atomic>
#include <string>

#include "account/idem_account.h"

// Signing in through the web browser, the way desktop applications do it:
// IdeCAD never sees the password.
//
//   1. IdeCAD listens on this computer (http://127.0.0.1:<port>) and opens the
//      browser on the sign-in page of the Idem Prefa site (auth/idecad.php).
//   2. The person signs in there, on the site.
//   3. The site sends the browser back to http://127.0.0.1:<port>/retour with
//      a one-time code, which IdeCAD exchanges for its token (POST /api/auth).
//
// Two secrets drawn at random protect the round trip: the "state", which must
// come back unchanged, and the "verifier", whose SHA-256 is given to the site
// at the start and without which the code cannot be exchanged.
class BrowserSignIn {
public:
    BrowserSignIn() = default;
    ~BrowserSignIn();
    BrowserSignIn(const BrowserSignIn&) = delete;
    BrowserSignIn& operator=(const BrowserSignIn&) = delete;

    // Draws the secrets and starts listening. Returns false on failure.
    bool Listen();
    // The page to open in the browser. To call after Listen.
    std::wstring PageUrl(const std::wstring& server) const;
    // Waits for the browser to come back, then asks the server for the token.
    // Blocks for minutes: call it from a thread that is not the one of the
    // window. Gives up when "cancelled" becomes true.
    AuthResult Wait(const std::wstring& server, const std::atomic<bool>& cancelled);

private:
    // A Winsock SOCKET, kept as a plain number so that this header does not
    // pull <winsock2.h> into every file that includes it.
    UINT_PTR listener_ = ~static_cast<UINT_PTR>(0);
    bool winsock_ = false;
    int port_ = 0;
    std::string state_;      // 32 hexadecimal digits
    std::string verifier_;   // 64 hexadecimal digits, never leaves IdeCAD before the exchange
    std::string challenge_;  // SHA-256 of the verifier
};
