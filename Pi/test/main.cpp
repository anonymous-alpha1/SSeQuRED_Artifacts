/* We are implementing our proposed static SSE scheme Pi supporting range query, built on top of
 * the single-keyword static SSE MITRA.
 *
 * The search protocol returns a run of consecutive ranks of the sorted database. Turning those
 * ranks back into documents is document retrieval, which is outside what an SSE scheme provides,
 * so the checks below verify the run against a plaintext ground truth held by the driver.
 */

#include "../src/Pi.h"

#include <chrono>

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

// The answer a range query ought to have, computed in the clear from the sorted collection
PiResult ground_truth(const vector<tuple<string, int>> &D, const int a, const string &Delta1, const int b, const string &Delta2)
{
    vector<tuple<string, int>> S = Sort_A(D);

    PiResult t = {0, -1, 0};

    for(size_t i = 0; i < S.size(); i++)
    {
        int v = get<1>(S[i]);

        bool lower = (Delta1 == ">=") ? (v >= a) : (v > a);
        bool upper = (Delta2 == "<=") ? (v <= b) : (v < b);

        if(lower && upper)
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

// One full Search protocol run, and the number of bytes that crossed the wire in both directions
PiResult range_search(Mitra &MITRA_, const int a, const string &Delta1, const int b, const string &Delta2, long long &comm_B)
{
    tuple<int, int> range_query = make_tuple(a, b);

    vector<string> stk_a, stk_b, res_a, res_b;

    Search_client(MITRA_, range_query, stk_a, stk_b);
    Search_server(MITRA_, stk_a, stk_b, res_a, res_b);

    comm_B = 0;
    for(const auto &s : stk_a) comm_B += s.size();
    for(const auto &s : stk_b) comm_B += s.size();
    for(const auto &s : res_a) comm_B += s.size();
    for(const auto &s : res_b) comm_B += s.size();

    return Search_post(MITRA_, range_query, Delta1, Delta2, res_a, res_b);
}

// The number of search tokens Pi puts on the wire, one per distinct terminal keyword
int token_count(Mitra &MITRA_, const int a, const int b)
{
    vector<string> stk_a, stk_b;
    Search_client(MITRA_, make_tuple(a, b), stk_a, stk_b);
    return (stk_a.empty() ? 0 : 1) + (stk_b.empty() ? 0 : 1);
}

bool matches(const PiResult &got, const PiResult &want)
{
    if(want.size == 0)
    {
        return got.size == 0;                                                               // For an empty answer only the size is meaningful
    }
    return got.start == want.start && got.end == want.end && got.size == want.size;
}

string describe(const PiResult &r)
{
    return "[" + to_string(r.start) + ", " + to_string(r.end) + "] of size " + to_string(r.size);
}

long long edb_entries(Mitra &MITRA_)                                                        // Counts what the server actually holds
{
    long long n = 0;
    rocksdb::Iterator *it = MITRA_.Data.map2->NewIterator(rocksdb::ReadOptions());
    for(it->SeekToFirst(); it->Valid(); it->Next()) n++;
    delete it;
    return n;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% Correctness Self Check %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void check_against_the_paper()
{
    /* The worked example of the paper, Table 2. The keyword space is taken as [0, 30] so that all
     * five values of the attribute Age fall inside it. Sorting is stable, so the two documents of
     * age 22 keep their input order, which puts ID1 at rank 2 and ID6 at rank 3 where the paper's
     * table shows them the other way round. The set is the same and e_s is unaffected.
     */
    vector<tuple<string, int>> D = {
        make_tuple("ID1", 22), make_tuple("ID2", 20), make_tuple("ID3", 18),
        make_tuple("ID4", 25), make_tuple("ID5", 30), make_tuple("ID6", 22)
    };
    const int m = 31;

    vector<tuple<int, int>> e_s = esGen(D, m);

    // Table 3 of the paper gives e_s for the five values present.
    bool table3 = get<0>(e_s[18]) == 0 && get<1>(e_s[18]) == 0
               && get<0>(e_s[20]) == 1 && get<1>(e_s[20]) == 1
               && get<0>(e_s[22]) == 2 && get<1>(e_s[22]) == 3
               && get<0>(e_s[25]) == 4 && get<1>(e_s[25]) == 4
               && get<0>(e_s[30]) == 5 && get<1>(e_s[30]) == 5;
    report("e_s reproduces Table 3 of the paper", table3,
           "e_s[22] = (" + to_string(get<0>(e_s[22])) + ", " + to_string(get<1>(e_s[22])) + "), expected (2, 3)");

    // Proposition 1: the compressed l-bitmap is embedded in e_s, so it is never built separately.
    bool prop1 = true;
    int below = 0;
    vector<tuple<string, int>> S = Sort_A(D);
    for(int w = 0; w < m; w++)
    {
        below = 0;
        for(const auto &d : S) if(get<1>(d) < w) below++;
        if(get<0>(e_s[w]) != below) prop1 = false;
    }
    report("Proposition 1: l_s[i] = e_s[i][0] for every keyword", prop1,
           "a keyword's l did not equal the number of documents below it");

    // A keyword absent from the database carries an empty run, u = l - 1.
    report("absent keyword gets an empty run u = l - 1",
           get<0>(e_s[19]) == 1 && get<1>(e_s[19]) == 0 && get<0>(e_s[21]) == 2 && get<1>(e_s[21]) == 1,
           "e_s[19] = (" + to_string(get<0>(e_s[19])) + ", " + to_string(get<1>(e_s[19])) + "), expected (1, 0)");

    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    Mitra MITRA_;
    Setup(MITRA_, D, m);

    report("EDB holds exactly m entries, one per keyword", edb_entries(MITRA_) == m,
           "expected " + to_string(m) + " entries, found " + to_string(edb_entries(MITRA_)));

    /* Pi claims O(1) client storage. That holds only if the per-keyword counter is never kept, so
     * check the client map was not even opened and left nothing on disk.
     */
    report("the client keeps no per-keyword state",
           MITRA_.Data.map1 == nullptr && system("test -e Sigma_map1") != 0,
           "a client-side map was created, so client storage grows with the keyword space");

    long long comm = 0;

    // The range query worked through in the paper: 18 <= x < 25, answered by ID1, ID2, ID3, ID6.
    PiResult r = range_search(MITRA_, 18, ">=", 25, "<", comm);
    report("the paper's worked query [18, 25) returns 4 documents",
           r.size == 4 && r.start == 0 && r.end == 3,
           "got " + describe(r) + ", expected [0, 3] of size 4");
}

void check_query_types(const vector<tuple<string, int>> &D, const int m, Mitra &MITRA_)
{
    struct Case { int a; string d1; int b; string d2; string name; };

    vector<Case> cases = {
        {18, ">=", 25, "<=", "closed range [a, b]"},
        {18, ">",  25, "<",  "open range (a, b)"},
        {18, ">=", 25, "<",  "half open range [a, b)"},
        {18, ">",  25, "<=", "half open range (a, b]"},
        {22, ">=", 22, "<=", "point query a = b"},
        {19, ">=", 21, "<=", "both endpoints absent from the database"},
        {19, ">=", 19, "<=", "empty range on an absent keyword"},
        {26, ">=", 29, "<=", "range that matches nothing"},
        {0,  ">=", 30, "<=", "the whole keyword space"},
        {0,  ">=", 0,  "<=", "below every document"},
        {30, ">=", 30, "<=", "the largest keyword"}
    };

    bool all = true;
    string first_bad;

    for(const auto &c : cases)
    {
        long long comm = 0;
        PiResult got  = range_search(MITRA_, c.a, c.d1, c.b, c.d2, comm);
        PiResult want = ground_truth(D, c.a, c.d1, c.b, c.d2);

        if(!matches(got, want))
        {
            all = false;
            if(first_bad.empty())
            {
                first_bad = c.name + ": got " + describe(got) + ", expected " + describe(want);
            }
        }
    }

    report("all range query types against plaintext ground truth", all, first_bad);
}

void check_random(Mitra &MITRA_, const vector<tuple<string, int>> &D, const int m)
{
    mt19937 gen(999);
    uniform_int_distribution<> kw(0, m - 1);
    uniform_int_distribution<> rel(0, 1);

    bool all = true;
    string first_bad;

    for(int t = 0; t < 500; t++)
    {
        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);

        string d1 = rel(gen) ? ">=" : ">";
        string d2 = rel(gen) ? "<=" : "<";

        long long comm = 0;
        PiResult got  = range_search(MITRA_, a, d1, b, d2, comm);
        PiResult want = ground_truth(D, a, d1, b, d2);

        if(!matches(got, want))
        {
            all = false;
            if(first_bad.empty())
            {
                first_bad = "query " + d1 + to_string(a) + " and " + d2 + to_string(b)
                          + ": got " + describe(got) + ", expected " + describe(want);
            }
        }
    }

    report("500 random range queries against plaintext ground truth", all, first_bad);
}

void check_volume_hiding(Mitra &MITRA_, const int m)
{
    /* The whole point of Pi. A range of width one and a range spanning the keyword space must cost
     * the same, because each keyword holds a fixed pair of integers rather than a list of matches.
     */
    long long comm_narrow = 0, comm_wide = 0, comm_empty = 0;

    PiResult narrow = range_search(MITRA_, m / 2, ">=", m / 2 + 1, "<=", comm_narrow);
    PiResult wide   = range_search(MITRA_, 0, ">=", m - 1, "<=", comm_wide);
    PiResult empty  = range_search(MITRA_, 1, ">=", 0, "<=", comm_empty);

    report("search traffic is identical whatever the result size",
           comm_narrow == comm_wide && comm_wide == comm_empty,
           "narrow " + to_string(comm_narrow) + " B, wide " + to_string(comm_wide)
         + " B, empty " + to_string(comm_empty) + " B, for result sizes "
         + to_string(narrow.size) + ", " + to_string(wide.size) + ", " + to_string(empty.size));

    cout << "        (" << comm_wide << " bytes for result sizes "
         << narrow.size << ", " << wide.size << " and " << empty.size << ")" << endl;

    // Every range with two distinct terminals costs two tokens; a point query needs only one.
    bool two = token_count(MITRA_, 0, m - 1) == 2 && token_count(MITRA_, m / 2, m / 2 + 1) == 2;
    report("a range with distinct terminals sends two tokens", two,
           "expected 2 tokens, got " + to_string(token_count(MITRA_, 0, m - 1)));

    long long comm_point = 0;
    PiResult point = range_search(MITRA_, m / 2, ">=", m / 2, "<=", comm_point);

    report("a point query sends one token and half the traffic",
           token_count(MITRA_, m / 2, m / 2) == 1 && comm_point * 2 == comm_wide,
           "got " + to_string(token_count(MITRA_, m / 2, m / 2)) + " token(s) and "
         + to_string(comm_point) + " B, against " + to_string(comm_wide) + " B for a range");

    cout << "        (a point query costs " << comm_point << " bytes)" << endl;
}

int main()
{
    cout << "============================= PI: Correctness Self Check =============================" << endl;

    check_against_the_paper();

    const int n = 5000;
    const int m = 512;

    vector<tuple<string, int>> D = generate_random_input(n, m);

    if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

    Mitra MITRA_;

    auto t0 = chrono::high_resolution_clock::now();
    Setup(MITRA_, D, m);
    auto t1 = chrono::high_resolution_clock::now();

    check_query_types(D, m, MITRA_);
    check_random(MITRA_, D, m);
    check_volume_hiding(MITRA_, m);

    cout << "-------------------------------------------------------------------------------------" << endl;
    if(failures == 0)
    {
        cout << "  All checks passed." << endl;
    }
    else
    {
        cout << "  " << failures << " check(s) failed." << endl;
    }

    cout << "  Setup over n = " << n << " documents and m = " << m << " keywords took "
         << chrono::duration_cast<chrono::milliseconds>(t1 - t0).count() << " ms" << endl << endl;

    return failures == 0 ? 0 : 1;
}
