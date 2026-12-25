#pragma once
#include <QByteArray>
#include <QString>

// Password-encrypted backup blobs (v3.2).
// Format: "LVENC1" || salt[16] || iv[16] || AES-256-CBC ciphertext (PKCS7),
// key = PBKDF2-HMAC-SHA256(password UTF-8, salt, 100000 iterations, 32 bytes).
// The AES primitive comes from Windows CNG (BCrypt); returns empty on failure
// (wrong password, corrupt data, or non-Windows build).
QByteArray lvEncrypt(const QByteArray& plain, const QString& password);
QByteArray lvDecrypt(const QByteArray& blob, const QString& password);
bool lvIsEncrypted(const QByteArray& blob);
