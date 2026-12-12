#include "Psi.h"

/*
 * Psi.Search(K, sigma_C, rho; St, EDB)                                     [cf. paper, Algorithm 8]
 * Client:
 *   1: for t = 1 to ep_add:  rho' = [[(add||w_a||t), (add||w_b||t)]];  St_add[t] <- Pi.Search_C(rho')
 *   2: for t = 1 to ep_del:  rho' = [[(del||w_a||t), (del||w_b||t)]];  St_del[t] <- Pi.Search_C(rho')
 *   3: Send St = (St_add, St_del) to the server
 * Server:
 *   4: res_add[t] <- Pi.Search_S(St_add[t], EDB^add_t)
 *   5: res_del[t] <- Pi.Search_S(St_del[t], EDB^del_t)
 *   6: return (res_add, res_del)
 *
 * Each epoch is asked the same question Pi is asked, against its own index. The cost is therefore
 * two tokens per epoch and nothing else: it does not grow with the width of the range, with the
 * number of documents that match, or with the size of the keyword space. It grows only with the
 * number of epochs, which is the number of updates divided by the buffer capacity.
 */

void Psi::Search_client(const tuple<int, int> &range_query, vector<PsiToken> &S_add, vector<PsiToken> &S_del)
{
    // Client Side

    int a = get<0>(range_query);                                                            // The terminal keywords of the range
    int b = get<1>(range_query);

    S_add.clear();
    S_del.clear();

    /* Both terminals must name keywords of the space. A terminal outside it was never written by
     * any epoch, so its token would return nothing and the epoch could not be reconstructed; better
     * to refuse the query here than to answer a short count. A caller translating a range on the
     * attribute's own domain is responsible for clamping it to [0, m-1] first.
     */
    if(a < 0 || a >= m || b < 0 || b >= m)
    {
        cerr << "Error: the range [" << a << ", " << b << "] leaves the keyword space [0, "
             << m - 1 << "]" << endl;
        return;
    }

    S_add.assign(ep_add, PsiToken());
    S_del.assign(ep_del, PsiToken());

    for(int t = 1; t <= ep_add; t++)
    {
        SecByteBlock K_t = Psi_EpochKey(MITRA_.Get_Client_sk(), true, t);

        MITRA_.Search_client_static(to_string(a), Pi_Entries_Per_Keyword, S_add[t - 1].stk_a, &K_t);

        if(a != b)                                                                          // Coinciding terminals read one pair, so one token covers both
        {
            MITRA_.Search_client_static(to_string(b), Pi_Entries_Per_Keyword, S_add[t - 1].stk_b, &K_t);
        }
    }

    for(int t = 1; t <= ep_del; t++)
    {
        SecByteBlock K_t = Psi_EpochKey(MITRA_.Get_Client_sk(), false, t);

        MITRA_.Search_client_static(to_string(a), Pi_Entries_Per_Keyword, S_del[t - 1].stk_a, &K_t);

        if(a != b)
        {
            MITRA_.Search_client_static(to_string(b), Pi_Entries_Per_Keyword, S_del[t - 1].stk_b, &K_t);
        }
    }
}

void Psi::Search_server(const vector<PsiToken> &S_add, const vector<PsiToken> &S_del, vector<PsiRes> &R_add, vector<PsiRes> &R_del)
{
    // Server Side

    R_add.assign(S_add.size(), PsiRes());
    R_del.assign(S_del.size(), PsiRes());

    for(size_t t = 0; t < S_add.size(); t++)
    {
        MITRA_.Search_server(S_add[t].stk_a, R_add[t].res_a);
        MITRA_.Search_server(S_add[t].stk_b, R_add[t].res_b);                               // An empty token list yields an empty result, so no case split
    }

    for(size_t t = 0; t < S_del.size(); t++)
    {
        MITRA_.Search_server(S_del[t].stk_a, R_del[t].res_a);
        MITRA_.Search_server(S_del[t].stk_b, R_del[t].res_b);
    }
}

// Recovers the pair (l, u) that one epoch holds for one terminal keyword
static bool unpack_lu_epoch(Mitra &MITRA_, const bool op, const int w, const int ep, const vector<string> &res, int &l, int &u)
{
    vector<string> entries;
    SecByteBlock K_ep = Psi_EpochKey(MITRA_.Get_Client_sk(), op, ep);
    MITRA_.Search_client_unmask(to_string(w), res, entries, &K_ep);                         // The mask comes off here, at the client

    if(entries.size() != 1)                                                                 // Every keyword was given exactly one entry in every epoch
    {
        cerr << "Error: the keyword " << w << " of epoch " << ep << " returned "
             << entries.size() << " entries instead of 1" << endl;
        return false;
    }

    if(!decode_lu(entries[0], l, u))
    {
        cerr << "Error: the entry of the keyword " << w << " of epoch " << ep << " is "
             << entries[0].size() << " bytes instead of " << Pi_Ind_Width << endl;
        return false;
    }

    return true;
}

// Answers the range against one epoch, which is Pi's reconstruction over that epoch's own pairs
static bool epoch_result(Mitra &MITRA_, const bool op, const int ep, const tuple<int, int> &range_query,
                         const string &Delta1, const string &Delta2, const PsiRes &R, PiResult &out)
{
    int a = get<0>(range_query);
    int b = get<1>(range_query);

    int l_a = 0, u_a = 0, l_b = 0, u_b = 0;

    if(!unpack_lu_epoch(MITRA_, op, a, ep, R.res_a, l_a, u_a))
    {
        return false;
    }

    if(a == b)
    {
        l_b = l_a;                                                                          // Only one token was sent, and both terminals read the same pair
        u_b = u_a;
    }
    else if(!unpack_lu_epoch(MITRA_, op, b, ep, R.res_b, l_b, u_b))
    {
        return false;
    }

    out = Reconstruct(Delta1, Delta2, l_a, u_a, l_b, u_b);

    return true;
}

/*
 * The updates still sitting in the buffer have not been uploaded, so a search that consults only
 * the server answers as of the last offload and misses up to 2B updates -- including, in the
 * ordinary case, whatever the client did a moment ago. The client therefore answers the range over
 * its own buffer as well, which costs O(B) locally and no round trip.
 *
 * Pending deletions are subtracted
 * rather than ignored, because a deletion only reaches the buffer when the document it removes was
 * uploaded in an earlier epoch -- BufferUp cancels it against the pending addition otherwise.
 */
long long Psi::Buffer_Count(const tuple<int, int> &range_query, const string &Delta1, const string &Delta2) const
{
    int a = get<0>(range_query);
    int b = get<1>(range_query);

    long long count = 0;

    for(const auto &entry : buff_add)
    {
        int w = get<1>(entry.second);

        bool above = (Delta1 == ">=") ? (w >= a) : (w > a);
        bool below = (Delta2 == "<=") ? (w <= b) : (w < b);

        if(above && below)
        {
            count = count + 1;
        }
    }

    for(const auto &entry : buff_del)
    {
        int w = get<1>(entry.second);

        bool above = (Delta1 == ">=") ? (w >= a) : (w > a);
        bool below = (Delta2 == "<=") ? (w <= b) : (w < b);

        if(above && below)
        {
            count = count - 1;
        }
    }

    return count;
}

/*
 * The client assembles the answer. Each epoch has returned a run of ranks within its own database,
 * and runs of different epochs are not comparable -- rank 3 of epoch 1 and rank 3 of epoch 2 are
 * different documents. What is defined across epochs is the count, and the deletions are what the
 * additions are counted against:
 *
 *      |result| = sum over add epochs - sum over delete epochs + the buffer's net contribution.
 *
 * The runs themselves are kept, because they are what a client would use to fetch the matching
 * records from each epoch's store.
 */
PsiResult Psi::Search_post(const tuple<int, int> &range_query, const string &Delta1, const string &Delta2,
                           const vector<PsiRes> &R_add, const vector<PsiRes> &R_del)
{
    PsiResult result;

    result.res_add.assign(R_add.size(), PiResult{0, -1, 0});
    result.res_del.assign(R_del.size(), PiResult{0, -1, 0});

    long long total = 0;

    for(size_t t = 0; t < R_add.size(); t++)
    {
        if(epoch_result(MITRA_, true, (int)t + 1, range_query, Delta1, Delta2, R_add[t], result.res_add[t]))
        {
            total = total + result.res_add[t].size;
        }
        else
        {
            result.ok = false;                                                              // An epoch that did not decode leaves `size` short, so say so
        }
    }

    for(size_t t = 0; t < R_del.size(); t++)
    {
        if(epoch_result(MITRA_, false, (int)t + 1, range_query, Delta1, Delta2, R_del[t], result.res_del[t]))
        {
            total = total - result.res_del[t].size;
        }
        else
        {
            result.ok = false;
        }
    }

    result.buffered = Buffer_Count(range_query, Delta1, Delta2);
    result.size     = total + result.buffered;

    return result;
}
