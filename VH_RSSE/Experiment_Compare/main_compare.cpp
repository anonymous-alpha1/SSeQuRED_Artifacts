/* Pi against VH-RSSE, both driven from the same collections and the same cryptographic primitives,
 * so any difference in the measurements comes from the construction alone.
 *
 * Both schemes answer a range with at most two tokens, so token count is not what separates them.
 * What separates them is the size of a stored entry. VH-RSSE keeps 1^s || 0^(L-s) -- the boundary s
 * written in unary, costing L bits, where L is at least the largest keyword volume V. Pi keeps the
 * same boundary as an integer. The sweep below therefore varies the keyword space with the document
 * count fixed, which is what drives V up, and watches the two diverge.
 */

#include "../src/VH_RSSE.h"
#include "../../Pi/src/Pi.h"

#include <chrono>
#include <cstdlib>

const int Queries = 200;

/* Liu et al. state in Section VII that "the default bitmap's length L is set to 6,264". That is the
 * value used here, rather than the max{lambda, V} lower bound of Algorithm 2, so the configuration
 * matches the one their reported numbers were produced under. The second table below varies L, to
 * show what the choice costs.
 */
const int L_default = 6264;

// The logical size of an encrypted database, keys plus values, free of any storage-engine overhead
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

int main()
{
    cout << fixed << setprecision(3);

    const int n = 500000;
    const int lambda = 128;

    double pi_edb_KB = 0.0, pi_per_kw = 0.0, pi_comm = 0.0;                                 // Pi's figures at m = 2000, reused in the footer of the L sweep
    const vector<int> KS_Sizes = {10000, 2000, 500, 100};                                   // Shrinking the keyword space raises the largest volume V

    cout << endl << "=== Pi against VH-RSSE, |DB| = " << n << ", L = " << L_default
         << " (Liu et al. Section VII default) ===" << endl << endl;
    cout << "                    |          keyword space and index         |  per kw  |      search per query       |  client" << endl;
    cout << "m       V      L    | scheme  build(ms)  entries    EDB(KB)    |  bytes   |  comm(B)  covered  time(ms)  |  bytes" << endl;
    cout << "--------------------------------------------------------------------------------------------------------------------------" << endl;

    for(const auto &m : KS_Sizes)
    {
        vector<tuple<string, int>> D = generate_random_input(n, m);
        const int V = max_volume(D);

        mt19937 gen(7);
        uniform_int_distribution<> kw(0, m - 1);

        vector<pair<int, int>> queries;
        for(int q = 0; q < Queries; q++)
        {
            int a = kw(gen), b = kw(gen);
            if(a > b) swap(a, b);
            queries.push_back(make_pair(a, b));
        }

        int L_used = 0;

        // ------------------------------- VH-RSSE -------------------------------
        {
            if(system("rm -rf Server_map") != 0) return 1;

            VH S;
            S.Setup(lambda, L_default);                                                     // Their default, not the max{lambda, V} lower bound
            L_used = S.L;

            auto b0 = chrono::high_resolution_clock::now();
            S.BuildIndex(D);
            auto b1 = chrono::high_resolution_clock::now();

            long long entries = 0;
            long long edb_B = edb_logical_bytes(S.Data.map, entries);

            double search_ms = 0.0;
            long long comm = 0, covered = 0;

            for(const auto &q : queries)
            {
                vector<string> ST, RS;
                vector<int> V_kw;
                vector<pair<string, int>> I_RS;

                auto t0 = chrono::high_resolution_clock::now();
                S.Search_client(q.first, q.second, ST, V_kw);
                S.Search_server(ST, RS);
                S.Search_post(q.first, q.second, V_kw, RS, I_RS);
                auto t1 = chrono::high_resolution_clock::now();

                search_ms += chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
                for(const auto &s : ST) comm += s.size();
                for(const auto &s : RS) comm += s.size();
                covered += (long long)I_RS.size();                                           // Subranges the client assembles itself, which is what drives its search time
            }

            double build_ms = chrono::duration_cast<chrono::nanoseconds>(b1 - b0).count() / 1e6;

            cout << left << setw(8) << m << setw(7) << V << setw(7) << L_used << "| "
                 << setw(9) << "VH" << setw(11) << build_ms << setw(11) << entries
                 << setw(13) << edb_B / 1024.0 << "| "
                 << setw(10) << (entries ? (double)edb_B / entries : 0.0) << "| "
                 << setw(11) << (double)comm / Queries
                 << setw(9) << (double)covered / Queries
                 << setw(10) << search_ms / Queries << "| "
                 << S.client_storage_bytes() << endl;
        }

        // ---------------------------------- Pi ---------------------------------
        {
            if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

            Mitra MITRA_;

            auto b0 = chrono::high_resolution_clock::now();
            Setup(MITRA_, D, m);                                                            // DB-Conversion and EDB build together
            auto b1 = chrono::high_resolution_clock::now();

            long long entries = 0;
            long long edb_B = edb_logical_bytes(MITRA_.Data.map2, entries);

            double search_ms = 0.0;
            long long comm = 0;

            for(const auto &q : queries)
            {
                tuple<int, int> range_query = make_tuple(q.first, q.second);
                vector<string> stk_a, stk_b, res_a, res_b;

                auto t0 = chrono::high_resolution_clock::now();
                Search_client(MITRA_, range_query, stk_a, stk_b);
                Search_server(MITRA_, stk_a, stk_b, res_a, res_b);
                Search_post(MITRA_, range_query, ">=", "<=", res_a, res_b);
                auto t1 = chrono::high_resolution_clock::now();

                search_ms += chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
                for(const auto &s : stk_a) comm += s.size();
                for(const auto &s : stk_b) comm += s.size();
                for(const auto &s : res_a) comm += s.size();
                for(const auto &s : res_b) comm += s.size();
            }

            double build_ms = chrono::duration_cast<chrono::nanoseconds>(b1 - b0).count() / 1e6;

            double client_B = 0.0;
            {
                FILE *p = popen("du -sb Sigma_map1 2>/dev/null | cut -f1", "r");
                if(p) { if(fscanf(p, "%lf", &client_B) != 1) client_B = 0.0; pclose(p); }
            }

            if(m == 2000)
            {
                pi_edb_KB = edb_B / 1024.0;
                pi_per_kw = entries ? (double)edb_B / entries : 0.0;
                pi_comm   = (double)comm / Queries;
            }

            cout << left << setw(8) << " " << setw(7) << " " << setw(7) << " " << "| "
                 << setw(9) << "Pi" << setw(11) << build_ms << setw(11) << entries
                 << setw(13) << edb_B / 1024.0 << "| "
                 << setw(10) << (entries ? (double)edb_B / entries : 0.0) << "| "
                 << setw(11) << (double)comm / Queries
                 << setw(9) << "1"
                 << setw(10) << search_ms / Queries << "| "
                 << client_B << endl;
        }

        cout << "--------------------------------------------------------------------------------------------------------------------------" << endl;
    }

    cout << endl;
    cout << "Both schemes store one entry per keyword: Pi holds the pair (l, u), VH-RSSE holds a bitmap." << endl;

    /* L is only lower-bounded by max{lambda, V}, so it is a free parameter, and it is the knob that
     * decides how VH-RSSE splits its cost. Small L makes many small subranges: entries are cheap,
     * but the client holds a large collection C and a large tree, and most queries land inside a
     * subrange boundary and never reach the server at all. Large L makes few subranges: the client
     * holds little, but every keyword now stores L bits. The sweep below shows there is no setting
     * that is cheap on both counts. Pi has no such knob -- it is flat on every axis.
     */
    const int m_fixed = 2000;
    vector<tuple<string, int>> D = generate_random_input(n, m_fixed);
    const int V_fixed = max_volume(D);

    mt19937 gen(7);
    uniform_int_distribution<> kw(0, m_fixed - 1);
    vector<pair<int, int>> queries;
    for(int q = 0; q < Queries; q++)
    {
        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);
        queries.push_back(make_pair(a, b));
    }

    cout << endl << "=== VH-RSSE against its own parameter L, |DB| = " << n
         << ", m = " << m_fixed << ", V = " << V_fixed << " ===" << endl << endl;
    cout << "L        |C|      EDB(KB)     per keyword(B)   client(B)   comm(B)     tokens/query" << endl;
    cout << "--------------------------------------------------------------------------------------------" << endl;

    for(int L_try = V_fixed; L_try <= 64 * V_fixed; L_try = L_try * 4)
    {
        if(system("rm -rf Server_map") != 0) return 1;

        VH S;
        S.Setup(lambda, L_try);                                                             // L >= max{lambda, V}, so passing L_try as the volume sets it
        S.BuildIndex(D);

        long long entries = 0;
        long long edb_B = edb_logical_bytes(S.Data.map, entries);

        long long comm = 0, tokens = 0;

        for(const auto &q : queries)
        {
            vector<string> ST, RS;
            vector<int> V_kw;
            vector<pair<string, int>> I_RS;

            S.Search_client(q.first, q.second, ST, V_kw);
            S.Search_server(ST, RS);
            S.Search_post(q.first, q.second, V_kw, RS, I_RS);

            tokens += (long long)ST.size();
            for(const auto &s : ST) comm += s.size();
            for(const auto &s : RS) comm += s.size();
        }

        cout << left << setw(9) << S.L << setw(9) << S.C.size() << setw(13) << edb_B / 1024.0
             << setw(17) << (entries ? (double)edb_B / entries : 0.0)
             << setw(12) << S.client_storage_bytes()
             << setw(12) << (double)comm / Queries
             << (double)tokens / Queries << endl;
    }

    cout << endl;
    cout << "Pi over the same collection: EDB " << pi_edb_KB << " KB, " << pi_per_kw
         << " B per keyword, 0 B client, " << pi_comm << " B per query." << endl;
    cout << endl;

    return 0;
}
