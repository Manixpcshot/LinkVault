#include "crypto.h"
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <cstring>

namespace {

// ---- HMAC-SHA256 + PBKDF2 (only one 32-byte block is ever needed) ----
QByteArray hmacSha256(const QByteArray& key, const QByteArray& msg) {
    QByteArray k = key;
    if (k.size() > 64) k = QCryptographicHash::hash(k, QCryptographicHash::Sha256);
    k.resize(64, '\0');
    QByteArray inner;
    inner.reserve(64 + msg.size());
    for (int i = 0; i < 64; ++i) inner.append(char(uchar(k[i]) ^ 0x36));
    inner += msg;
    const QByteArray ih = QCryptographicHash::hash(inner, QCryptographicHash::Sha256);
    QByteArray outer;
    outer.reserve(64 + ih.size());
    for (int i = 0; i < 64; ++i) outer.append(char(uchar(k[i]) ^ 0x5c));
    outer += ih;
    return QCryptographicHash::hash(outer, QCryptographicHash::Sha256);
}

QByteArray pbkdf2(const QByteArray& password, const QByteArray& salt, int iterations) {
    QByteArray block = salt;
    block.append(char(0)); block.append(char(0)); block.append(char(0)); block.append(char(1));  // INT(1) BE
    QByteArray u = hmacSha256(password, block);
    QByteArray t = u;
    for (int i = 1; i < iterations; ++i) {
        u = hmacSha256(password, u);
        for (int j = 0; j < t.size(); ++j) t[j] = char(uchar(t[j]) ^ uchar(u[j]));
    }
    return t;   // 32 bytes
}

QByteArray randomBytes(int n) {
    QByteArray out(n, '\0');
    auto* rng = QRandomGenerator::system();
    for (int i = 0; i < n; i += 4) {
        const quint32 v = rng->generate();
        for (int j = 0; j < 4 && i + j < n; ++j) out[i + j] = char((v >> (8 * j)) & 0xff);
    }
    return out;
}

const char* kMagic = "LVENC1";
constexpr int kSaltLen = 16, kIvLen = 16, kHeader = 6 + 16 + 16;
constexpr int kIterations = 100000;

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <bcrypt.h>

QByteArray aesCbc(bool encrypt, const QByteArray& input, const QByteArray& key, const QByteArray& iv) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return {};
    QByteArray result;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    struct Guard {
        BCRYPT_ALG_HANDLE alg = nullptr;
        BCRYPT_KEY_HANDLE key = nullptr;
        void* obj = nullptr;
        ~Guard() {
            if (key) BCryptDestroyKey(key);
            if (obj) HeapFree(GetProcessHeap(), 0, obj);
            if (alg) BCryptCloseAlgorithmProvider(alg, 0);
        }
    } guard;
    guard.alg = hAlg;

    if (BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE,
                          reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_CBC)),
                          sizeof(BCRYPT_CHAIN_MODE_CBC), 0) != 0)
        return {};
    ULONG objLen = 0, cbProp = 0;
    if (BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cbProp, 0) != 0)
        return {};
    guard.obj = HeapAlloc(GetProcessHeap(), 0, objLen);
    if (!guard.obj) return {};
    if (BCryptGenerateSymmetricKey(hAlg, &hKey, reinterpret_cast<PUCHAR>(const_cast<char*>(key.constData())),
                                   ULONG(key.size()), reinterpret_cast<PUCHAR>(guard.obj), objLen, 0) != 0)
        return {};
    guard.key = hKey;

    ULONG cbResult = 0;
#ifndef BCRYPT_BLOCK_PADDING
#  define BCRYPT_BLOCK_PADDING (0x00000001)
#endif
    // BCRYPT_BLOCK_PADDING = PKCS7 padding on the final block (also validates it on decrypt,
    // which is what makes a wrong password fail cleanly instead of returning garbage).
    const auto call = [&](PUCHAR out, ULONG outLen, ULONG* written) -> NTSTATUS {
        return encrypt
            ? BCryptEncrypt(hKey, reinterpret_cast<PUCHAR>(const_cast<char*>(input.constData())),
                            ULONG(input.size()), nullptr,
                            reinterpret_cast<PUCHAR>(const_cast<char*>(iv.constData())), ULONG(iv.size()),
                            out, outLen, written, BCRYPT_BLOCK_PADDING)
            : BCryptDecrypt(hKey, reinterpret_cast<PUCHAR>(const_cast<char*>(input.constData())),
                            ULONG(input.size()), nullptr,
                            reinterpret_cast<PUCHAR>(const_cast<char*>(iv.constData())), ULONG(iv.size()),
                            out, outLen, written, BCRYPT_BLOCK_PADDING);
    };
    if (call(nullptr, 0, &cbResult) != 0 || cbResult == 0) return {};
    result.resize(int(cbResult));
    ULONG written = 0;
    if (call(reinterpret_cast<PUCHAR>(result.data()), cbResult, &written) != 0) return {};
    result.resize(int(written));
    return result;
}
#else
QByteArray aesCbc(bool, const QByteArray&, const QByteArray&, const QByteArray&) { return {}; }
#endif

} // namespace

bool lvIsEncrypted(const QByteArray& blob) {
    return blob.size() > kHeader && blob.startsWith(kMagic);
}

QByteArray lvEncrypt(const QByteArray& plain, const QString& password) {
    if (password.isEmpty() || plain.isEmpty()) return {};
    const QByteArray salt = randomBytes(kSaltLen);
    const QByteArray iv = randomBytes(kIvLen);
    const QByteArray key = pbkdf2(password.toUtf8(), salt, kIterations);
    const QByteArray cipher = aesCbc(true, plain, key, iv);
    if (cipher.isEmpty()) return {};
    QByteArray out(kMagic);
    out += salt;
    out += iv;
    out += cipher;
    return out;
}

QByteArray lvDecrypt(const QByteArray& blob, const QString& password) {
    if (password.isEmpty() || !lvIsEncrypted(blob) || (blob.size() - kHeader) % 16 != 0) return {};
    const QByteArray salt = blob.mid(6, kSaltLen);
    const QByteArray iv = blob.mid(6 + kSaltLen, kIvLen);
    const QByteArray key = pbkdf2(password.toUtf8(), salt, kIterations);
    return aesCbc(false, blob.mid(kHeader), key, iv);
}
