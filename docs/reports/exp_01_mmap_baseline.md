# Architectural Decision Record: Memory Allocation Strategy


## ------------------Objective-----------------
    Establish latency averages for user space memory acquisition 
    on linux using mmap via 'MAP_PRIVATE|MAP_ANONYMOUS|MAP_POPULATE'  .

## 2. Test Environment
* **CPU:** INtel i5-13500H, 8-core @ 4.6GHz 
* **OS:** Linux 6.17.0-35-generic #35~24.04.1-Ubuntu
* **System Page Size:** 4096 Bytes (4 KB)
* **Tooling:** Google Benchmark, compiled with `Release` optimizations

## ---------------Methodology--------------
    To maintain metric purity and avoid the syscall overhead and 
    other OS level teardown overhead(due to munmap calls) , we 
    isolated hot path using batch based workflow.
    We utilised Google benchmark as base tool entire metric
    calculations.


### Experiment 1: Small to Large Block Allocation
    Measured Sequential allocations ranging from 4 byte to 2 Mb 
    with a batch size of 64 .


| Allocation Size | Time | CPU Time | True Latency Per Operation |
| :--- | :---: | :---: | :---: |
| **4 Bytes (100 iterations)** | 104,370 ns | 221,157 ns | 1,630.78 ns |
| **8 Bytes (100 iterations)** | 75,121 ns | 171,464 ns | 1,173.77 ns |
| **16 Bytes (100 iterations)** | 78,700 ns | 175,566 ns | 1,229.68 ns |
| **32 Bytes (100 iterations)** | 74,416 ns | 162,723 ns | 1,162.75 ns |
| **64 Bytes (100 iterations)** | 84,195 ns | 176,625 ns | 1,315.55 ns |
| **128 Bytes (100 iterations)** | 76,045 ns | 167,202 ns | 1,188.20 ns |
| **256 Bytes (100 iterations)** | 79,063 ns | 169,473 ns | 1,235.36 ns |
| **512 Bytes (100 iterations)** | 91,108 ns | 191,417 ns | 1,423.57 ns |
| **1 KB (100 iterations)** | 75,822 ns | 168,366 ns | 1,184.72 ns |
| **2 KB (100 iterations)** | 76,081 ns | 167,656 ns | 1,188.76 ns |
| **4 KB (100 iterations)** | 78,158 ns | 170,398 ns | 1,221.23 ns |
| **8 KB (100 iterations)** | 113,142 ns | 227,851 ns | 1,767.85 ns |
| **16 KB (100 iterations)** | 161,496 ns | 282,121 ns | 2,523.38 ns |
| **32 KB (100 iterations)** | 276,869 ns | 459,506 ns | 4,326.08 ns |
| **64 KB (100 iterations)** | 498,094 ns | 757,046 ns | 7,782.71 ns |
| **128 KB (100 iterations)** | 1,111,968 ns | 1,542,214 ns | 17,374.50 ns |
| **256 KB (100 iterations)** | 2,559,837 ns | 3,087,436 ns | 39,997.50 ns |
| **512 KB (100 iterations)** | 5,269,172 ns | 6,208,034 ns | 82,330.80 ns |
| **1 MB (100 iterations)** | 10,498,606 ns | 12,257,263 ns | 164,041.00 ns |
| **2 MB (100 iterations)** | 20,210,066 ns | 23,475,247 ns | 315,782.00 ns |


###### The latency spike in 4 byte allocation is due to program instruction cache warmup and branch predictor initialization.

### Experiment 2: Random Size Allocation(LLm workload)
    Simulated a random workload with 90% of small memroy request 
    ranging between (4b - 512 b) with 10% large requests of 2 Mb.
    This mimics the LLM workload where maximum tokens are of small
    size while occasional token are large.


| Allocation Size | Time | CPU Time | True Latency Per Operation |
| :--- | :---: | :---: | :---: |
| **Anonymous (100 iterations)** | 2,201,911 ns | 2,653,192 ns | 34,404.90 ns |



## Analysis & Conclusions
    ### Experiment 1: We dtermeined that linux kernel has  econstant overhead 
                      allocation latency of 1.23microseconds regardless of 
                      szie of request. Because MMU(memory management unit)
                      operates under physical boundaries of 4Kb , requesting 
                      a memory of 64 byte incurs exact same overhead as 4Kb.

    ### Experiment 2: in this we observed an average per operation latency of
                      34micro second , through this we can deduce that mixing
                      random request together which constantly call mmap for 
                      memory alocation introduce significant overall program
                      latency degradation. 

## Decisions
    To bypass the overhead introduced by constant mmap call overhead ,we will  
    '_pre allocate arena_' architecture for smaller request .
