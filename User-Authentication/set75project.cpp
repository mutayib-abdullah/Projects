// Windows 10/11, MinGW-w64: g++ -std=c++17 -O2 set75project.cpp -o auth.exe -lbcrypt
// Local learning project. Use dummy accounts and keep the data directory private.
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
using std::string;
using std::runtime_error;
constexpr char database[] = "auth-v2.db";
constexpr char pending[] = "auth-v2.db.tmp";
constexpr char scheme[] = "pbkdf2-sha256:600000";
constexpr ULONGLONG iterations = 600000;
constexpr char digits[] = "0123456789abcdef";

template<size_t N>
string hex(const std::array<UCHAR, N>& bytes) {
    string result;
    result.reserve(2 * N);
    for (UCHAR b : bytes) {
        result += digits[b >> 4];
        result += digits[b & 15];
    }
    return result;
}

string randomToken() {
    std::array<UCHAR, 16> bytes{};
    if (BCryptGenRandom(nullptr, bytes.data(), bytes.size(),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        throw runtime_error("Random generation failed.");
    return hex(bytes);
}

// Each salt is stored and used as 32 ASCII hex characters (128 random bits).
string derive(string& secret, string salt) {
    BCRYPT_ALG_HANDLE h = nullptr;
    if (BCryptOpenAlgorithmProvider(&h, BCRYPT_SHA256_ALGORITHM, nullptr,
                                     BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0)
        throw runtime_error("Cannot initialise SHA-256.");
    std::array<UCHAR, 32> key{};
    NTSTATUS status = BCryptDeriveKeyPBKDF2(
        h, reinterpret_cast<PUCHAR>(secret.data()), static_cast<ULONG>(secret.size()),
        reinterpret_cast<PUCHAR>(salt.data()), static_cast<ULONG>(salt.size()),
        iterations, key.data(), key.size(), 0);
    BCryptCloseAlgorithmProvider(h, 0);
    if (status < 0) throw runtime_error("Password derivation failed.");
    return hex(key);
}

struct Verifier {
    string salt, digest;

    static Verifier create(string& secret) {
        string s = randomToken();
        return {s, derive(secret, s)};
    }
    bool valid() const {
        return salt.size() == 32 && digest.size() == 64 &&
               salt.find_first_not_of(digits) == string::npos &&
               digest.find_first_not_of(digits) == string::npos;
    }
    bool matches(string& secret) const {
        const string actual = derive(secret, salt);
        volatile unsigned diff = 0;
        for (size_t i = 0; i < actual.size(); ++i)
            diff |= actual[i] ^ digest[i];
        return diff == 0;
    }
};

struct Account {
    string email;
    Verifier password, recovery;
};
using Accounts = std::map<string, Account>;

bool validName(const string& name) {
    return !name.empty() && name.size() <= 32 &&
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")
            == string::npos;
}

bool validEmail(const string& email) {
    auto at = email.find('@');
    return email.size() <= 254 && at != string::npos && at > 0 &&
           at + 1 < email.size() && email.rfind('@') == at &&
           email.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._+-@")
               == string::npos;
}

// Only one process may read or update the database at a time.
struct Session {
    HANDLE lock = CreateFileA("auth-v2.db.lock", GENERIC_WRITE, 0, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Session() {
        if (lock == INVALID_HANDLE_VALUE)
            throw runtime_error("Database busy or directory not writable.");
    }
    ~Session() { CloseHandle(lock); }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
};

Accounts load() {
    Accounts users;
    if (GetFileAttributesA(database) == INVALID_FILE_ATTRIBUTES &&
        GetLastError() == ERROR_FILE_NOT_FOUND) return users;
    std::ifstream in(database);
    if (!in) throw runtime_error("Cannot open account data.");
    string line;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        string name, method, extra;
        Account a;
        if (!(row >> name >> a.email >> method >> a.password.salt >> a.password.digest
                  >> a.recovery.salt >> a.recovery.digest) ||
            (row >> extra) || !validName(name) || !validEmail(a.email) ||
            method != scheme || !a.password.valid() || !a.recovery.valid() ||
            !users.emplace(name, a).second)
            throw runtime_error("Invalid account data. No changes made.");
    }
    if (in.bad() || users.empty()) throw runtime_error("Unreadable or empty account data.");
    return users;
}

void save(const Accounts& users) {
    std::ofstream out(pending, std::ios::trunc);
    for (const auto& [name, a] : users)
        out << name << ' ' << a.email << ' ' << scheme << ' '
            << a.password.salt << ' ' << a.password.digest << ' '
            << a.recovery.salt << ' ' << a.recovery.digest << '\n';
    out.close();
    if (!out || !MoveFileExA(pending, database, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw runtime_error("Could not save accounts. Check directory permissions.");
}

string read(const char* prompt, bool hidden = false) {
    std::cout << prompt << std::flush;
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    const bool console = hidden && GetConsoleMode(input, &mode);
    if (console && !SetConsoleMode(input, mode & ~ENABLE_ECHO_INPUT))
        throw runtime_error("Cannot disable console echo.");
    string value;
    bool ok = static_cast<bool>(std::getline(std::cin, value));
    if (console) {
        SetConsoleMode(input, mode);
        std::cout << '\n';
    }
    if (!ok) throw runtime_error("Input cancelled.");
    if (value.size() > 256) throw runtime_error("Input too long.");
    return value;
}

void changeCredentials(Accounts& users, const string& name, const string& email) {
    string password = read("New password (15-256 bytes): ", true);
    if (password.size() < 15) throw runtime_error("Password too short.");
    if (password != read("Confirm password: ", true))
        throw runtime_error("Passwords do not match.");
    string code = randomToken();
    Account fresh{email, Verifier::create(password), Verifier::create(code)};
    users[name] = fresh;
    save(users);
    std::cout << "Account saved. Keep this code private. It is shown only once.\n"
              << "Recovery code: " << code << '\n';
}

int run() {
    std::cout << "Local accounts | C++\n"
              << "1  Log in\n2  Sign up\n3  Reset password\n4  Exit\n";
    string action = read("Choice: ");
    if (action == "4") return 0;
    if (action != "1" && action != "2" && action != "3")
        throw runtime_error("Invalid choice.");
    string name = read("Username: ");
    if (!validName(name)) throw runtime_error("Use 1-32 letters, numbers, _ or -.");
    Session session;
    Accounts users = load();
    auto it = users.find(name);
    if (action == "2") {
        if (it != users.end()) throw runtime_error("Username already taken.");
        string email = read("Email: ");
        if (!validEmail(email)) throw runtime_error("Invalid email.");
        changeCredentials(users, name, email);
    } else if (action == "1") {
        string password = read("Password: ", true);
        if (it == users.end() || !it->second.password.matches(password))
            throw runtime_error("Invalid username or password.");
        std::cout << "Login successful. Welcome, " << name << "!\n";
    } else {
        string code = read("Recovery code: ", true);
        if (it == users.end() || !it->second.recovery.matches(code))
            throw runtime_error("Invalid username or recovery code.");
        changeCredentials(users, name, it->second.email);
    }
    return 0;
}
}  // namespace

int main() {
    try {
        return run();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
