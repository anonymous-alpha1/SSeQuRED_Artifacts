/* Setup benchmark for Pi, behind the build figures of Section 6.1 of the paper: the cost of converting the database
 * and of building EDB, against a growing document collection, with the keyword space held fixed.
 *
 * The claim under test is structural. DB-Conversion sorts the collection, so it is O(n log n) and
 * must grow with n. Setup writes one entry per keyword and nothing per document, so it is O(m)
 * and must not move at all as n grows. Search is constant throughout.
 */

#include "../src/Pi.h"

#include <chrono>
#include <cstdlib>

const vector<int> DB_Sizes = {10000, 25000, 50000, 75000, 100000, 250000, 500000, 750000, 1000000};
const int Repeats = 100;                                                                    // Search timings are averaged over 100 random range queries

int main()
{
    cout << fixed << setprecision(4);

    const int m = 10000;                                                                    // The keyword space is held fixed while n grows

    cout << endl << "=== Pi setup and search, keyword space fixed at m = " << m << " ===" << endl;
    cout << "|DB|         DBConv(ms)   Setup(ms)    SrchCli(ms)  SrchSvr(ms)  Post(ms)     EDB entries  Client(B)" << endl;
    cout << "----------------------------------------------------------------------------------------------------------" << endl;

    for(const auto &n : DB_Sizes)
    {
        vector<tuple<string, int>> D = generate_random_input(n, m);

        if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

        double dbconv_ms = 0.0, setup_ms = 0.0, cli_ms = 0.0, svr_ms = 0.0, post_ms = 0.0;
        long long entries = 0;

        {
            Mitra MITRA_;

            auto c0 = chrono::high_resolution_clock::now();
            vector<tuple<int, int>> e_s = DB_Conversion(D, m);                              // Sorting and the two passes that build e_s
            auto c1 = chrono::high_resolution_clock::now();
            dbconv_ms = chrono::duration_cast<chrono::nanoseconds>(c1 - c0).count() / 1e6;

            auto s0 = chrono::high_resolution_clock::now();
            Setup(MITRA_, D, m);                                                            // Includes its own DB-Conversion, as Algorithm 3 specifies
            auto s1 = chrono::high_resolution_clock::now();
            setup_ms = chrono::duration_cast<chrono::nanoseconds>(s1 - s0).count() / 1e6;

            mt19937 gen(7);
            uniform_int_distribution<> kw(0, m - 1);

            for(int r = 0; r < Repeats; r++)
            {
                int a = kw(gen), b = kw(gen);
                if(a > b) swap(a, b);

                tuple<int, int> q = make_tuple(a, b);
                vector<string> stk_a, stk_b, res_a, res_b;

                auto t0 = chrono::high_resolution_clock::now();
                Search_client(MITRA_, q, stk_a, stk_b);
                auto t1 = chrono::high_resolution_clock::now();
                Search_server(MITRA_, stk_a, stk_b, res_a, res_b);
                auto t2 = chrono::high_resolution_clock::now();
                Search_post(MITRA_, q, ">=", "<=", res_a, res_b);
                auto t3 = chrono::high_resolution_clock::now();

                cli_ms  += chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
                svr_ms  += chrono::duration_cast<chrono::nanoseconds>(t2 - t1).count() / 1e6;
                post_ms += chrono::duration_cast<chrono::nanoseconds>(t3 - t2).count() / 1e6;
            }

            rocksdb::Iterator *it = MITRA_.Data.map2->NewIterator(rocksdb::ReadOptions());
            for(it->SeekToFirst(); it->Valid(); it->Next()) entries++;
            delete it;
        }

        double client_B = 0.0;                                                              // Pi keeps no client-side map, so this must stay at zero
        {
            FILE *p = popen("du -sb Sigma_map1 2>/dev/null | cut -f1", "r");
            if(p) { if(fscanf(p, "%lf", &client_B) != 1) client_B = 0.0; pclose(p); }
        }

        cout << left << setw(13) << n << setw(13) << dbconv_ms << setw(13) << setup_ms
             << setw(13) << cli_ms / Repeats << setw(13) << svr_ms / Repeats
             << setw(13) << post_ms / Repeats << setw(13) << entries << client_B << endl;
    }

    // ---------------- Setup against a growing keyword space, with the collection held fixed ----------------

    const vector<int> KS_Sizes = {1000, 5000, 10000, 50000, 100000};
    const int n_fixed = 100000;

    cout << endl << "=== Pi setup against the keyword space, |DB| fixed at " << n_fixed << " ===" << endl;
    cout << "m            DBConv(ms)   Setup(ms)    us per keyword   EDB entries" << endl;
    cout << "----------------------------------------------------------------------------------------------" << endl;

    for(const auto &m2 : KS_Sizes)
    {
        vector<tuple<string, int>> D = generate_random_input(n_fixed, m2);

        if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

        double dbconv_ms = 0.0, setup_ms = 0.0;
        long long entries = 0;

        {
            Mitra MITRA_;

            auto c0 = chrono::high_resolution_clock::now();
            vector<tuple<int, int>> e_s = DB_Conversion(D, m2);
            auto c1 = chrono::high_resolution_clock::now();
            dbconv_ms = chrono::duration_cast<chrono::nanoseconds>(c1 - c0).count() / 1e6;

            auto s0 = chrono::high_resolution_clock::now();
            Setup(MITRA_, D, m2);
            auto s1 = chrono::high_resolution_clock::now();
            setup_ms = chrono::duration_cast<chrono::nanoseconds>(s1 - s0).count() / 1e6;

            rocksdb::Iterator *it = MITRA_.Data.map2->NewIterator(rocksdb::ReadOptions());
            for(it->SeekToFirst(); it->Valid(); it->Next()) entries++;
            delete it;
        }

        cout << left << setw(13) << m2 << setw(13) << dbconv_ms << setw(13) << setup_ms
             << setw(17) << (setup_ms * 1000.0 / m2) << entries << endl;
    }

    cout << endl;
    return 0;
}
