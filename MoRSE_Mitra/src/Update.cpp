#include "MoRSE_Mitra.h"

/*
 * MoRSE.Update(K, st, op, up; EDB)                                         [DSEE_Wang22, Figure 3]
 * Client:
 *   1: Parse up as (w, id)
 *   2: w_0...w_m := [w]_bin
 *   3: for i := 0 to m do
 *   4:     up_i := (w_0...w_i, id)
 *   5:     (st', EDB') <- Sigma.Update(K, st, op, up_i; EDB)
 *   6:     st := st', EDB := EDB'
 *
 * The keyword is written as an (m+1)-bit string, and the document is updated under every prefix of
 * it: the leaf itself and each of its ancestors. The paper's w_0 is a symbol standing for the root
 * rather than a bit of the keyword, and it is realised here as the leading zero that every keyword
 * of a space of size 2^m carries. So the m+1 updates are the m+1 nodes of one root-to-leaf path,
 * not an off-by-one.
 *
 * This log|W| blow-up per update is MoRSE's defining cost, and the paper says so: "MoRSE(Pi) has a
 * log|W| blow-up over Pi for update communication". It is what Psi trades away by buffering.
 */

void MoRSE_Update_client(Mitra &MITRA_, const bool &op, const int &w, const string &ind, const int &m, vector<tuple<string, string>> &u_tokens)
{
    // Client Side

    u_tokens.clear();

    string keyword = bitset<32>(w).to_string().substr(32 - (m + 1));                        // The (m+1)-bit form of the keyword, root symbol included

    string ind_padded = ind;
    ind_Padding(ind_padded, MITRA_.width_ind);                                              // A copy is padded, so the caller's string is left as it was

    for(int i = 0; i <= m; i++)
    {
        tuple<string, string> u_token;

        MITRA_.Update_client(ind_padded, keyword.substr(0, i + 1), op, u_token);            // substr(0, i+1) is the ancestor at depth i+1
        u_tokens.push_back(u_token);
    }
}

void MoRSE_Update_server(Mitra &MITRA_, const vector<tuple<string, string>> &u_tokens)
{
    // Server Side

    for(const auto &u_token : u_tokens)
    {
        MITRA_.Update_server(u_token);
    }
}
