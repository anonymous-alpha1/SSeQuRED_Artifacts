/* VH-RSSE (Liu et al., IEEE TDSC 21(4), 2024), implemented for comparison against Pi.
 *
 * Search returns a run of consecutive positions of the globally ordered collection, the same answer
 * shape Pi produces, so both are checked against one plaintext ground truth.
 */

#include "../src/VH_RSSE.h"

#include <chrono>
#include <cstdlib>

int failures = 0;

void report(const string &name, const bool passed, const string &reason)
{
    if(passed)
    {
        cout << "  PASS  " << name << endl;
    }
    else
    {
        cout << "  FAIL  " << name << " : " << reason << endl;
        failures = failures + 1;
    }
}

vector<tuple<string, int>> sort_by_value(const vector<tuple<string, int>> &D)
{
    vector<tuple<string, int>> S = D;
    stable_sort(S.begin(), S.end(),
                [](const tuple<string, int> &x, const tuple<string, int> &y)
                {
                    return get<1>(x) < get<1>(y);
                });
    return S;
}

// The answer a range query ought to have, computed in the clear
VHResult ground_truth(const vector<tuple<string, int>> &D, const int a, const int b)
{
    vector<tuple<string, int>> S = sort_by_value(D);

    VHResult t = {0, -1, 0};

    for(size_t i = 0; i < S.size(); i++)
    {
        int value = get<1>(S[i]);

        if(value >= a && value <= b)
        {
            if(t.size == 0)
            {
                t.start = (long long)i;
            }
            t.end  = (long long)i;
            t.size = t.size + 1;
        }
    }

    return t;
}

bool matches(const VHResult &got, const VHResult &want)
{
    if(want.size == 0)
    {
        return got.size == 0;
    }
    return got.start == want.start && got.end == want.end && got.size == want.size;
}

string describe(const VHResult &r)
{
    return "[" + to_string(r.start) + ", " + to_string(r.end) + "] of size " + to_string(r.size);
}

VHResult range_search(VH &S, const int a, const int b, long long &comm_B, int &tokens)
{
    vector<string> ST, RS;
    vector<int> V_kw;
    vector<pair<string, int>> I_RS;

    S.Search_client(a, b, ST, V_kw);
    S.Search_server(ST, RS);

    comm_B = 0;
    for(const auto &s : ST) comm_B += s.size();
    for(const auto &s : RS) comm_B += s.size();
    tokens = (int)ST.size();

    return S.Search_post(a, b, V_kw, RS, I_RS);
}

long long edb_entries(VH &S)
{
    long long n = 0;
    rocksdb::Iterator *it = S.Data.map->NewIterator(rocksdb::ReadOptions());
    for(it->SeekToFirst(); it->Valid(); it->Next()) n++;
    delete it;
    return n;
}

int main()
{
    cout << "============================= VH-RSSE: Correctness Self Check =============================" << endl;

    const int n = 5000;
    const int m = 512;
    const int lambda = 128;

    vector<tuple<string, int>> D = generate_collection(n, m);
    const int V = max_volume(D);

    if(system("rm -rf Server_map") != 0) return 1;

    VH S;
    S.Setup(lambda, V);

    auto t0 = chrono::high_resolution_clock::now();
    S.BuildIndex(D);
    auto t1 = chrono::high_resolution_clock::now();

    // Every distinct keyword present gets exactly one entry -- defect (a) would lose one per subrange
    long long distinct = 0;
    {
        map<int, int> counts;
        for(const auto &d : D) counts[get<1>(d)] = 1;
        distinct = (long long)counts.size();
    }
    report("EDB holds one entry per distinct keyword", edb_entries(S) == distinct,
           "expected " + to_string(distinct) + " entries, found " + to_string(edb_entries(S)));

    // The subranges must tile the whole collection: offsets contiguous, sizes summing to n
    {
        bool tiled = !S.C.empty() && S.C[0].offset == 0;
        long long total = 0;
        for(size_t i = 0; i < S.C.size(); i++)
        {
            if(S.C[i].offset != total) tiled = false;
            total += S.C[i].size;
            if(S.C[i].size > S.L) tiled = false;
        }
        report("the subranges tile the collection and none exceeds L", tiled && total == n,
               "offsets or sizes do not add up; total " + to_string(total) + " against n = " + to_string(n));
    }

    // Defect (d): without the closing flush the last subrange is missing, so the top of the range
    // is absent from EDB and a query there returns nothing.
    {
        long long comm; int tk;
        VHResult got  = range_search(S, m - 20, m - 1, comm, tk);
        VHResult want = ground_truth(D, m - 20, m - 1);
        report("the top of the keyword range is present", matches(got, want),
               "got " + describe(got) + ", expected " + describe(want));
    }

    // Defect (h): a query contained in a single subrange
    {
        bool all = true;
        string first_bad;
        for(size_t i = 0; i < S.C.size() && all; i++)
        {
            if(S.C[i].hi <= S.C[i].lo + 1) continue;                                        // Need at least three keywords to sit strictly inside
            int a = S.v[S.C[i].lo + 1];
            int b = S.v[S.C[i].hi - 1];
            long long comm; int tk;
            VHResult got  = range_search(S, a, b, comm, tk);
            VHResult want = ground_truth(D, a, b);
            if(!matches(got, want))
            {
                all = false;
                first_bad = "range [" + to_string(a) + ", " + to_string(b) + "] inside subrange "
                          + to_string(i) + ": got " + describe(got) + ", expected " + describe(want);
            }
        }
        report("a range contained in one subrange", all, first_bad);
    }

    // Boundaries aligned exactly with subrange edges, where no token should be needed at all
    {
        bool all = true;
        string first_bad;
        for(size_t i = 0; i < S.C.size() && all; i++)
        {
            long long comm; int tk;
            VHResult got  = range_search(S, S.C[i].min, S.C[i].max, comm, tk);
            VHResult want = ground_truth(D, S.C[i].min, S.C[i].max);
            if(!matches(got, want) || tk != 0)
            {
                all = false;
                first_bad = "subrange " + to_string(i) + ": got " + describe(got) + " with "
                          + to_string(tk) + " token(s), expected " + describe(want) + " with 0";
            }
        }
        report("a boundary-aligned range is answered locally, with no token", all, first_bad);
    }

    // Edge cases
    {
        struct Case { int a; int b; string name; };
        vector<Case> cases = {
            {0, m - 1, "the whole keyword space"},
            {0, 0, "the smallest keyword"},
            {m - 1, m - 1, "the largest keyword"},
            {m / 2, m / 2, "a point query"},
            {m / 2 + 1, m / 2, "an inverted range that matches nothing"}
        };

        bool all = true;
        string first_bad;

        for(const auto &c : cases)
        {
            long long comm; int tk;
            VHResult got  = range_search(S, c.a, c.b, comm, tk);
            VHResult want = ground_truth(D, c.a, c.b);
            if(!matches(got, want))
            {
                all = false;
                if(first_bad.empty())
                    first_bad = c.name + ": got " + describe(got) + ", expected " + describe(want);
            }
        }
        report("edge cases against plaintext ground truth", all, first_bad);
    }

    // Randomised cross-check
    {
        mt19937 gen(999);
        uniform_int_distribution<> kw(0, m - 1);

        bool all = true;
        string first_bad;
        int max_tokens = 0;

        for(int t = 0; t < 500; t++)
        {
            int a = kw(gen), b = kw(gen);
            if(a > b) swap(a, b);

            long long comm; int tk;
            VHResult got  = range_search(S, a, b, comm, tk);
            VHResult want = ground_truth(D, a, b);

            if(tk > max_tokens) max_tokens = tk;

            if(!matches(got, want))
            {
                all = false;
                if(first_bad.empty())
                    first_bad = "range [" + to_string(a) + ", " + to_string(b) + "]: got "
                              + describe(got) + ", expected " + describe(want);
            }
        }

        report("500 random range queries against plaintext ground truth", all, first_bad);
        report("no query needs more than two tokens", max_tokens <= 2,
               "a query issued " + to_string(max_tokens) + " tokens");
    }

    cout << "-------------------------------------------------------------------------------------------" << endl;
    if(failures == 0)
    {
        cout << "  All checks passed." << endl;
    }
    else
    {
        cout << "  " << failures << " check(s) failed." << endl;
    }

    cout << "  n = " << n << ", m = " << m << ", V = " << V << ", L = " << S.L
         << ", |C| = " << S.C.size() << endl;
    cout << "  BuildIndex took "
         << chrono::duration_cast<chrono::milliseconds>(t1 - t0).count() << " ms, client keeps "
         << S.client_storage_bytes() << " bytes" << endl << endl;

    return failures == 0 ? 0 : 1;
}
