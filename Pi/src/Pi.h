#ifndef PI
#define PI

#include "../../Mitra/Mitra.h"                                                                            // This includes MITRA's header where the static SSE class is defined.

#include <map>

/*
 * Pi is the static range-query SSE of the SSEQuRD framework. It uses a single-keyword static SSE
 * as a black box; here that is MITRA, which is response hiding. This matters: the values Pi hands
 * to the underlying SSE are the rank boundaries (l, u) of each keyword, so a response revealing
 * backend would show the server u - l + 1, that is, the exact volume of every keyword.
 */

/*
 * Every keyword of the space gets exactly one entry, holding the pair (l, u), whether or not it
 * appears in the database. The underlying counter is therefore a constant of the construction and
 * not client state, which is what makes Pi's client storage O(1): the client holds the key and
 * nothing else, no matter how large the keyword space is.
 *
 * This is Algorithm 2 of the paper: DB~ holds the single tuple (l||u, w_i) per keyword. The pair is
 * one indivisible unit -- a search that fetches one half always fetches the other -- so storing the
 * halves separately would only pay for a second address.
 */
const int Pi_Entries_Per_Keyword = 1;

/*
 * A rank is an integer in [-1, n], so ceil(log n) bits carry it. It is stored as a fixed-width
 * big-endian two's complement integer rather than as padded decimal text: the paper's claim is that
 * a keyword costs O(log n) bits, and decimal digits packed one per byte would cost 2.4 times that
 * for no reason. Four bytes reach n = 2^31 - 1, comfortably past any database we measure.
 */
const int Pi_Rank_Width = 4;
const int Pi_Ind_Width  = 2 * Pi_Rank_Width;                                                              // One entry carries l||u

string encode_rank(const long long r);
long long decode_rank(const string &s);
string encode_lu(const long long l, const long long u);                                                   // l||u, the whole of a keyword's entry
bool decode_lu(const string &s, int &l, int &u);

struct PiResult
{
    long long start;                                                                                      // First rank of the sorted database that answers the query
    long long end;                                                                                        // Last rank of the sorted database that answers the query
    long long size;                                                                                       // Number of matching documents, i.e. end - start + 1 when non-empty
};

vector<tuple<string, int>> Sort_A(const vector<tuple<string, int>> &D);                                   // Sorts the document collection on its range attribute
vector<tuple<int, int>> esGen(const vector<tuple<string, int>> &D, const int m);                          // Builds the compressed e-bitmap array e_s
vector<tuple<int, int>> DB_Conversion(const vector<tuple<string, int>> &D, const int m);                  // Builds DB~ = {(l_i, w_i), (u_i, w_i)}

vector<tuple<string, int>> generate_random_input(const int n, const int m);                               // A random document collection, for the driver and the benchmarks

void Setup(Mitra &MITRA_, const vector<tuple<string, int>> &D, const int m);

PiResult Reconstruct(const string &Delta1, const string &Delta2,                                          // Turns the two terminal pairs into a run of ranks
                     const int l_a, const int u_a, const int l_b, const int u_b);

void Search_client(Mitra &MITRA_, const tuple<int, int> &range_query, vector<string> &stk_a, vector<string> &stk_b);
void Search_server(Mitra &MITRA_, const vector<string> &stk_a, const vector<string> &stk_b, vector<string> &res_a, vector<string> &res_b);
PiResult Search_post(Mitra &MITRA_, const tuple<int, int> &range_query, const string &Delta1, const string &Delta2, const vector<string> &res_a, const vector<string> &res_b);

#endif
