#include "MoRSE_Mitra.h"

/*
 * MoRSE.Search(K, st, q; EDB)                                              [DSEE_Wang22, Figure 3]
 * Client:
 *   1: Parse q as [a, b]
 *   2: CSet <- GetBRC_m(a, b)
 *   3: RSet <- {}
 *   4: for tau in CSet do
 *   5:     ((st', R); (EDB', R)) <- Sigma.Search(K, st, tau; EDB)
 *   6:     RSet := RSet U R
 *   7: endfor
 *   8: return RSet
 *
 * The cover is disjoint, so a document whose keyword lies in the range is returned under exactly
 * one covering node and the union needs no de-duplication.
 *
 * The cost is the shape of the cover: one token list per covering node, and each node returns every
 * document beneath it. So both the token count and the response grow with the range -- the token
 * count as log of the range width, the response as the number of matches. That is the comparison
 * against Psi, whose response is two entries per epoch whatever the range covers.
 */

void MoRSE_Search_client(Mitra &MITRA_, const tuple<int, int> &range_query, const int &m, vector<string> &CSet, vector<vector<string>> &S)
{
    // Client Side

    CSet = GetBRCm(range_query, m);

    S.assign(CSet.size(), vector<string>());

    for(size_t i = 0; i < CSet.size(); i++)
    {
        MITRA_.Search_client(CSet[i], S[i]);                                                // One MITRA token list per covering node
    }
}

void MoRSE_Search_server(Mitra &MITRA_, const vector<vector<string>> &S, vector<vector<string>> &R)
{
    // Server Side

    R.assign(S.size(), vector<string>());

    for(size_t i = 0; i < S.size(); i++)
    {
        MITRA_.Search_server(S[i], R[i]);                                                   // The values come back masked, as MITRA is response-hiding
    }
}

/*
 * The client removes the masks and resolves the deletions, one covering node at a time, then takes
 * the union. With a response-revealing backend such as FAST this work happens at the server and
 * this phase does not exist; with MITRA it is the client's, which is the point of response hiding
 * and the reason the server never learns which documents the range matched.
 */
void MoRSE_Search_post(Mitra &MITRA_, const vector<string> &CSet, const vector<vector<string>> &R, vector<string> &search_result)
{
    // Client Side

    search_result.clear();

    if(CSet.size() != R.size())
    {
        cerr << "Error: the server answered " << R.size() << " covering nodes but "
             << CSet.size() << " were asked" << endl;
        return;
    }

    for(size_t i = 0; i < CSet.size(); i++)
    {
        vector<string> node_result;

        MITRA_.Search_client_unmask(CSet[i], R[i], node_result);                            // Unmasks, and cancels each deletion against its addition

        for(string ind : node_result)
        {
            ind_Depadding(ind);
            search_result.push_back(ind);
        }
    }
}
