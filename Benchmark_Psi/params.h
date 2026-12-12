#ifndef BENCH_PARAMS
#define BENCH_PARAMS

#include <vector>
#include <string>
#include <random>
#include <utility>

using namespace std;

/*
 * The parameters of the head-to-head benchmark of Psi against MoRSE and (RS)^2, shared by the two
 * binaries so that both measure the same thing.
 *
 * Two binaries are needed because the three schemes cannot be linked together: (RS)^2 carries its
 * own encryptAES, sha256, hashSHAKE, xorStrings and generateRandom128BitKey, which are the same
 * symbols MITRA defines. Psi and MoRSE_Mitra share MITRA and go in one binary; (RS)^2 goes in the
 * other. They are run one after the other by script.sh, never at the same time, since concurrent
 * runs would contend for the same machine and spoil the timings.
 *
 * The keyword space is a power of two because MoRSE and (RS)^2 require it (their m is the height of
 * the tree, so |W| = 2^m); Psi does not and takes |W| directly. Its size is bounded by (RS)^2: its
 * histUptCnt is the O(|W|) recursion of the paper's Figure 4, so an update costs about 11.6 ms at
 * |W| = 4096 and a rebuild of the index takes roughly two minutes.
 */
const int Bench_Height  = 12;                                   // MoRSE and (RS)^2 tree height
const int Bench_KS      = 1 << Bench_Height;                    // |W| = 4096
const int Bench_Updates = 100000;                               // Additions applied to every scheme
const int Bench_Buffer  = Bench_KS;                             // Psi's buffer B = |W|, its design point

const int Bench_Warmup  = 100;                                  // Untimed queries before anything is measured
const int Bench_Reps    = 100;                                  // Timed queries per width per round
const int Bench_Rounds  = 3;                                    // Rounds, so no width owns a position in the run

const int Bench_Seed    = 20260908;

const int Bench_Widths[] = {1, 16, 64, 256, 1024, 4096};        // Keywords covered by the query
const int Bench_NWidths  = 6;

const int Bench_Ind_Width = 15;                                  // Document identifier, as MoRSE and (RS)^2 store it

/*
 * The scale sweep. The index is built once up to the last checkpoint, and at each checkpoint the
 * cumulative update time so far and a full-range search are recorded. That gives both "search
 * against database size" and "update against database size" from a single pass, which matters
 * because a rebuild of (RS)^2 at these sizes costs several minutes.
 *
 * Psi is not flushed here, unlike the main table: the sweep is about how the schemes scale in
 * normal operation, and normal operation for Psi leaves a partial buffer that its search folds in.
 */
const int Bench_Scale[] = {10000, 25000, 50000, 100000};
const int Bench_NScale  = 4;
const int Bench_ScaleReps = 50;                                 // Timed full-range queries at each checkpoint

/*
 * The workload and the queries are generated from fixed seeds, so the two binaries build the same
 * collection and ask the same questions without having to pass anything between them.
 */
inline vector<pair<string, int>> bench_workload(int n = Bench_Updates)
{
    vector<pair<string, int>> D;
    D.reserve(n);

    mt19937 gen(Bench_Seed);
    uniform_int_distribution<> value(0, Bench_KS - 1);

    for(int i = 0; i < n; i++)
    {
        D.push_back(make_pair("ID" + to_string(i), value(gen)));
    }

    return D;
}

inline vector<vector<pair<int, int>>> bench_queries()
{
    vector<vector<pair<int, int>>> Q(Bench_NWidths);

    mt19937 gen(Bench_Seed + 1);

    for(int i = 0; i < Bench_NWidths; i++)
    {
        uniform_int_distribution<> start(0, Bench_KS - Bench_Widths[i]);

        for(int q = 0; q < Bench_Reps; q++)
        {
            int a = start(gen);
            Q[i].push_back(make_pair(a, a + Bench_Widths[i] - 1));      // The range covers exactly Bench_Widths[i] keywords
        }
    }

    return Q;
}

inline vector<pair<int, int>> bench_warmup_queries()
{
    vector<pair<int, int>> Q;

    mt19937 gen(Bench_Seed + 2);
    uniform_int_distribution<> kw(0, Bench_KS - 1);

    for(int q = 0; q < Bench_Warmup; q++)
    {
        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);
        Q.push_back(make_pair(a, b));
    }

    return Q;
}

inline string bench_pad(const string &id)                       // Identifiers are stored at a fixed width
{
    int padding = Bench_Ind_Width - (int)id.size();
    return padding >= 0 ? id + string(padding, '_') : id.substr(0, Bench_Ind_Width);
}

inline double median_of(vector<double> &v)
{
    if(v.empty()) return 0.0;
    sort(v.begin(), v.end());
    return v[v.size() / 2];
}

#endif
