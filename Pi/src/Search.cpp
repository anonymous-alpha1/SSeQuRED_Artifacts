#include "Pi.h"

/*
 * Pi.Search(K, sigma_C, rho; SList, EDB)                                   [cf. paper, Algorithm 4]
 * Client:
 *   1: Translate rho as [[w_i, w_j]]
 *   2: SList <- {}
 *   3: stk_i <- Sigma.Search_C(K, sigma_C, w_i)
 *   4: stk_j <- Sigma.Search_C(K, sigma_C, w_j)
 *   5: SList <- SList U {stk_i, stk_j}
 *   6: Send SList to the server
 * Server:
 *   7: res_i <- Sigma.Search_S(stk_i, EDB)
 *   8: res_j <- Sigma.Search_S(stk_j, EDB)
 *   9: return (res_i, res_j)
 *
 * Two tokens answer any range, one per terminal keyword, because a keyword's whole (l, u) pair sits
 * in a single entry. The traffic is therefore the same for a range of width one and a
 * range that spans the whole keyword space, which is the constant search cost claimed for Pi.
 *
 * When the two terminal keywords coincide the second token would repeat the first, so only one is
 * sent -- the paper's "at most two search tokens". Note this does not conceal that the terminals
 * coincide: one token is as visible to the server as two identical ones would have been. It saves
 * the redundant round of work rather than hiding anything.
 */

void Search_client(Mitra &MITRA_, const tuple<int, int> &range_query, vector<string> &stk_a, vector<string> &stk_b)
{
    // Client Side

    int a = get<0>(range_query);                                                            // The two terminal keywords of the range
    int b = get<1>(range_query);

    MITRA_.Search_client_static(to_string(a), Pi_Entries_Per_Keyword, stk_a);               // The counter is known to be 1, so no client state is consulted

    stk_b.clear();

    if(a == b)
    {
        return;                                                                             // The terminals coincide, so the one token already covers both
    }

    MITRA_.Search_client_static(to_string(b), Pi_Entries_Per_Keyword, stk_b);
}

void Search_server(Mitra &MITRA_, const vector<string> &stk_a, const vector<string> &stk_b, vector<string> &res_a, vector<string> &res_b)
{
    // Server Side

    MITRA_.Search_server(stk_a, res_a);
    MITRA_.Search_server(stk_b, res_b);                                                     // An empty token list yields an empty result, so no case split is needed here
}

// Recovers the pair (l, u) of one terminal keyword from what the server returned
static bool unpack_lu(Mitra &MITRA_, const int w, const vector<string> &res, int &l, int &u)
{
    vector<string> entries;
    MITRA_.Search_client_unmask(to_string(w), res, entries);                                // The mask comes off here, at the client

    if(entries.size() != 1)                                                                 // Every keyword was given exactly one entry at setup
    {
        cerr << "Error: the keyword " << w << " returned " << entries.size()
             << " entries instead of 1" << endl;
        return false;
    }

    if(!decode_lu(entries[0], l, u))                                                        // One value, l in the first half and u in the second
    {
        cerr << "Error: the entry of the keyword " << w << " is "
             << entries[0].size() << " bytes instead of " << Pi_Ind_Width << endl;
        return false;
    }

    return true;
}

/*
 * The client holds (l_a, u_a) and (l_b, u_b) and turns them into the answer, which is a run of
 * consecutive ranks of the sorted database:
 *
 *      x >= a  starts at l_a          x <= b  ends at u_b
 *      x >  a  starts at u_a + 1      x <  b  ends at l_b - 1
 *
 * An absent endpoint needs no special treatment. It has u = l - 1, so "> a" collapses to ">= a" and
 * "<= b" collapses to "< b", which is exactly right when no document carries that value.
 *
 * This is kept apart from the unmasking above because Psi needs the same rule: each of its epochs
 * is a database in its own right, and answering a range against one of them is exactly this
 * computation over that epoch's pairs.
 */
PiResult Reconstruct(const string &Delta1, const string &Delta2, const int l_a, const int u_a, const int l_b, const int u_b)
{
    PiResult result = {0, -1, 0};

    long long start = (Delta1 == ">=") ? l_a : (long long)u_a + 1;                          // Delta1 is '>=' or '>'
    long long end   = (Delta2 == "<=") ? u_b : (long long)l_b - 1;                          // Delta2 is '<=' or '<'

    result.start = start;
    result.end   = end;
    result.size  = (end >= start) ? (end - start + 1) : 0;

    return result;
}

PiResult Search_post(Mitra &MITRA_, const tuple<int, int> &range_query, const string &Delta1, const string &Delta2, const vector<string> &res_a, const vector<string> &res_b)
{
    PiResult result = {0, -1, 0};

    int a = get<0>(range_query);
    int b = get<1>(range_query);

    int l_a = 0, u_a = 0, l_b = 0, u_b = 0;

    if(!unpack_lu(MITRA_, a, res_a, l_a, u_a))
    {
        return result;                                                                      // An empty answer, the error has already been reported
    }

    if(a == b)
    {
        l_b = l_a;                                                                          // Only one token was sent, and both terminals read the same pair
        u_b = u_a;
    }
    else if(!unpack_lu(MITRA_, b, res_b, l_b, u_b))                                         // Keyed on a == b, the same test Search_client used, rather than on
    {                                                                                       // res_b being empty, which would also be true for a keyword off the domain
        return result;
    }

    return Reconstruct(Delta1, Delta2, l_a, u_a, l_b, u_b);
}
