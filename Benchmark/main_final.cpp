/* Final benchmark run for the paper.
 *
 * Pi and VH-RSSE over the same collection, the same cryptographic primitives and the same queries,
 * so every difference comes from the construction. The configuration follows the large-scale
 * setting of Liu et al. (Table IV of their paper): d = 10^6 documents, m = 2^16 keywords, and their
 * stated default bitmap length L = 6264. Choosing their setting means our VH-RSSE figures can be
 * checked directly against their published ones.
 *
 * Every timing is the MEDIAN over all repetitions rather than the mean, so a stray RocksDB
 * compaction cannot move a reported number.
 *
 * Writes two CSV files into results/ : one for the summary table, one for the figure.
 */

#include "../VH_RSSE/src/VH_RSSE.h"
#include "../Pi/src/Pi.h"

#include <chrono>
#include <cstdlib>
#include <fstream>

const int    d_docs   = 1000000;                                                            // |DB|
const int    m_kw     = 65536;                                                              // |W| = 2^16
const int    L_bitmap = 6264;                                                               // Liu et al., Section VII: "the default bitmap's length L is set to 6,264"
const int    lambda   = 128;
const int    Reps     = 200;                                                                // Queries per measurement point

double median(vector<double> v)
{
    if(v.empty()) return 0.0;
    sort(v.begin(), v.end());
    return v[v.size() / 2];
}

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
    cout << fixed << setprecision(4);

    cout << "Building the collection: d = " << d_docs << ", m = " << m_kw
         << ", L = " << L_bitmap << endl;

    vector<tuple<string, int>> D = generate_random_input(d_docs, m_kw);
    const int V = max_volume(D);

    /* Random ranges with uniform endpoints, shared by both schemes so neither gets an easier
     * workload. These drive the summary table; the figure below sweeps a controlled width instead.
     */
    mt19937 gen(20260906);
    uniform_int_distribution<> kw(0, m_kw - 1);

    vector<pair<int, int>> queries;
    for(int q = 0; q < Reps; q++)
    {
        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);
        queries.push_back(make_pair(a, b));
    }

    const vector<int> Widths = {5000, 10000, 20000, 30000, 40000, 50000, 60000};

    // Per-scheme results, filled in below
    struct Summary
    {
        double build_ms = 0, search_ms = 0, comm_B = 0, tokens = 0, per_kw = 0, edb_KB = 0;
        long long entries = 0, client_B = 0;
    } vh, pi;

    vector<double> vh_width_ms(Widths.size(), 0.0), pi_width_ms(Widths.size(), 0.0);
    vector<double> vh_width_cov(Widths.size(), 0.0);
    vector<double> vh_width_comm(Widths.size(), 0.0), pi_width_comm(Widths.size(), 0.0);

    // ------------------------------------ VH-RSSE ------------------------------------
    {
        if(system("rm -rf Server_map") != 0) return 1;

        VH S;
        S.Setup(lambda, L_bitmap);

        auto b0 = chrono::high_resolution_clock::now();
        S.BuildIndex(D);
        auto b1 = chrono::high_resolution_clock::now();
        vh.build_ms = chrono::duration_cast<chrono::nanoseconds>(b1 - b0).count() / 1e6;

        vh.edb_KB   = edb_logical_bytes(S.Data.map, vh.entries) / 1024.0;
        vh.per_kw   = vh.entries ? (vh.edb_KB * 1024.0) / vh.entries : 0.0;
        vh.client_B = S.client_storage_bytes();

        vector<double> t;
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

            t.push_back(chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6);

            long long c = 0;
            for(const auto &s : ST) c += s.size();
            for(const auto &s : RS) c += s.size();
            vh.comm_B += (double)c;
            vh.tokens += (double)ST.size();
        }
        vh.search_ms = median(t);
        vh.comm_B   /= Reps;
        vh.tokens   /= Reps;

        for(size_t w = 0; w < Widths.size(); w++)
        {
            mt19937 g(20260906);
            uniform_int_distribution<> lo(0, m_kw - 1 - Widths[w]);

            vector<double> tt;
            double cov = 0, cm = 0;

            for(int r = 0; r < Reps; r++)
            {
                int a = lo(g);
                int b = a + Widths[w];

                vector<string> ST, RS;
                vector<int> V_kw;
                vector<pair<string, int>> I_RS;

                auto t0 = chrono::high_resolution_clock::now();
                S.Search_client(a, b, ST, V_kw);
                S.Search_server(ST, RS);
                S.Search_post(a, b, V_kw, RS, I_RS);
                auto t1 = chrono::high_resolution_clock::now();

                tt.push_back(chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6);
                cov += (double)I_RS.size();
                for(const auto &s : ST) cm += s.size();
                for(const auto &s : RS) cm += s.size();
            }
            vh_width_ms[w]   = median(tt);
            vh_width_cov[w]  = cov / Reps;
            vh_width_comm[w] = cm / Reps;
        }
    }

    // -------------------------------------- Pi --------------------------------------
    {
        if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

        Mitra MITRA_;

        auto b0 = chrono::high_resolution_clock::now();
        Setup(MITRA_, D, m_kw);
        auto b1 = chrono::high_resolution_clock::now();
        pi.build_ms = chrono::duration_cast<chrono::nanoseconds>(b1 - b0).count() / 1e6;

        pi.edb_KB   = edb_logical_bytes(MITRA_.Data.map2, pi.entries) / 1024.0;
        pi.per_kw   = pi.entries ? (pi.edb_KB * 1024.0) / pi.entries : 0.0;
        pi.client_B = 0;                                                                    // No client map is ever opened

        vector<double> t;
        for(const auto &q : queries)
        {
            tuple<int, int> rq = make_tuple(q.first, q.second);
            vector<string> stk_a, stk_b, res_a, res_b;

            auto t0 = chrono::high_resolution_clock::now();
            Search_client(MITRA_, rq, stk_a, stk_b);
            Search_server(MITRA_, stk_a, stk_b, res_a, res_b);
            Search_post(MITRA_, rq, ">=", "<=", res_a, res_b);
            auto t1 = chrono::high_resolution_clock::now();

            t.push_back(chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6);

            long long c = 0;
            for(const auto &s : stk_a) c += s.size();
            for(const auto &s : stk_b) c += s.size();
            for(const auto &s : res_a) c += s.size();
            for(const auto &s : res_b) c += s.size();
            pi.comm_B += (double)c;
            pi.tokens += (stk_a.empty() ? 0 : 1) + (stk_b.empty() ? 0 : 1);
        }
        pi.search_ms = median(t);
        pi.comm_B   /= Reps;
        pi.tokens   /= Reps;

        for(size_t w = 0; w < Widths.size(); w++)
        {
            mt19937 g(20260906);
            uniform_int_distribution<> lo(0, m_kw - 1 - Widths[w]);

            vector<double> tt;
            double cm = 0;

            for(int r = 0; r < Reps; r++)
            {
                int a = lo(g);
                int b = a + Widths[w];

                tuple<int, int> rq = make_tuple(a, b);
                vector<string> stk_a, stk_b, res_a, res_b;

                auto t0 = chrono::high_resolution_clock::now();
                Search_client(MITRA_, rq, stk_a, stk_b);
                Search_server(MITRA_, stk_a, stk_b, res_a, res_b);
                Search_post(MITRA_, rq, ">=", "<=", res_a, res_b);
                auto t1 = chrono::high_resolution_clock::now();

                tt.push_back(chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6);
                for(const auto &s : stk_a) cm += s.size();
                for(const auto &s : stk_b) cm += s.size();
                for(const auto &s : res_a) cm += s.size();
                for(const auto &s : res_b) cm += s.size();
            }
            pi_width_ms[w]   = median(tt);
            pi_width_comm[w] = cm / Reps;
        }
    }

    // ------------------------------------- Output -------------------------------------

    cout << endl << "d = " << d_docs << ", m = " << m_kw << ", V = " << V
         << ", L = " << L_bitmap << ", queries per point = " << Reps << endl << endl;

    cout << left << setw(10) << "scheme" << setw(13) << "build(ms)" << setw(11) << "entries"
         << setw(13) << "index(KB)" << setw(11) << "B/keyword" << setw(12) << "client(B)"
         << setw(10) << "tokens" << setw(11) << "comm(B)" << "search(ms)" << endl;
    cout << string(110, '-') << endl;
    cout << left << setw(10) << "VH-RSSE" << setw(13) << vh.build_ms << setw(11) << vh.entries
         << setw(13) << vh.edb_KB << setw(11) << vh.per_kw << setw(12) << vh.client_B
         << setw(10) << vh.tokens << setw(11) << vh.comm_B << vh.search_ms << endl;
    cout << left << setw(10) << "Pi" << setw(13) << pi.build_ms << setw(11) << pi.entries
         << setw(13) << pi.edb_KB << setw(11) << pi.per_kw << setw(12) << pi.client_B
         << setw(10) << pi.tokens << setw(11) << pi.comm_B << pi.search_ms << endl;

    {
        ofstream f("results/table_summary.csv");
        f << fixed << setprecision(4);
        f << "scheme,build_ms,entries,index_KB,bytes_per_keyword,client_bytes,tokens_per_query,comm_bytes_per_query,search_ms\n";
        f << "VH-RSSE," << vh.build_ms << "," << vh.entries << "," << vh.edb_KB << "," << vh.per_kw
          << "," << vh.client_B << "," << vh.tokens << "," << vh.comm_B << "," << vh.search_ms << "\n";
        f << "Pi," << pi.build_ms << "," << pi.entries << "," << pi.edb_KB << "," << pi.per_kw
          << "," << pi.client_B << "," << pi.tokens << "," << pi.comm_B << "," << pi.search_ms << "\n";
    }

    cout << endl << left << setw(14) << "range size" << setw(16) << "VH search(ms)"
         << setw(16) << "Pi search(ms)" << setw(14) << "VH subranges"
         << setw(14) << "VH comm(B)" << "Pi comm(B)" << endl;
    cout << string(90, '-') << endl;

    {
        ofstream f("results/figure_search_vs_range.csv");
        f << fixed << setprecision(4);
        f << "range_size,vh_search_ms,pi_search_ms,vh_subranges_assembled,vh_comm_bytes,pi_comm_bytes\n";

        for(size_t w = 0; w < Widths.size(); w++)
        {
            cout << left << setw(14) << Widths[w] << setw(16) << vh_width_ms[w]
                 << setw(16) << pi_width_ms[w] << setw(14) << vh_width_cov[w]
                 << setw(14) << vh_width_comm[w] << pi_width_comm[w] << endl;

            f << Widths[w] << "," << vh_width_ms[w] << "," << pi_width_ms[w] << ","
              << vh_width_cov[w] << "," << vh_width_comm[w] << "," << pi_width_comm[w] << "\n";
        }
    }

    cout << endl << "Wrote results/table_summary.csv and results/figure_search_vs_range.csv" << endl;
    return 0;
}
