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
void sub_003708B0(void);
void obiwan_blockres_orig(void);
void sub_003711E0(void);
void obiwan_lock2d_orig(void);
#define OBIWAN_BLOCKRES_void obiwan_blockres_orig(void)
#define OBIWAN_BLOCKRES_ (sub_003708B0)()
#define sub_003708B0(arg) OBIWAN_BLOCKRES_##arg
#define OBIWAN_LOCK2D_void obiwan_lock2d_orig(void)
#define OBIWAN_LOCK2D_ (sub_003711E0)()
#define sub_003711E0(arg) OBIWAN_LOCK2D_##arg
void sub_0036B1D0(void);
void obiwan_vblock_orig(void);
#define OBIWAN_VBLOCK_void obiwan_vblock_orig(void)
#define OBIWAN_VBLOCK_ (sub_0036B1D0)()
#define sub_0036B1D0(arg) OBIWAN_VBLOCK_##arg
void sub_0036AFA0(void);
void obiwan_swap_orig(void);
#define OBIWAN_SWAP_void obiwan_swap_orig(void)
#define OBIWAN_SWAP_ (sub_0036AFA0)()
#define sub_0036AFA0(arg) OBIWAN_SWAP_##arg
#endif
