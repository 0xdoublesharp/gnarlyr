#include "bookmarks_format.h"
#include "core/bytes.h"
#include "core/record.h"
#include "playback/bookmarks.h"

static void encode_record(Bookmark bookmark, uint8_t *record)
{
    bytes_put_le32(record + KEY_OFFSET, bookmark.key);
    bytes_put_le32(record + TRACK_OFFSET, bookmark.track_key);
    bytes_put_le32(record + POSITION_OFFSET, bookmark.position_ms);
    bytes_put_le16(record + CHAPTER_OFFSET, bookmark.chapter);
    record[FLAGS_OFFSET] = bookmark.flags;
    record[FLAGS_OFFSET + 1] = 0;
}

uint32_t bookmarks_encode(const Bookmarks *bookmarks, uint8_t *bytes)
{
    record_begin(bytes, &KIND);
    bytes_put_le16(bytes + COUNT_FIELD, bookmarks->count);
    bytes_put_le32(bytes + COUNT_FIELD + 2, 0);
    for (uint16_t index = 0; index < bookmarks->count; index++) {
        encode_record(bookmarks->entries[index],
                      bytes + RECORDS_FIELD + (uint32_t)index * BOOKMARK_RECORD_SIZE);
    }
    uint32_t checksum_field = RECORDS_FIELD + (uint32_t)bookmarks->count * BOOKMARK_RECORD_SIZE;
    record_seal(bytes, checksum_field);
    return checksum_field + CHECKSUM_SIZE;
}
