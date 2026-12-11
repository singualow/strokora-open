#include "host/platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

namespace Strokora::Platform::Windows {
namespace {

using AlgorithmHandle = UniqueBcryptAlgorithmHandle;
using HashHandle = UniqueBcryptHashHandle;

void setError(std::string* error, std::string value) {
    if (error)
        *error = std::move(value);
}

std::string ntError(const char* operation, NTSTATUS status) {
    return std::string(operation) + " failed (NTSTATUS " +
        std::to_string(static_cast<long>(status)) + ")";
}

bool startSha256(
    AlgorithmHandle& algorithm,
    HashHandle& hash,
    std::vector<std::uint8_t>& object,
    std::string* error) {
    NTSTATUS status = BCryptOpenAlgorithmProvider(
        algorithm.put(), BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status < 0) {
        setError(
            error,
            ntError("BCryptOpenAlgorithmProvider(SHA-256)", status));
        return false;
    }

    DWORD objectSize = 0;
    DWORD copied = 0;
    status = BCryptGetProperty(
        algorithm.get(),
        BCRYPT_OBJECT_LENGTH,
        reinterpret_cast<PUCHAR>(&objectSize),
        sizeof(objectSize),
        &copied,
        0);
    if (status < 0 || objectSize == 0) {
        setError(error, ntError("BCryptGetProperty(SHA-256)", status));
        return false;
    }

    object.resize(objectSize);
    status = BCryptCreateHash(
        algorithm.get(),
        hash.put(),
        object.data(),
        static_cast<ULONG>(object.size()),
        nullptr,
        0,
        0);
    if (status < 0) {
        setError(error, ntError("BCryptCreateHash(SHA-256)", status));
        return false;
    }
    return true;
}

bool finishSha256(
    BCRYPT_HASH_HANDLE hash,
    Sha256Digest& digest,
    std::string* error) {
    const NTSTATUS status = BCryptFinishHash(
        hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
    if (status < 0) {
        setError(error, ntError("BCryptFinishHash(SHA-256)", status));
        return false;
    }
    return true;
}

}

bool sha256(
    const std::uint8_t* bytes,
    std::size_t size,
    Sha256Digest& digest,
    std::string* error) {
    digest.fill(0);
    if (!bytes && size != 0) {
        setError(error, "SHA-256 input pointer is null");
        return false;
    }

    AlgorithmHandle algorithm;
    HashHandle hash;
    std::vector<std::uint8_t> object;
    if (!startSha256(algorithm, hash, object, error))
        return false;

    std::size_t offset = 0;
    while (offset < size) {
        const std::size_t count = (std::min)(
            size - offset,
            static_cast<std::size_t>((std::numeric_limits<ULONG>::max)()));
        const NTSTATUS status = BCryptHashData(
            hash.get(),
            const_cast<PUCHAR>(bytes + offset),
            static_cast<ULONG>(count),
            0);
        if (status < 0) {
            setError(error, ntError("BCryptHashData(SHA-256)", status));
            return false;
        }
        offset += count;
    }
    return finishSha256(hash.get(), digest, error);
}

bool sha256File(
    const std::wstring& path,
    Sha256Digest& digest,
    std::string* error) {
    digest.fill(0);
    UniqueHandle file(CreateFileW(
        path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr));
    if (!file.isValid()) {
        setError(error, "CreateFileW failed (Win32 " +
            std::to_string(GetLastError()) + ")");
        return false;
    }

    AlgorithmHandle algorithm;
    HashHandle hash;
    std::vector<std::uint8_t> object;
    if (!startSha256(algorithm, hash, object, error))
        return false;

    std::vector<std::uint8_t> buffer(64u * 1024u);
    for (;;) {
        DWORD read = 0;
        if (!ReadFile(
                file.get(),
                buffer.data(),
                static_cast<DWORD>(buffer.size()),
                &read,
                nullptr)) {
            setError(error, "ReadFile failed (Win32 " +
                std::to_string(GetLastError()) + ")");
            return false;
        }
        if (read == 0)
            break;
        const NTSTATUS status = BCryptHashData(
            hash.get(), buffer.data(), read, 0);
        if (status < 0) {
            setError(error, ntError("BCryptHashData(file)", status));
            return false;
        }
    }
    return finishSha256(hash.get(), digest, error);
}

}
