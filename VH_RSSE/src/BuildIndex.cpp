#include "VH_RSSE.h"

/*
 * VH-RSSE BuildIndex(K, DB)                            [Liu et al., Algorithm 3; corrected as
 *                                                       Algorithm 9 of ssequred.pdf]
 *
 * Six defects of the published Algorithm 3 are corrected here, each marked below with its label:
 *   (a) the keyword opening a new subrange was appended to vlist only in the if branch, so every
 *       subrange after the first lost its first keyword and that keyword got no EDB entry;
 *   (b) the closed subrange's size was read from I*[v_i], which is not assigned until later;
 *   (c) the offset advanced by |I_i| instead of by the size of the subrange just closed;
 *   (d) the final subrange was never appended to C;
 *   (e) the encryption loop swept the integer span [min, max] rather than the keywords present;
 *   (f) the bitmap was built from an undefined field C^(ct)_ind.
 *
 * Only the accumulated sizes are needed, never the identifier sets themselves. Each document
 * carries exactly one value of the range attribute, so the sets I_i are disjoint and the
 * accumulation |I*[v_i]| = |I_i| + |I*[v_(i-1)]| is a running sum.
 */

void VH::BuildIndex(const vector<tuple<string, int>> &D)
{
    // Client Side

    // Line 1: parse DB into the inverted index I = (v_i, I_i), which for us is the distinct values
    // in ascending order together with their volumes.
    map<int, int> counts;
    for(const auto &d : D)
    {
        counts[get<1>(d)] = counts[get<1>(d)] + 1;
    }

    this->v.clear();
    vector<int> I_size;

    for(const auto &c : counts)
    {
        this->v.push_back(c.first);
        I_size.push_back(c.second);
    }

    const int m = (int)this->v.size();

    if(m == 0)
    {
        return;
    }

    vector<int> star(m, 0);                                                                 // star[i] = |I*[v_i]|, the accumulation within v_i's own subrange

    this->C.clear();

    int phi = 0;                                                                            // The offset of the current subrange in the global document order
    int lo  = 0;                                                                            // Index of the first keyword of the current subrange

    for(int i = 0; i < m; i++)
    {
        int previous = (i == lo) ? 0 : star[i - 1];                                          // |I*[v_(i-1)]|, which is 0 at the head of a subrange

        if(previous + I_size[i] <= this->L)
        {
            star[i] = I_size[i] + previous;
        }
        else
        {
            Subrange s;                                                                     // (b): the closed subrange has size |I*[v_(i-1)]|, not |I*[v_i]|
            s.size   = star[i - 1];
            s.offset = phi;
            s.lo     = lo;
            s.hi     = i - 1;
            s.min    = this->v[lo];
            s.max    = this->v[i - 1];
            this->C.push_back(s);

            phi = phi + star[i - 1];                                                        // (c): advance by the size of the subrange just closed
            lo  = i;
            star[i] = I_size[i];                                                            // The new subrange starts here
        }
    }                                                                                       // (a): nothing is appended per branch; membership is the index range [lo, hi]

    // (d): close the final subrange, which the paper's loop drops
    {
        Subrange s;
        s.size   = star[m - 1];
        s.offset = phi;
        s.lo     = lo;
        s.hi     = m - 1;
        s.min    = this->v[lo];
        s.max    = this->v[m - 1];
        this->C.push_back(s);
    }

    BuildTree();

    // Encrypt. For every keyword actually present in each subrange -- (e) -- store the accumulated
    // prefix bitmap -- (f) -- masked under a key derived from that same keyword.
    for(size_t ct = 0; ct < this->C.size(); ct++)
    {
        for(int i = this->C[ct].lo; i <= this->C[ct].hi; i++)
        {
            int value = this->v[i];

            string K_1_K_2;
            encryptAES(this->Data.client_sk, sha256(to_string(value)), K_1_K_2);            // K_1||K_2 <- F(K, v_i)
            string K_1 = K_1_K_2.substr(0, 16);
            string K_2 = K_1_K_2.substr(16, 16);

            string bs = prefix_bitmap(star[i], this->L);                                    // bs <- 1^s || 0^(L-s), s = |I*[v_i]|
            string e  = xorStrings(bs, hashSHAKE(K_1 + to_string(value), bitmap_bytes(this->L)));
            string st = sha256(K_2 + to_string(value));

            rocksdb::Status status = this->Data.map->Put(rocksdb::WriteOptions(), st, e);   // EDB[st] <- e
            if(!status.ok())
            {
                cerr << "Error writing to RocksDB: " << status.ToString() << endl;
            }
        }
    }
}
