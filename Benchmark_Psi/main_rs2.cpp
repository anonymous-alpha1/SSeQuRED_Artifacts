/* Head-to-head benchmark, part two: (RS)^2.
 *
 * Separate from main_mitra.cpp because (RS)^2 carries its own encryptAES, sha256, hashSHAKE,
 * xorStrings and generateRandom128BitKey, which collide with MITRA's at link time. It reads the
 * same parameters and generates the same workload and queries from the same seeds, so the numbers
 * line up with the other binary's without anything being passed between them.
 *
 * Two things about (RS)^2 have to be kept in mind when reading its search figures:
 *
 *   - a search mutates the index. It moves the results it finds out of T_e into the archive T_c,
 *     rotates the covering nodes' keys and resets their counters, so a repeated or overlapping
 *     query is cheaper than a fresh one. The warm-up therefore does more here than settle caches.
 *   - histUptCnt is the paper's O(|W|) recursion, not the O(1) variant its Section 5.3 describes,
 *     which is only reached once nodes have been retrieved. Warming up puts the scheme into that
 *     regime, so the timed searches are the closer analogue of the optimised scheme; the update
 *     figures are not, and are the unoptimised cost.
 */

#include "../RS_Square/src/RS_Square.h"

#include "params.h"

#include <chrono>
#include <iomanip>
#include <fstream>

long long logical_bytes(rocksdb::DB *db, long long &entries)
{
    long long bytes = 0;
    entries = 0;

    if(!db) return 0;

    rocksdb::Iterator *it = db->NewIterator(rocksdb::ReadOptions());
    for(it->SeekToFirst(); it->Valid(); it->Next())
    {
        entries++;
        bytes = bytes + (long long)it->key().size() + (long long)it->value().size();
    }
    delete it;

    return bytes;
}

int main(int argc, char **argv)
{
    cout << "======================== Head to head, part 2: (RS)^2 ========================" << endl;
    cout << "  |W| = " << Bench_KS << ",  updates = " << Bench_Updates << endl << endl;

    /* Phases can be run separately. Each takes several minutes at these sizes, and a DSSE holds its
     * three RocksDB locks for its whole lifetime, so the two phases are scoped apart rather than
     * sharing one scope -- otherwise the second cannot open the directories the first still holds.
     */
    const string phase = (argc > 1) ? string(argv[1]) : string("all");

    if(phase == "all" || phase == "main")
    {
    if(system("rm -rf map1_W map2_T_e map3_T_c") != 0) return 1;

    DSSE RS_2;
    RS_2.Setup();

    vector<pair<string, int>> D = bench_workload();

    cout << "  building the index (this is the slow part: histUptCnt is O(|W|)) ..." << endl;

    auto b0 = chrono::high_resolution_clock::now();
    for(const auto &d : D)
    {
        vector<tuple<string, string>> t_u;
        RS_2.Update_client(Bench_Height, true, bench_pad(d.first), d.second, t_u);
        RS_2.Update_server(t_u);
    }
    auto b1 = chrono::high_resolution_clock::now();

    double build_ms  = chrono::duration_cast<chrono::nanoseconds>(b1 - b0).count() / 1e6;
    double update_us = (build_ms * 1000.0) / Bench_Updates;

    long long entries = 0, counters = 0;
    double index_KB  = logical_bytes(RS_2.Data.map2_T_e, entries) / 1024.0;      // T_c is empty until a search happens
    double client_KB = logical_bytes(RS_2.Data.map1_W, counters) / 1024.0;       // Leaves, plus any node a search has retrieved

    // ---------------------------------------- search ----------------------------------------

    auto one_search = [&](int a, int b, double &tok_B, double &resp_B, double &tokens, double &matches)
    {
        tuple<int, int> rq = make_tuple(a, b);

        vector<tuple<string, string, int>> t_q;
        vector<string> R;

        auto t0 = chrono::high_resolution_clock::now();
        RS_2.Search_client(Bench_Height, rq, t_q);
        RS_2.Search_server(t_q, R);
        auto t1 = chrono::high_resolution_clock::now();

        tok_B = 0; resp_B = 0;
        tokens = (double)t_q.size();
        for(const auto &t : t_q)
        {
            tok_B += get<0>(t).size() + get<1>(t).size() + sizeof(int);          // (nym_w, k_w, c)
        }
        for(const auto &id : R) resp_B += id.size();

        matches = (double)R.size();

        return chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
    };

    cout << "  warming up ..." << endl;
    for(const auto &q : bench_warmup_queries())
    {
        double cu = 0, cd = 0, t = 0, m = 0;
        one_search(q.first, q.second, cu, cd, t, m);
    }

    cout << "  timing searches ..." << endl;

    vector<vector<pair<int, int>>> Q = bench_queries();
    vector<vector<double>> times(Bench_NWidths);
    vector<double> up(Bench_NWidths, 0), down(Bench_NWidths, 0), tok(Bench_NWidths, 0), mat(Bench_NWidths, 0);

    for(int r = 0; r < Bench_Rounds; r++)
    {
        for(int i = 0; i < Bench_NWidths; i++)
        {
            for(const auto &q : Q[i])
            {
                double cu = 0, cd = 0, t = 0, m = 0;
                times[i].push_back(one_search(q.first, q.second, cu, cd, t, m));
                up[i] = cu; down[i] = cd; tok[i] = t; mat[i] = m;
            }
        }
    }

    if(system("mkdir -p results") != 0) return 1;

    ofstream fs("results/rs2_storage.csv");
    fs << "scheme,build_ms,update_us,entries,entries_per_update,index_KB,client_KB\n";
    fs << "RS2," << build_ms << "," << update_us << "," << entries << ","
       << (double)entries / Bench_Updates << "," << index_KB << "," << client_KB << "\n";

    ofstream fq("results/rs2_search.csv");
    fq << "scheme,width,search_ms,tokens,token_bytes,response_bytes,matches\n";
    for(int i = 0; i < Bench_NWidths; i++)
    {
        fq << "RS2," << Bench_Widths[i] << "," << median_of(times[i]) << "," << tok[i] << ","
           << up[i] << "," << down[i] << "," << mat[i] << "\n";
    }

    cout << endl << left << fixed
         << setw(10) << "RS^2"
         << setw(14) << setprecision(2) << update_us
         << setw(16) << setprecision(3) << (double)entries / Bench_Updates
         << setw(14) << setprecision(1) << index_KB
         << setw(14) << setprecision(1) << client_KB << endl << endl;

    cout << "  wrote results/rs2_storage.csv and results/rs2_search.csv" << endl << endl;
    }

    if(phase == "all" || phase == "scale")
    {
    /* The scale sweep, on a fresh index: one pass to the largest checkpoint, recording the
     * cumulative update time and a full-range search at each. Rebuilding per checkpoint would cost
     * several minutes each, so the checkpoints share one build.
     */
    cout << "  scale sweep: rebuilding and checkpointing ..." << endl;

    if(system("rm -rf map1_W map2_T_e map3_T_c") != 0) return 1;

    {
        DSSE RS_S;
        RS_S.Setup();

        vector<pair<string, int>> DS = bench_workload(Bench_Scale[Bench_NScale - 1]);

        ofstream fc("results/rs2_scale.csv");
        fc << "scheme,updates,build_ms,update_us,search_ms,response_bytes,matches\n";

        long long cum_ns = 0;
        int next = 0;

        for(int i = 0; i < (int)DS.size(); i++)
        {
            vector<tuple<string, string>> t_u;

            auto t0 = chrono::high_resolution_clock::now();
            RS_S.Update_client(Bench_Height, true, bench_pad(DS[i].first), DS[i].second, t_u);
            RS_S.Update_server(t_u);
            auto t1 = chrono::high_resolution_clock::now();

            cum_ns += chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count();

            if(next < Bench_NScale && i + 1 == Bench_Scale[next])
            {
                double build_ms  = cum_ns / 1e6;
                double upd_us    = (cum_ns / 1e3) / Bench_Scale[next];

                vector<double> times;
                double resp = 0, matches = 0;

                for(int q = 0; q < Bench_ScaleReps; q++)
                {
                    tuple<int, int> rq = make_tuple(0, Bench_KS - 1);
                    vector<tuple<string, string, int>> t_q;
                    vector<string> R;

                    auto s0 = chrono::high_resolution_clock::now();
                    RS_S.Search_client(Bench_Height, rq, t_q);
                    RS_S.Search_server(t_q, R);
                    auto s1 = chrono::high_resolution_clock::now();

                    if(q == 0)
                    {
                        resp = 0;
                        for(const auto &id : R) resp += id.size();
                        matches = (double)R.size();
                    }
                    if(q >= 5) times.push_back(chrono::duration_cast<chrono::nanoseconds>(s1 - s0).count() / 1e6);
                }

                fc << "RS2," << Bench_Scale[next] << "," << build_ms << "," << upd_us << ","
                   << median_of(times) << "," << resp << "," << matches << "\n";

                cout << "    " << Bench_Scale[next] << " updates done" << endl;
                next++;
            }
        }
    }

    if(system("rm -rf map1_W map2_T_e map3_T_c") != 0) return 1;

    cout << "  wrote results/rs2_scale.csv" << endl << endl;
    }

    return 0;
}
