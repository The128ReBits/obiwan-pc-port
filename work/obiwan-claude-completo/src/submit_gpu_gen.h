/* Keep generated call sites bound to the native wrapper while renaming
 * the generated definition. The original is the fallback for other modes. */
#ifndef OBIWAN_SUBMIT_GPU_GEN_H
#define OBIWAN_SUBMIT_GPU_GEN_H
void sub_00370430(void);
void obiwan_flush_orig(void);
void sub_00370460(void);
void obiwan_kickoff_orig(void);
void sub_003705B0(void);
void obiwan_fence_orig(void);
#define OBIWAN_FLUSH_void obiwan_flush_orig(void)
#define OBIWAN_FLUSH_ (sub_00370430)()
#define sub_00370430(arg) OBIWAN_FLUSH_##arg
#define OBIWAN_KICKOFF_void obiwan_kickoff_orig(void)
#define OBIWAN_KICKOFF_ (sub_00370460)()
#define sub_00370460(arg) OBIWAN_KICKOFF_##arg
#define OBIWAN_FENCE_void obiwan_fence_orig(void)
#define OBIWAN_FENCE_ (sub_003705B0)()
#define sub_003705B0(arg) OBIWAN_FENCE_##arg
#endif
