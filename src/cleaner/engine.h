#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Run only on a dedicated synchronous worker, never while impersonating.
   No UI, process launch, policy change or persistent state. Both outputs required.
   Signed change in available physical bytes is defined only when *sampleValid != 0.
   0 success, 1 insufficient privilege, 4 operation failed, 5 invalid sample.
   Caller implements 2 (busy) and 3 (cross-instance mutex could not be acquired). */
int tb_cleaner_run(long long* availableDelta, int* sampleValid);
#ifdef __cplusplus
}
#endif
