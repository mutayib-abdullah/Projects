# C++ account manager

A Windows console project for practising file handling, account registration and password verification. The interesting part is password recovery. A user can replace a lost password without the program ever retrieving it.

## Build and run

Use Windows 10 or 11 with MinGW-w64 and a C++17 compiler. In PowerShell, run these commands from the `User-Authentication` folder.

```powershell
g++ -std=c++17 -Wall -Wextra -O2 set75project.cpp -o auth.exe -lbcrypt
.\auth.exe
```

Each invocation performs one action. Use the same working directory for each run and use fictional data.

1. Choose **2** to register. Pick a case-sensitive username of 1–32 letters, numbers, underscores or hyphens, enter an email address and confirm a password of 15–256 bytes. Save the recovery code somewhere private.
2. Run the program again and choose **1** to log in. Enter the username and password.
3. Choose **3** to reset a password. Supply the username, recovery code and a new password. A successful reset issues a new code and invalidates the previous one. Email alone cannot reset a password.

## How it works

- Windows CNG generates fresh 128-bit random salts and a separate 128-bit recovery code. The program stores a verifier for each secret using PBKDF2-HMAC-SHA256 with 600,000 iterations and a 32-byte result. It uses the salt's hexadecimal text as the PBKDF2 salt input.
- A normal Windows console hides password and recovery-code input. The new recovery code appears once on screen, so avoid recording that step in a demo.
- The local file `auth-v2.db` contains usernames, email addresses, the algorithm identifier, salts and derived values. A lock prevents two copies of this program from updating the file at the same time. A temporary file replaces the database only after a complete write.
- This is a learning project for a trusted local user. Anyone with write access to the directory can replace account data. There is no email verification, rate limiting or server-side access control. Losing both the password and recovery code means losing access.

**Older versions** used `loginData.txt`. This version leaves that file untouched and does not import plaintext credentials. Register fresh demo accounts. Keep old files private and do not reuse any passwords previously saved in plaintext.

## Test

Run `python test_auth.py` after compiling. Python 3.9 or later is sufficient. Seven tests use temporary directories and dummy data. They check login, independent hash verification using Python's hashlib, different salts for identical passwords, recovery code rotation, rejected changes, malformed records and legacy file isolation.

## References

- [Microsoft Windows CNG and PBKDF2](https://learn.microsoft.com/en-us/windows/win32/api/bcrypt/nf-bcrypt-bcryptderivekeypbkdf2)
- [OWASP Password Storage Cheat Sheet](https://cheatsheetseries.owasp.org/cheatsheets/Password_Storage_Cheat_Sheet.html)
