#include "../custom_status_transaction.h"
#include <cstdio>
#include <string>

namespace
{
using customstatus::FinishResult;
using customstatus::SaveResult;
struct Run
{
    std::string operations;
    bool prepared = true, replaced = true;
    FinishResult accepted = FinishResult::Committed;
    FinishResult cancelled = FinishResult::Cancelled;
    uint64_t finished = 0;
    SaveResult Commit(uint64_t receipt)
    {
        return customstatus::CommitPreparedSelection(receipt, [&]() {
            operations += 'P';
            return prepared;
        }, [&](uint64_t token, bool ready) {
            operations += ready ? 'F' : 'C';
            finished = token;
            return ready ? accepted : cancelled;
        }, [&]() {
            operations += 'R';
            return replaced;
        });
    }
};

bool Cases()
{
    Run success, denied, disk, stale, invalid, failedReplace, badCancel;
    disk.prepared = badCancel.prepared = false;
    stale.accepted = FinishResult::Stale;
    invalid.accepted = badCancel.cancelled = FinishResult::Invalid;
    failedReplace.replaced = false;
    return success.Commit(9) == SaveResult::Saved && success.operations == "PFR" && success.finished == 9 &&
        denied.Commit(0) == SaveResult::Refused && denied.operations.empty() &&
        disk.Commit(9) == SaveResult::SaveFailed && disk.operations == "PC" && disk.finished == 9 &&
        stale.Commit(9) == SaveResult::Refused && stale.operations == "PF" &&
        invalid.Commit(9) == SaveResult::Refused && invalid.operations == "PF" &&
        failedReplace.Commit(9) == SaveResult::SessionOnly && failedReplace.operations == "PFR" &&
        badCancel.Commit(9) == SaveResult::Refused && badCancel.operations == "PC" && badCancel.finished == 9;
}
}

int main()
{
    if (Cases()) return 0;
    std::fputs("Named settings must promote only after the one exact native receipt commits.\n", stderr);
    return 1;
}
