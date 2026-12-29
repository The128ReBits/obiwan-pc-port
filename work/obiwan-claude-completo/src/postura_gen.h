/* Forced include (/FI) for the generated file that holds 0x1D21F0, the setter
 * of an actor's animation table index. Only the definition becomes
 * obiwan_pose_orig; calls reach the wrapper in postura.c. Same pattern as
 * ambito_gen.h. */
#ifndef OBIWAN_POSTURA_GEN_H
#define OBIWAN_POSTURA_GEN_H

void sub_001D21F0(void);
void obiwan_pose_orig(void);
#define OBIWAN_POSE_void obiwan_pose_orig(void)
#define OBIWAN_POSE_ (sub_001D21F0)()
#define sub_001D21F0(arg) OBIWAN_POSE_##arg

#endif
