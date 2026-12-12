#include "VH_RSSE.h"

/*
 * VH-RSSE Search(K, Q = [v_l, v_r]; EDB)                                   [Liu et al., Algorithm 4]
 *
 * Subranges lying wholly inside the query are answered from the client's own collection C, with no
 * server interaction at all. Only the two boundary subranges need a token, so at most two tokens go
 * on the wire -- the same count as Pi. The schemes differ in what comes back: L bits per token here
 * against a pair of ceil(log n)-bit integers for Pi.
 *
 * Corrections applied:
 *   (g) the paper derives the key from v_l but computes the token on v_(l-1), so the left boundary
 *       lookup can never match anything BuildIndex stored. Both come from the same keyword here.
 *   (h) when the query lies inside a single subrange the paper appends the two boundary bitmaps as
 *       independent results, where the answer is the run between them.
 *   (l) the paper tests v_l != C_min to decide the left boundary is partial. If v_l falls in the gap
 *       before the subrange that test is true, yet there is no predecessor keyword to subtract. The
 *       test is v_l > C_min, and correspondingly v_r < C_max on the right.
 */

void VH::Search_client(const int v_l, const int v_r, vector<string> &ST, vector<int> &V_kw) const
{
    // Client Side

    ST.clear();
    V_kw.clear();

    int lo_idx, hi_idx;
    LocalSearch(v_l, v_r, lo_idx, hi_idx);

    if(lo_idx > hi_idx || lo_idx >= (int)this->C.size() || hi_idx < 0)
    {
        return;                                                                             // No subrange overlaps the query, so no token is sent
    }

    const bool left_partial  = (v_l > this->C[lo_idx].min);                                 // (l)
    const bool right_partial = (v_r < this->C[hi_idx].max);

    if(left_partial)
    {
        // The smallest keyword of the subrange that reaches v_l, then its predecessor
        auto it = lower_bound(this->v.begin() + this->C[lo_idx].lo,
                              this->v.begin() + this->C[lo_idx].hi + 1, v_l);
        const int p = *(it - 1);                                                            // Exists because v_l > C_min, so the match is not the first keyword

        string K_1_K_2;
        encryptAES(this->Data.client_sk, sha256(to_string(p)), K_1_K_2);                    // (g): key and token both from p
        ST.push_back(sha256(K_1_K_2.substr(16, 16) + to_string(p)));
        V_kw.push_back(p);
    }

    if(right_partial)
    {
        // The largest keyword of the subrange that stays within v_r
        auto it = upper_bound(this->v.begin() + this->C[hi_idx].lo,
                              this->v.begin() + this->C[hi_idx].hi + 1, v_r);
        const int b = *(it - 1);                                                            // Exists because C_min <= v_r

        string K_1_K_2;
        encryptAES(this->Data.client_sk, sha256(to_string(b)), K_1_K_2);
        ST.push_back(sha256(K_1_K_2.substr(16, 16) + to_string(b)));
        V_kw.push_back(b);
    }
}

void VH::Search_server(const vector<string> &ST, vector<string> &RS) const
{
    // Server Side

    RS.clear();

    for(const auto &st : ST)
    {
        string e;

        rocksdb::Status status = this->Data.map->Get(rocksdb::ReadOptions(), st, &e);

        if(!status.ok())
        {
            RS.push_back("");                                                               // Keeps the i-th value at the i-th place
        }
        else
        {
            RS.push_back(e);
        }
    }
}

VHResult VH::Search_post(const int v_l, const int v_r, const vector<int> &V_kw, const vector<string> &RS,
                         vector<pair<string, int>> &I_RS) const
{
    // Client Side

    I_RS.clear();

    VHResult out = {0, -1, 0};

    int lo_idx, hi_idx;
    LocalSearch(v_l, v_r, lo_idx, hi_idx);

    if(lo_idx > hi_idx || lo_idx >= (int)this->C.size() || hi_idx < 0)
    {
        return out;
    }

    const bool left_partial  = (v_l > this->C[lo_idx].min);
    const bool right_partial = (v_r < this->C[hi_idx].max);
    const int  width         = bitmap_bytes(this->L);

    // Remove the masks. The server returned the bitmaps still masked, which is what hides them.
    vector<string> bs_v(RS.size());

    for(size_t i = 0; i < RS.size(); i++)
    {
        if(RS[i].size() != (size_t)width || i >= V_kw.size())
        {
            cerr << "Error: the entry for the keyword at position " << i << " is missing" << endl;
            return out;
        }

        string K_1_K_2;
        encryptAES(this->Data.client_sk, sha256(to_string(V_kw[i])), K_1_K_2);
        bs_v[i] = xorStrings(RS[i], hashSHAKE(K_1_K_2.substr(0, 16) + to_string(V_kw[i]), width));
    }

    size_t k = 0;
    string bs_p, bs_b;

    if(left_partial)
    {
        bs_p = bs_v[k];
        k++;
    }
    if(right_partial)
    {
        bs_b = bs_v[k];
        k++;
    }

    const int t = hi_idx - lo_idx + 1;

    if(t == 1)
    {
        /* (h) One subrange holds the whole query. Both bitmaps are prefixes of the same subrange,
         * so the answer is the run between them, not two separate results.
         */
        const string lower = left_partial  ? bs_p : string(width, '\0');
        const string upper = right_partial ? bs_b : prefix_bitmap(this->C[lo_idx].size, this->L);

        I_RS.push_back(make_pair(xorStrings(upper, lower), this->C[lo_idx].offset));
    }
    else
    {
        const string full_lo = prefix_bitmap(this->C[lo_idx].size, this->L);
        I_RS.push_back(make_pair(left_partial ? xorStrings(bs_p, full_lo) : full_lo,
                                 this->C[lo_idx].offset));

        for(int i = lo_idx + 1; i < hi_idx; i++)                                            // Wholly covered, answered from C without asking the server
        {
            I_RS.push_back(make_pair(prefix_bitmap(this->C[i].size, this->L), this->C[i].offset));
        }

        I_RS.push_back(make_pair(right_partial ? bs_b : prefix_bitmap(this->C[hi_idx].size, this->L),
                                 this->C[hi_idx].offset));
    }

    /* Each pair (bs, phi) marks the documents at global positions phi + j for every set bit j. The
     * subranges are contiguous and ordered, so the union is one run of positions -- the same answer
     * shape Pi returns, which is what lets the two be checked against one ground truth.
     */
    long long start = LLONG_MAX, end = -1, total = 0;

    for(const auto &pr : I_RS)
    {
        int first, last;
        if(!bitmap_run(pr.first, first, last))
        {
            continue;
        }

        if((long long)pr.second + first < start)
        {
            start = (long long)pr.second + first;
        }
        if((long long)pr.second + last > end)
        {
            end = (long long)pr.second + last;
        }

        total = total + bitmap_popcount(pr.first);
    }

    if(total == 0)
    {
        return out;
    }

    out.start = start;
    out.end   = end;
    out.size  = total;

    return out;
}
