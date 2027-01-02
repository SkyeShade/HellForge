#pragma once
#include <cstdint>

namespace customstatus
{
enum class FinishResult { Invalid, Committed, Cancelled, Stale };
enum class SaveResult { Refused, SaveFailed, SessionOnly, Saved };

/* Live receipts need a physical source incarnation and active definition. Neither belongs in the saved record. */
struct EditStamp { uint64_t source = 0, generation = 0; uint32_t definition = 0; };

/* The staged bytes are not editor-settings.json until the same native receipt has positively committed.
 * On STALE no path is promoted. A failed final rename reflects a session-only change, not a failed native write. */
template<class PrepareFile, class FinishReceipt, class PromoteFile>
SaveResult CommitPreparedSelection(uint64_t receipt, PrepareFile&& prepare, FinishReceipt&& finish, PromoteFile&& promote)
{
    if (!receipt) return SaveResult::Refused;
    if (!prepare())
        return finish(receipt, false) == FinishResult::Cancelled ? SaveResult::SaveFailed : SaveResult::Refused;
    if (finish(receipt, true) != FinishResult::Committed) return SaveResult::Refused;
    return promote() ? SaveResult::Saved : SaveResult::SessionOnly;
}
}
