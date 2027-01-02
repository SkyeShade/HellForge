/* The end of the content list is shared with the standalone fields fixtures. */
#pragma once

#ifndef HF_CUSTOM_STATUS_LOADER
#define CsContent(index, size, out) 0
#endif
static int MoreModContent(uint32_t* index, uint32_t size, HfContent* out)
{
    return AddedRowContent(index, size, out) || BoosterContent(index, size, out) || PatternContent(index, size, out) ||
        CsContent(index, size, out);
}
