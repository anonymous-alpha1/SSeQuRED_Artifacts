#include "Psi.h"

/*
 * Psi.Setup(1^lambda, _; _)                                                [cf. paper, Algorithm 6]
 * Client:
 *   1: epoch = (ep_add, ep_del) <- (0, 0)
 *   2: buffer = (buff_add, buff_del) <- ({}, {})
 *   3: (K, sigma_C) <- Sigma.KeyGen(1^lambda)
 *   4: Store st <- (K, sigma_C, epoch, buffer)
 *
 * Nothing is sent to the server and nothing is stored there. Psi has no initial database: the first
 * thing the server ever receives is the index of the first epoch, once B updates have accumulated.
 *
 * Sigma is set up with no client-side map. Every epoch writes exactly one entry per keyword, so its
 * counter is 1 for every keyword of the space and carries no information; supplying it at the call
 * instead of storing it is what keeps the client's state to the key, the two epoch counters and the
 * buffer, rather than a counter per keyword per epoch.
 */

void Psi::Setup(const int keyword_space, const int buffer_capacity)
{
    // Client Side

    m        = keyword_space;
    capacity = buffer_capacity;

    ep_add = 0;                                                                             // The epoch that will be uploaded next is ep_op + 1
    ep_del = 0;

    buff_add.clear();
    buff_del.clear();

    if(m < 1)
    {
        cerr << "Error: the keyword space must hold at least one keyword, got " << m << endl;
        m = 1;
    }

    if(capacity < 1)
    {
        cerr << "Error: the buffer capacity must be at least 1, got " << capacity << endl;
        capacity = 1;
    }

    buff_add.reserve(capacity);
    buff_del.reserve(capacity);

    MITRA_.Setup(false);                                                                    // The key is drawn here; no client map, Psi supplies the counters
    MITRA_.Set_ind_width(Pi_Ind_Width);                                                     // An entry is the pair l||u, as in Pi
}
