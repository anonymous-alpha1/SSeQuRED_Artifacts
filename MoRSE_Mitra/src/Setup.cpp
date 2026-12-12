#include "MoRSE_Mitra.h"

/*
 * MoRSE.Setup                                                              [DSEE_Wang22, Figure 3]
 *
 * MoRSE has no setup of its own beyond the underlying scheme's. The binary tree it searches is
 * never built: a node is named by a prefix of the keyword, so the client can address any ancestor
 * of a keyword from the keyword alone, and the server only ever sees the addresses those names
 * produce. The client records the tree's height, which is the bit length of a keyword, and nothing
 * else about the structure.
 *
 * Unlike Pi and Psi, the client state here is not O(1). MITRA keeps a counter per keyword, and
 * MoRSE treats every tree node as a keyword, so the client ends up holding a counter for each of
 * the 2^(m+1) - 1 nodes it has touched. That is inherent to the construction rather than to this
 * instantiation -- FAST stores a state per keyword too -- and it is one of the quantities the
 * comparison against Psi is meant to bring out.
 */

void MoRSE_Setup(Mitra &MITRA_, const int ind_width)
{
    MITRA_.Setup(true);                                                                     // With the client-side map: MoRSE needs MITRA's per-keyword counters
    MITRA_.Set_ind_width(ind_width);
}
