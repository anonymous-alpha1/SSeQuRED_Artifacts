/* Checking our VH-RSSE against the numbers Liu et al. report, before trusting it in any comparison
 * against Pi.
 *
 * Their configuration, from Section VII: Intel i5-10400, 16 GB RAM, Linux, implemented in *Python*
 * with the Crypto module, on the Gowalla check-in dataset. Absolute times are therefore not
 * comparable with a C++ build; storage, token counts and the shape of every curve are.
 *
 * The parameter that matters most: "Unless otherwise stated, the default bitmap's length L is set
 * to 6,264." L is not pinned to max{lambda, V} in their experiments, it is a fixed, large constant.
 *
 * Replicated here: Table III (storage overhead), Table IV (the large-scale run), Fig. 8 (token
 * count) and Fig. 9/10 (search time against range size), with Pi alongside on the last of them.
 */

#include "../src/VH_RSSE.h"
#include "../../Pi/src/Pi.h"

#include <chrono>
#include <cstdlib>

const int L_default = 6264;                                                                 // Their stated default bitmap length
const int lambda    = 128;

long long edb_logical_bytes(rocksdb::DB *db, long long &entries)
{
    long long bytes = 0;
    entries = 0;

    rocksdb::Iterator *it = db->NewIterator(rocksdb::ReadOptions());
    for(it->SeekToFirst(); it->Valid(); it->Next())
    {
        bytes += (long long)it->key().size() + (long long)it->value().size();
        entries++;
    }
    delete it;

    return bytes;
}

void storage_row(const int d, const int m, const string &reported_client, const string &reported_server)
{
    vector<tuple<string, int>> D = generate_collection(d, m);

    if(system("rm -rf Server_map") != 0) return;

    VH S;
    S.Setup(lambda, L_default);

    auto t0 = chrono::high_resolution_clock::now();
    S.BuildIndex(D);
    auto t1 = chrono::high_resolution_clock::now();

    long long entries = 0;
    long long edb_B = edb_logical_bytes(S.Data.map, entries);

    cout << left << setw(10) << d << setw(9) << m << setw(8) << S.C.size()
         << setw(14) << (S.client_storage_bytes() / 1024.0)
         << setw(14) << reported_client
         << setw(14) << (edb_B / 1024.0)
         << setw(14) << reported_server
         << setw(12) << (entries ? (double)edb_B / entries : 0.0)
         << chrono::duration_cast<chrono::milliseconds>(t1 - t0).count() << endl;
}

int main()
{
    cout << fixed << setprecision(1);

    // ---------------- Table III: storage overhead, L = 6264 ----------------

    cout << endl << "=== Table III: storage overhead, L = " << L_default << " ===" << endl << endl;
    cout << "d         m        |C|     client(KB)   theirs        server(KB)    theirs        B/keyword   build(ms)" << endl;
    cout << "-------------------------------------------------------------------------------------------------------------" << endl;

    storage_row(60000,  4096, "37 KB",  "3,297 KB");
    storage_row(100000, 4096, "38 KB",  "3,297 KB");
    storage_row(120000, 4096, "38 KB",  "3,297 KB");
    cout << endl;
    storage_row(80000,  2048, "19 KB",  "1,649 KB");
    storage_row(80000,  4096, "37 KB",  "3,297 KB");
    storage_row(80000,  8192, "73 KB",  "6,593 KB");

    // ---------------- Table IV: the large-scale run ----------------

    cout << endl << "=== Table IV: m = 2^16, d = 10^6 (they report 7.09 s, 588 KB client, 52 MB server) ===" << endl << endl;
    cout << "d         m        |C|     client(KB)   theirs        server(KB)    theirs        B/keyword   build(ms)" << endl;
    cout << "-------------------------------------------------------------------------------------------------------------" << endl;

    storage_row(1000000, 65536, "588 KB", "52 MB");

    // ---------------- Fig. 8, 9, 10: tokens and search time against range size ----------------

    const int d_big = 1000000;
    const int m_big = 65536;

    vector<tuple<string, int>> D = generate_collection(d_big, m_big);

    cout << endl << "=== Fig. 10: search time against range size, m = 2^16, d = 10^6, with Pi alongside ===" << endl;
    cout << "    (they report VH-RSSE rising from about 3 ms at range 5,000 to about 15 ms at 60,000)" << endl << endl;
    cout << "range size   VH tokens   VH covered   VH search(ms)   theirs      Pi tokens   Pi search(ms)" << endl;
    cout << "-------------------------------------------------------------------------------------------------" << endl;

    const vector<int> Widths = {5000, 10000, 20000, 30000, 40000, 50000, 60000};
    const vector<string> Reported = {"~3 ms", "~4 ms", "~6 ms", "~8 ms", "~10 ms", "~13 ms", "~15 ms"};

    // VH-RSSE
    vector<double> vh_ms(Widths.size(), 0.0), vh_tk(Widths.size(), 0.0), vh_cov(Widths.size(), 0.0);
    {
        if(system("rm -rf Server_map") != 0) return 1;

        VH S;
        S.Setup(lambda, L_default);
        S.BuildIndex(D);

        for(size_t w = 0; w < Widths.size(); w++)
        {
            mt19937 gen(7);
            uniform_int_distribution<> kw(0, m_big - 1 - Widths[w]);

            const int reps = 20;
            for(int r = 0; r < reps; r++)
            {
                int a = kw(gen);
                int b = a + Widths[w];

                vector<string> ST, RS;
                vector<int> V_kw;
                vector<pair<string, int>> I_RS;

                auto t0 = chrono::high_resolution_clock::now();
                S.Search_client(a, b, ST, V_kw);
                S.Search_server(ST, RS);
                S.Search_post(a, b, V_kw, RS, I_RS);
                auto t1 = chrono::high_resolution_clock::now();

                vh_ms[w]  += chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
                vh_tk[w]  += (double)ST.size();
                vh_cov[w] += (double)I_RS.size();                                           // Subranges assembled, most of them without the server
            }
            vh_ms[w] /= reps;
            vh_tk[w] /= reps;
            vh_cov[w] /= reps;
        }
    }

    // Pi over the same collection
    vector<double> pi_ms(Widths.size(), 0.0), pi_tk(Widths.size(), 0.0);
    {
        if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

        Mitra MITRA_;
        Setup(MITRA_, D, m_big);

        for(size_t w = 0; w < Widths.size(); w++)
        {
            mt19937 gen(7);
            uniform_int_distribution<> kw(0, m_big - 1 - Widths[w]);

            const int reps = 20;
            for(int r = 0; r < reps; r++)
            {
                int a = kw(gen);
                int b = a + Widths[w];

                tuple<int, int> q = make_tuple(a, b);
                vector<string> stk_a, stk_b, res_a, res_b;

                auto t0 = chrono::high_resolution_clock::now();
                Search_client(MITRA_, q, stk_a, stk_b);
                Search_server(MITRA_, stk_a, stk_b, res_a, res_b);
                Search_post(MITRA_, q, ">=", "<=", res_a, res_b);
                auto t1 = chrono::high_resolution_clock::now();

                pi_ms[w] += chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
                pi_tk[w] += (stk_a.empty() ? 0 : 1) + (stk_b.empty() ? 0 : 1);
            }
            pi_ms[w] /= reps;
            pi_tk[w] /= reps;
        }
    }

    cout << fixed << setprecision(3);
    for(size_t w = 0; w < Widths.size(); w++)
    {
        cout << left << setw(13) << Widths[w] << setw(12) << vh_tk[w] << setw(13) << vh_cov[w]
             << setw(16) << vh_ms[w] << setw(12) << Reported[w]
             << setw(12) << pi_tk[w] << pi_ms[w] << endl;
    }

    cout << endl;
    return 0;
}
