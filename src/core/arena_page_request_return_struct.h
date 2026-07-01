//
// Created by antsh04 on 6/25/26.
//

#ifndef LLMALLOC_ARENA_PAGE_REQUEST_RETURN_STRUCT_H
#define LLMALLOC_ARENA_PAGE_REQUEST_RETURN_STRUCT_H
#include<core/page_metadata_footer.h>
struct arena_page_request_return {
    page_metadata* active_page;
    page_metadata* partial_page;
    page_metadata* partial_end;
};
#endif //LLMALLOC_ARENA_PAGE_REQUEST_RETURN_STRUCT_H
