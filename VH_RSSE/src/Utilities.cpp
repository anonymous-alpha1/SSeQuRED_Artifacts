#include "VH_RSSE.h"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% Utitlites: Functions and their Definitions %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

/*
 * A bitmap is L bits packed MSB-first, so bit j lives in byte j/8 at position 7-(j mod 8). Every
 * bitmap the scheme produces is of the form 1^s || 0^(L-s), an accumulated prefix, or the XOR of two
 * such prefixes, which is a single run of ones. Nothing here ever needs a general bit string.
 *
 * This is the point on which the whole comparison with Pi turns: 1^s || 0^(L-s) is the integer s
 * written in unary, and it costs L bits. Pi keeps the same boundary as a ceil(log n)-bit integer.
 */

int bitmap_bytes(const int L)
{
    return (L + 7) / 8;
}

string prefix_bitmap(const int s, const int L)                                              // 1^s || 0^(L-s)
{
    string bs(bitmap_bytes(L), '\0');

    for(int j = 0; j < s && j < L; ++j)
    {
        bs[j / 8] = (char)((unsigned char)bs[j / 8] | (unsigned char)(1u << (7 - (j % 8))));
    }

    return bs;
}

int bitmap_popcount(const string &bs)
{
    int count = 0;

    for(size_t i = 0; i < bs.size(); ++i)
    {
        unsigned char byte = (unsigned char)bs[i];
        while(byte)
        {
            count = count + (byte & 1u);
            byte = byte >> 1;
        }
    }

    return count;
}

bool bitmap_run(const string &bs, int &first, int &last)                                    // The one run of set bits, if there is one
{
    first = -1;
    last  = -1;

    for(size_t i = 0; i < bs.size(); ++i)
    {
        unsigned char byte = (unsigned char)bs[i];
        if(byte == 0)
        {
            continue;
        }

        for(int b = 0; b < 8; ++b)
        {
            if(byte & (unsigned char)(1u << (7 - b)))
            {
                int pos = (int)(i * 8 + b);
                if(first < 0)
                {
                    first = pos;
                }
                last = pos;
            }
        }
    }

    return first >= 0;
}

vector<tuple<string, int>> generate_collection(const int n, const int m)
{
    vector<tuple<string, int>> D;
    D.reserve(n);

    mt19937 gen(12345);                                                                     // The same fixed seed Pi uses, so both schemes see the same collections
    uniform_int_distribution<> distrib(0, m - 1);

    for(int i = 0; i < n; i++)
    {
        D.push_back(make_tuple("ID" + to_string(i), distrib(gen)));
    }

    return D;
}

int max_volume(const vector<tuple<string, int>> &D)                                         // V = max{|DB(w)| : w in W}, the lower bound on L
{
    map<int, int> counts;

    for(const auto &d : D)
    {
        counts[get<1>(d)] = counts[get<1>(d)] + 1;
    }

    int V = 0;
    for(const auto &c : counts)
    {
        if(c.second > V)
        {
            V = c.second;
        }
    }

    return V;
}

long long VH::client_storage_bytes() const
{
    /* What the client must still hold once BuildIndex is done, in order to answer a query: the
     * keyword array (Search must find the keyword nearest an endpoint inside a subrange), the
     * subrange records, and the binary tree. This is the O(W) client storage our paper points at.
     */
    long long bytes = 0;

    bytes += (long long)v.size() * sizeof(int);
    bytes += (long long)C.size() * sizeof(Subrange);
    bytes += (long long)BT.size() * sizeof(pair<int, int>);

    return bytes;
}
