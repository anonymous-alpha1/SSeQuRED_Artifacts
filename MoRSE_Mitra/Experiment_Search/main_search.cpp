#include "../src/MoRSE_Mitra.h"

#include <chrono>
#include <iomanip>
#include <fstream>

/* MoRSE's search cost has two parts and both grow with the query.
 *
 * The token count follows the size of the best range cover, which is O(log of the range width) --
 * bounded by 2m, but not constant. The response follows the number of documents the range matches,
 * because every covering node returns everything beneath it. Psi answers the same queries with two
 * tokens and two entries per epoch, neither depending on the range or on how much it matches, so
 * this is the experiment the comparison turns on.
 *
 * Parameters match Psi's Experiment_Search: |W| = 4096, the same widths, medians over the same
 * number of queries, with the same warm-up and interleaving.
 */

#define Height      12                                                      // |W| = 2^12 = 4096
#define Size_KS     (1 << Height)
#define Size_DOC    50000                                                   // Documents in the collection
#define Reps        200                                                     // Queries timed at each point

double median(vector<double> &v)
{
    if(v.empty()) return 0.0;
    sort(v.begin(), v.end());
    return v[v.size() / 2];
}

// One full Search protocol run, timed end to end
double timed_search(Mitra &MITRA_, const int a, const int b,
                    size_t &nodes, size_t &tokens, long long &comm_B, size_t &matches)
{
    tuple<int, int> range_query = make_tuple(a, b);

    vector<string> CSet;
    vector<vector<string>> S, R;
    vector<string> search_result;

    auto t0 = chrono::high_resolution_clock::now();

    MoRSE_Search_client(MITRA_, range_query, Height, CSet, S);
    MoRSE_Search_server(MITRA_, S, R);
    MoRSE_Search_post(MITRA_, CSet, R, search_result);

    auto t1 = chrono::high_resolution_clock::now();

    nodes   = CSet.size();
    matches = search_result.size();
    tokens  = 0;
    comm_B  = 0;

    for(const auto &s : S)
    {
        tokens = tokens + s.size();
        for(const auto &t : s) comm_B += (long long)t.size();
    }
    for(const auto &r : R)
    {
        for(const auto &v : r) comm_B += (long long)v.size();
    }

    return chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
}

// Untimed queries, to settle the store's caches before anything is measured
void warm(Mitra &MITRA_, mt19937 &gen, const int rounds)
{
    uniform_int_distribution<> kw(0, Size_KS - 1);

    size_t nodes = 0, tokens = 0, matches = 0;
    long long comm = 0;

    for(int q = 0; q < rounds; q++)
    {
        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);
        timed_search(MITRA_, a, b, nodes, tokens, comm, matches);
    }
}

int main()
{
    cout << "======================= MoRSE on MITRA: Search Experiment =======================" << endl;

    if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

    Mitra MITRA_;
    MoRSE_Setup(MITRA_);

    mt19937 load(20260908);
    uniform_int_distribution<> value(0, Size_KS - 1);

    for(int i = 0; i < Size_DOC; i++)
    {
        vector<tuple<string, string>> u_tokens;
        MoRSE_Update_client(MITRA_, true, value(load), "ID" + to_string(i), Height, u_tokens);
        MoRSE_Update_server(MITRA_, u_tokens);
    }

    mt19937 gen(31415);
    warm(MITRA_, gen, 200);

    cout << endl << "  Search against the width of the range   (|W| = " << Size_KS
         << ", " << Size_DOC << " documents)" << endl << endl;

    cout << left << setw(12) << "width" << setw(14) << "search(ms)" << setw(10) << "nodes"
         << setw(11) << "tokens" << setw(14) << "comm(B)" << setw(12) << "matches" << endl;
    cout << string(73, '-') << endl;

    ofstream f("main_search.txt");
    f << "range_width,search_ms,nodes,tokens,comm_bytes,matches\n";

    const vector<int> Widths = {1, 16, 64, 256, 1024, 2048, 4095};
    const int Rounds = 3;                                                   // The widths are revisited, so no width owns a position in the run

    vector<vector<double>> times(Widths.size());
    vector<size_t> nod(Widths.size(), 0), tok(Widths.size(), 0), mat(Widths.size(), 0);
    vector<long long> comm_B(Widths.size(), 0);

    for(int r = 0; r < Rounds; r++)
    {
        for(size_t i = 0; i < Widths.size(); i++)
        {
            uniform_int_distribution<> start(0, Size_KS - 1 - Widths[i]);

            size_t nodes = 0, tokens = 0, matches = 0;
            long long comm = 0;

            for(int q = 0; q < Reps; q++)
            {
                int a = start(gen);
                times[i].push_back(timed_search(MITRA_, a, a + Widths[i], nodes, tokens, comm, matches));
            }

            nod[i]    = nodes;
            tok[i]    = tokens;
            comm_B[i] = comm;
            mat[i]    = matches;
        }
    }

    for(size_t i = 0; i < Widths.size(); i++)
    {
        double ms = median(times[i]);

        cout << left << fixed << setw(12) << Widths[i]
             << setw(14) << setprecision(4) << ms
             << setw(10) << nod[i]
             << setw(11) << tok[i]
             << setw(14) << comm_B[i]
             << setw(12) << mat[i] << endl;

        f << Widths[i] << "," << ms << "," << nod[i] << "," << tok[i] << ","
          << comm_B[i] << "," << mat[i] << "\n";
    }

    cout << string(73, '-') << endl;
    cout << "  Medians over " << Reps * Rounds << " queries. nodes, tokens, comm and matches are"  << endl;
    cout << "  from the last query at each width, which is one sample rather than a median."  << endl << endl;

    return 0;
}
