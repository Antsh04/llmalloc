//
// Created by antsh04 on 6/24/26.
//

#include "segregated_bins.h"
#include<cstdint>
#include<bit>
#include<algorithm>
#include<core/bin_control.h>


void* segregated_bin::allocate(std::size_t sz) {
    //perfecting the size;
    sz=std::bit_ceil(sz);

    uint8_t index= std::max(0,std::countr_zero(sz)-3);
    void* ptr= bin[index].allocate_block();
    return ptr;
}

int segregated_bin::deallocate(void* ptr) {

    std::uintptr_t page_start_addr = reinterpret_cast<std::uintptr_t>(ptr)&(~run_time_variables::mask);



}
