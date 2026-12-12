#include "Pi.h"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% Utitlites: Functions and their Definitions %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

vector<tuple<string, int>> Sort_A(const vector<tuple<string, int>> &D)                      // D~ <- Sort_A(D), the document collection sorted on its range attribute
{
    vector<tuple<string, int>> D_tilde = D;

    stable_sort(D_tilde.begin(), D_tilde.end(),
                [](const tuple<string, int> &x, const tuple<string, int> &y)
                {
                    return get<1>(x) < get<1>(y);
                });

    return D_tilde;                                                                         // The i-th document of D~ is the one that gets the identifier ind_i
}

/*
 * e_s-Gen. For every keyword w of the keyword space, e_s[w] is the ordered pair (l, u) where l is
 * the number of documents whose attribute value is less than w, and u is the last position of the
 * run of documents equal to w. Writing cnt[w] for the number of documents equal to w,
 *
 *      l = #{documents with value < w},    u = l + cnt[w] - 1.
 *
 * A keyword absent from the database has cnt[w] = 0 and therefore u = l - 1, an empty run. That is
 * not a special case to guard against, it is what makes the range reconstruction come out right for
 * absent endpoints without any extra handling.
 *
 * Note also that l is exactly the compressed l-bitmap of w, so l_s never has to be built separately
 * (Proposition 4.1 of the paper: l_s[i] = e_s[i][0]).
 *
 * Sorting costs O(n log n) and the two passes below cost O(n + m), so the whole procedure is
 * O(n log n + m).
 */
vector<tuple<int, int>> esGen(const vector<tuple<string, int>> &D, const int m)
{
    vector<tuple<string, int>> D_tilde = Sort_A(D);

    vector<int> cnt(m, 0);                                                                  // cnt[w] = number of documents whose range attribute equals w

    for(const auto &d : D_tilde)
    {
        int w = get<1>(d);
        if(w < 0 || w >= m)
        {
            cerr << "Error: the document " << get<0>(d) << " carries the value " << w
                 << ", which is outside the keyword space [0, " << m - 1 << "]" << endl;
            continue;
        }
        cnt[w] = cnt[w] + 1;
    }

    vector<tuple<int, int>> e_s(m);

    int l = 0;                                                                              // Running count of the documents below the current keyword
    for(int i = 0; i < m; i++)
    {
        e_s[i] = make_tuple(l, l + cnt[i] - 1);                                             // (l, u); an absent keyword gives u = l - 1
        l = l + cnt[i];
    }

    return e_s;
}

/*
 * DB-Conversion_s. The converted database DB~ is what any static SSE takes as input: one tuple per
 * keyword, pairing the keyword with the value stored under it. Here that value is the pair (l, u),
 * so DB~ = {(l_i||u_i, w_i) : i in [m]} and |DB~| = m.
 */
vector<tuple<int, int>> DB_Conversion(const vector<tuple<string, int>> &D, const int m)
{
    return esGen(D, m);
}

string encode_rank(const long long r)                                                       // A rank as Pi_Rank_Width raw bytes, big endian, two's complement
{
    string out(Pi_Rank_Width, '\0');

    unsigned int u = (unsigned int)(int)r;
    for(int i = Pi_Rank_Width - 1; i >= 0; --i)
    {
        out[i] = (char)(unsigned char)(u & 0xFFu);
        u = u >> 8;
    }

    return out;
}

long long decode_rank(const string &s)                                                      // The inverse; u = -1 for the empty run of an absent keyword
{
    unsigned int u = 0;

    for(int i = 0; i < Pi_Rank_Width && i < (int)s.size(); ++i)
    {
        u = (u << 8) | (unsigned char)s[i];
    }

    return (long long)(int)u;
}

string encode_lu(const long long l, const long long u)                                      // The whole entry of a keyword, l followed by u
{
    return encode_rank(l) + encode_rank(u);
}

bool decode_lu(const string &s, int &l, int &u)
{
    if((int)s.size() != Pi_Ind_Width)
    {
        return false;
    }

    l = (int)decode_rank(s.substr(0, Pi_Rank_Width));                                       // Position carries the meaning: the first half is l, the second u
    u = (int)decode_rank(s.substr(Pi_Rank_Width, Pi_Rank_Width));                           // For an absent keyword u = l - 1, so the two are not interchangeable

    return true;
}

vector<tuple<string, int>> generate_random_input(const int n, const int m)                  // A random document collection over the keyword space [0, m-1]
{
    vector<tuple<string, int>> D;
    D.reserve(n);

    mt19937 gen(12345);                                                                     // A fixed seed, so that a run can be reproduced
    uniform_int_distribution<> distrib(0, m - 1);

    for(int i = 0; i < n; i++)
    {
        D.push_back(make_tuple("ID" + to_string(i), distrib(gen)));
    }

    return D;
}
