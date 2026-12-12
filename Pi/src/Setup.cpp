#include "Pi.h"

/*
 * Pi.Setup(K, sigma_C, DB; EDB)                                            [cf. paper, Algorithm 3]
 * Client:
 *   1: (K, sigma_C) <- Sigma.KeyGen(1^lambda)
 *   2: DB~ <- DB-Conversion_s(DB)
 *   3: EDB <- Sigma.Setup_C(K, sigma_C, DB~)
 *   4: Store (K, sigma_C)
 *   5: Send EDB to the server
 * Server:
 *   6: Store EDB
 *
 * MITRA has no bulk Setup that ingests a whole database, so EDB is built the standard way, by an
 * Update per tuple of DB~. Here that is one Update per keyword, carrying l||u in a single value.
 * Position inside that value is what distinguishes the two, which matters because a keyword absent
 * from the database has u = l - 1, so the pair cannot be recovered by comparing the halves.
 *
 * Every keyword of the keyword space gets its entry, present in the database or not. So EDB holds
 * exactly m entries whatever n is, and MITRA's FileCnt[w] equals 1 uniformly. That is what
 * hides the volume: a keyword that matches no document is indistinguishable from one that matches
 * half the database. It is also why the client state is O(1) here rather than MITRA's usual
 * O(|W| log|D|), since a counter that is always 1 carries no information and need not be kept.
 *
 * That last point is realised rather than merely observed: MITRA is set up with no client map at
 * all, and the counters are supplied to Update_client_static. The client ends up holding the key
 * and nothing else, which is the constant client storage the paper claims.
 */

void Setup(Mitra &MITRA_, const vector<tuple<string, int>> &D, const int m)
{
    // Client Side

    MITRA_.Setup(false);                                                                    // No client-side map: Pi supplies the counters itself
    MITRA_.Set_ind_width(Pi_Ind_Width);                                                     // A rank needs ceil(log n) bits, not a padded document identifier

    vector<tuple<int, int>> e_s = DB_Conversion(D, m);

    for(int i = 0; i < m; i++)
    {
        int l = get<0>(e_s[i]);
        int u = get<1>(e_s[i]);

        string keyword = to_string(i);

        tuple<string, string> u_token;

        MITRA_.Update_client_static(encode_lu(l, u), keyword, true, 1, u_token);            // The pair (l_i, u_i) is one entry under w_i
        MITRA_.Update_server(u_token);
    }
}
