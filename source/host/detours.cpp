#include "host/platform.h"

#include <windows.h>
#include <tlhelp32.h>

#include <detours.h>

#include <algorithm>
#include <mutex>
#include <sstream>
#include <utility>
#include <vector>

namespace Strokora::Platform::Windows::Detours {
namespace {

constexpr DWORD ConThreadAccess =
    THREAD_SUSPEND_RESUME |
    THREAD_GET_CONTEXT |
    THREAD_SET_CONTEXT |
    THREAD_QUERY_INFORMATION |
    SYNCHRONIZE;

std::mutex transactionMutex;

bool isExitedThreadError(long errorCode) noexcept {
    return errorCode == ERROR_INVALID_HANDLE ||
           errorCode == ERROR_INVALID_PARAMETER;
}

void resetOriginalSlots(
    const std::vector<Binding>& bindings) noexcept {
    for (const Binding& binding : bindings) {
        if (binding.original)
            *binding.original = binding.target;
    }
}

std::size_t findFailedBinding(
    const std::vector<Binding>& bindings,
    void** failedPointer) noexcept {
    if (!failedPointer)
        return ConNoFailedBinding;

    const auto found = std::find_if(
        bindings.begin(),
        bindings.end(),
        [failedPointer](const Binding& binding) {
            return binding.original == failedPointer;
        });
    return found == bindings.end()
        ? ConNoFailedBinding
        : static_cast<std::size_t>(found - bindings.begin());
}

long abortTransaction(
    const std::vector<Binding>& bindings) noexcept {
    const LONG abortError = DetourTransactionAbort();
    resetOriginalSlots(bindings);
    return abortError;
}

AttemptFailure& appendAttemptFailure(
    AttachResult& result) noexcept {
    const std::size_t index = (std::min)(
        static_cast<std::size_t>(result.failureCount),
        result.failureHistory.size() - 1);
    if (result.failureCount < result.failureHistory.size())
        ++result.failureCount;

    AttemptFailure& failure = result.failureHistory[index];
    failure = {};
    failure.attempt = result.attempts;
    failure.phase = result.phase;
    failure.errorCode = result.errorCode;
    failure.failedBinding = result.failedBinding;
    failure.threadsEnlisted = result.threadsEnlisted;
    failure.threadsEnumerated = result.threadsEnumerated;
    failure.threadsSkipped = result.threadsSkipped;
    failure.transientThreadFailures =
        result.transientThreadFailures;
    return failure;
}

void resetAttemptState(
    AttachResult& result,
    std::uint32_t attempt) noexcept {
    result.isSuccess = false;
    result.phase = Phase::None;
    result.errorCode = NO_ERROR;
    result.failedBinding = ConNoFailedBinding;
    result.attempts = attempt;
    result.threadsEnlisted = 0;
    result.threadsEnumerated = 0;
    result.threadsSkipped = 0;
    result.transientThreadFailures = 0;
}

enum class EnlistOutcome {
    Success,
    Retry,
    Failure,
};

EnlistOutcome enlistProcessThreads(
    AttachResult& result,
    std::vector<UniqueHandle>& enlistedHandles) {
    const DWORD currentProcessId = GetCurrentProcessId();
    const DWORD currentThreadId = GetCurrentThreadId();

    UniqueHandle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0));
    if (!snapshot.isValid()) {
        result.phase = Phase::ThreadSnapshot;
        result.errorCode = static_cast<long>(GetLastError());
        return EnlistOutcome::Failure;
    }

    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    if (!Thread32First(snapshot.get(), &entry)) {
        const DWORD firstError = GetLastError();
        if (firstError == ERROR_NO_MORE_FILES)
            return EnlistOutcome::Success;
        result.phase = Phase::ThreadSnapshot;
        result.errorCode = static_cast<long>(firstError);
        return EnlistOutcome::Failure;
    }

    std::vector<DWORD> threadIds;
    for (;;) {
        if (entry.th32OwnerProcessID == currentProcessId) {
            ++result.threadsEnumerated;
            if (entry.th32ThreadID != currentThreadId)
                threadIds.push_back(entry.th32ThreadID);
        }

        entry.dwSize = sizeof(entry);
        if (Thread32Next(snapshot.get(), &entry))
            continue;

        const DWORD nextError = GetLastError();
        if (nextError == ERROR_NO_MORE_FILES)
            break;
        result.phase = Phase::ThreadSnapshot;
        result.errorCode = static_cast<long>(nextError);
        return EnlistOutcome::Failure;
    }

    enlistedHandles.reserve(threadIds.size());

    LONG error = DetourUpdateThread(GetCurrentThread());
    if (error != NO_ERROR) {
        result.phase = Phase::ThreadEnlist;
        result.errorCode = error;
        if (isExitedThreadError(error)) {
            ++result.transientThreadFailures;
            return EnlistOutcome::Retry;
        }
        return EnlistOutcome::Failure;
    }
    ++result.threadsEnlisted;

    for (const DWORD threadId : threadIds) {
        UniqueHandle thread(OpenThread(
            ConThreadAccess,
            FALSE,
            threadId));
        if (!thread.isValid()) {
            const long openError =
                static_cast<long>(GetLastError());
            if (isExitedThreadError(openError)) {
                ++result.threadsSkipped;
                continue;
            }
            result.phase = Phase::ThreadOpen;
            result.errorCode = openError;
            return EnlistOutcome::Failure;
        }

        const DWORD initialWait =
            WaitForSingleObject(thread.get(), 0);
        if (initialWait == WAIT_OBJECT_0) {
            ++result.threadsSkipped;
            continue;
        }
        if (initialWait == WAIT_FAILED) {
            result.phase = Phase::ThreadOpen;
            result.errorCode = static_cast<long>(GetLastError());
            return EnlistOutcome::Failure;
        }

        error = DetourUpdateThread(thread.get());
        if (error != NO_ERROR) {
            result.phase = Phase::ThreadEnlist;
            result.errorCode = error;
            const DWORD waitResult =
                WaitForSingleObject(thread.get(), 0);
            if (waitResult == WAIT_OBJECT_0 ||
                isExitedThreadError(error) ||
                error == ERROR_ACCESS_DENIED) {
                ++result.transientThreadFailures;
                return EnlistOutcome::Retry;
            }
            return EnlistOutcome::Failure;
        }
        ++result.threadsEnlisted;
        enlistedHandles.push_back(std::move(thread));
    }

    return EnlistOutcome::Success;
}

bool validateBindings(
    const std::vector<Binding>& bindings,
    AttachResult& result) noexcept {
    if (bindings.empty()) {
        result.phase = Phase::Validate;
        result.errorCode = ERROR_INVALID_PARAMETER;
        return false;
    }

    for (std::size_t index = 0; index < bindings.size(); ++index) {
        const Binding& binding = bindings[index];
        if (!binding.original || !binding.target || !binding.detour) {
            result.phase = Phase::Validate;
            result.errorCode = ERROR_INVALID_PARAMETER;
            result.failedBinding = index;
            return false;
        }

        if (*binding.original && *binding.original != binding.target) {
            result.phase = Phase::Validate;
            result.errorCode = ERROR_ALREADY_EXISTS;
            result.failedBinding = index;
            return false;
        }

        for (std::size_t prior = 0; prior < index; ++prior) {
            if (bindings[prior].original == binding.original ||
                bindings[prior].target == binding.target) {
                result.phase = Phase::Validate;
                result.errorCode = ERROR_ALREADY_EXISTS;
                result.failedBinding = index;
                return false;
            }
        }
    }
    return true;
}

}

AttachResult attachBatch(const std::vector<Binding>& bindings) noexcept {
    AttachResult result;
    if (!validateBindings(bindings, result))
        return result;

    std::lock_guard<std::mutex> transactionLock(
        transactionMutex);

    for (std::uint32_t attempt = 1;
         attempt <= ConMaximumTransactionAttempts;
         ++attempt) {
        resetAttemptState(result, attempt);
        result.phase = Phase::Begin;
        result.errorCode = DetourTransactionBegin();
        if (result.errorCode != NO_ERROR) {
            AttemptFailure& failure = appendAttemptFailure(result);
            if (result.errorCode != ERROR_INVALID_OPERATION) {
                failure.isAbortAttempted = true;
                failure.abortErrorCode =
                    abortTransaction(bindings);
                if (failure.abortErrorCode != NO_ERROR) {
                    result.phase = Phase::Abort;
                    result.errorCode = failure.abortErrorCode;
                    result.failedBinding = ConNoFailedBinding;
                }
            }
            return result;
        }

        resetOriginalSlots(bindings);
        for (std::size_t index = 0;
             index < bindings.size();
             ++index) {
            const Binding& binding = bindings[index];
            const LONG attachError = DetourAttach(
                reinterpret_cast<PVOID*>(binding.original), binding.detour);
            if (attachError == NO_ERROR)
                continue;

            result.phase = Phase::Attach;
            result.errorCode = attachError;
            result.failedBinding = index;
            break;
        }

        if (result.phase == Phase::Attach && result.errorCode != NO_ERROR) {
            AttemptFailure& failure = appendAttemptFailure(result);
            failure.isAbortAttempted = true;
            failure.abortErrorCode = abortTransaction(bindings);
            if (failure.abortErrorCode != NO_ERROR) {
                result.phase = Phase::Abort;
                result.errorCode = failure.abortErrorCode;
                result.failedBinding = ConNoFailedBinding;
                return result;
            }

            failure.isRetried =
                failure.errorCode == ERROR_NOT_ENOUGH_MEMORY &&
                attempt < ConMaximumTransactionAttempts;
            if (failure.isRetried) {
                if (!SwitchToThread())
                    Sleep(1);
                continue;
            }
            return result;
        }

        std::vector<UniqueHandle> enlistedHandles;
        EnlistOutcome enlist = EnlistOutcome::Failure;
        try {
            enlist = enlistProcessThreads(
                result, enlistedHandles);
        } catch (...) {
            result.phase = Phase::ThreadEnlist;
            result.errorCode = ERROR_NOT_ENOUGH_MEMORY;
            result.failedBinding = ConNoFailedBinding;
            AttemptFailure& failure = appendAttemptFailure(result);
            failure.isAbortAttempted = true;
            failure.abortErrorCode = abortTransaction(bindings);
            if (failure.abortErrorCode != NO_ERROR) {
                result.phase = Phase::Abort;
                result.errorCode = failure.abortErrorCode;
            }
            return result;
        }
        if (enlist != EnlistOutcome::Success) {
            AttemptFailure& failure = appendAttemptFailure(result);
            failure.isAbortAttempted = true;
            failure.abortErrorCode = abortTransaction(bindings);
            if (failure.abortErrorCode != NO_ERROR) {
                result.phase = Phase::Abort;
                result.errorCode = failure.abortErrorCode;
                result.failedBinding = ConNoFailedBinding;
                return result;
            }
            if (enlist == EnlistOutcome::Retry &&
                attempt < ConMaximumTransactionAttempts) {
                failure.isRetried = true;
                result.failedBinding = ConNoFailedBinding;
                continue;
            }
            return result;
        }

        result.phase = Phase::Commit;
        PVOID* failedPointer = nullptr;
        result.errorCode =
            DetourTransactionCommitEx(&failedPointer);
        result.failedBinding = findFailedBinding(
            bindings,
            reinterpret_cast<void**>(failedPointer));
        if (result.errorCode != NO_ERROR) {
            AttemptFailure& failure = appendAttemptFailure(result);
            failure.isAbortAttempted = true;
            failure.abortErrorCode = NO_ERROR;
            resetOriginalSlots(bindings);
            return result;
        }

        result.isSuccess = true;
        result.phase = Phase::None;
        result.errorCode = NO_ERROR;
        result.failedBinding = ConNoFailedBinding;
        return result;
    }

    return result;
}

Game::HookFailure summarizeFailure(
    const AttachResult& result,
    Game::HookFailureScope scope) noexcept {
    using Reason = Game::HookFailureReason;
    using Location = Game::HookFailureLocation;
    Game::HookFailure summary;
    summary.scope = scope;
    if (result.isSuccess)
        return summary;

    const std::size_t count = (std::min)(
        static_cast<std::size_t>(result.failureCount), result.failureHistory.size());
    const AttemptFailure* last = count ? &result.failureHistory[count - 1] : nullptr;
    const Phase phase = last ? last->phase : result.phase;
    const long error = last ? last->errorCode : result.errorCode;
    summary.rollbackFailed = result.phase == Phase::Abort ||
        (last && last->isAbortAttempted && last->abortErrorCode != NO_ERROR);
    summary.location = Location::Transaction;

    if (phase == Phase::ThreadSnapshot || phase == Phase::ThreadOpen ||
        phase == Phase::ThreadEnlist) {
        summary.location = Location::Threads;
        if (last && last->transientThreadFailures)
            summary.reason = Reason::ThreadStateChanged;
        else if (error == ERROR_ACCESS_DENIED)
            summary.reason = Reason::ThreadAccessDenied;
        else if (phase == Phase::ThreadSnapshot)
            summary.reason = Reason::ThreadSnapshot;
        else if (phase == Phase::ThreadOpen)
            summary.reason = Reason::ThreadOpen;
        else
            summary.reason = Reason::ThreadEnlist;
        return summary;
    }

    if (phase == Phase::Validate) {
        summary.location = Location::Bindings;
        summary.reason = error == ERROR_NOT_ENOUGH_MEMORY ? Reason::OperationAllocation
            : error == ERROR_ALREADY_EXISTS ? Reason::BindingConflict : Reason::InvalidBinding;
        return summary;
    }
    if (phase == Phase::Begin) {
        summary.reason = error == ERROR_INVALID_OPERATION ? Reason::TransactionBusy
            : error == ERROR_ACCESS_DENIED ? Reason::AccessDenied : Reason::TransactionBegin;
        return summary;
    }

    if (phase == Phase::Attach && error == ERROR_INVALID_BLOCK)
        summary.reason = Reason::UnsupportedTarget;
    else if (error == ERROR_NOT_ENOUGH_MEMORY)
        summary.reason = Reason::OperationAllocation;
    if (summary.reason == Reason::Unknown) {
        if (error == ERROR_ACCESS_DENIED)
            summary.reason = Reason::AccessDenied;
        else if (phase == Phase::Commit)
            summary.reason = Reason::TransactionCommit;
        else if (phase == Phase::Abort)
            summary.reason = Reason::TransactionAbort;
    }
    return summary;
}


const char* phaseName(Phase phase) noexcept {
    switch (phase) {
    case Phase::None: return "none";
    case Phase::Validate: return "validate";
    case Phase::Begin: return "begin";
    case Phase::Attach: return "attach";
    case Phase::ThreadSnapshot: return "thread-snapshot";
    case Phase::ThreadOpen: return "thread-open";
    case Phase::ThreadEnlist: return "thread-enlist";
    case Phase::Commit: return "commit";
    case Phase::Abort: return "abort";
    }
    return "unknown";
}

std::string describeError(long errorCode) {
    if (errorCode == NO_ERROR)
        return "success";

    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER |
            FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        static_cast<DWORD>(errorCode),
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<wchar_t*>(&buffer),
        0,
        nullptr);

    std::string message;
    if (length != 0 && buffer) {
        message = Strokora::Platform::Windows::wideToUtf8(
            std::wstring_view(
                buffer, static_cast<std::size_t>(length)));
        while (!message.empty() &&
               (message.back() == '\r' ||
                message.back() == '\n' ||
                message.back() == ' ' ||
                message.back() == '.')) {
            message.pop_back();
        }
    }
    if (buffer)
        LocalFree(buffer);

    if (!message.empty())
        return message;

    std::ostringstream fallback;
    fallback << "Win32 error " << errorCode;
    return fallback.str();
}

std::string describeAttemptFailure(
    const AttemptFailure& failure) {
    std::ostringstream message;
    message << "attempt=" << failure.attempt << '/'
            << ConMaximumTransactionAttempts
            << ", phase=" << phaseName(failure.phase)
            << ", error=" << failure.errorCode
            << " (" << describeError(failure.errorCode) << ')'
            << ", threads=" << failure.threadsEnlisted << '/'
            << failure.threadsEnumerated
            << ", skipped=" << failure.threadsSkipped
            << ", transient="
            << failure.transientThreadFailures
            << ", abort=";
    if (!failure.isAbortAttempted) {
        message << "not-needed";
    } else if (failure.abortErrorCode == NO_ERROR) {
        message << "success";
    } else {
        message << failure.abortErrorCode << " ("
                << describeError(failure.abortErrorCode) << ')';
    }
    message << ", retry=" << (failure.isRetried ? "yes" : "no");

    return message.str();
}

}
