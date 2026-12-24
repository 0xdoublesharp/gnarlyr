#include "library/book_text.h"

bool book_text_open(BookText *text, ByteSource source, uint32_t size)
{
    *text = (BookText){.source = source, .size = size};
    return source.read != NULL;
}

uint32_t book_text_align(const BookText *text, uint32_t offset)
{
    return offset < text->size ? offset : text->size;
}

bool book_page_read(const BookText *text, BookFit fit, uint32_t start, BookPage *page)
{
    page->start = start;
    page->end = text->size;
    page->count = 0;
    page->text[0] = '\0';
    return fit.line != NULL;
}

bool book_page_before(const BookText *text, BookFit fit, uint32_t end, BookPage *page)
{
    return book_page_read(text, fit, end, page);
}

uint8_t book_text_percent(const BookText *text, uint32_t offset)
{
    return offset >= text->size ? 100 : 0;
}
