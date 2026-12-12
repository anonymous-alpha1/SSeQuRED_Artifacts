/* Head-to-head benchmark, part one: Psi and MoRSE, both instantiated over MITRA.
 *
 * Putting them in one binary is what makes the comparison about the range constructions rather than
 * about their backends -- same PRF, same key-value store, same identifier handling. (RS)^2 is
 * measured by main_rs2.cpp, which cannot be linked with this one.
 */

#include "../Psi/src/Psi.h"
#include "../MoRSE_Mitra/src/MoRSE_Mitra.h"

#include "params.h"

#include <chrono>
#include <iomanip>
#include <fstream>

struct Storage
{
    double    build_ms   = 0;
    double    update_us  = 0;
    long long entries    = 0;
    double    per_update = 0;
    double    index_KB   = 0;
    double    client_KB  = 0;
};

struct SearchPoint
{
    int    width    = 0;
    double search_ms = 0;
    double tokens   = 0;
    double tok_B    = 0;                                        // client -> server
    double resp_B   = 0;                                        // server -> client
    double matches  = 0;
};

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

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% Psi %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void run_psi(Storage &S, vector<SearchPoint> &points)
{
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    Psi PSI_;
    PSI_.Setup(Bench_KS, Bench_Buffer);

    vector<pair<string, int>> D = bench_workload();

    long long peak_buffer = 0;

    auto b0 = chrono::high_resolution_clock::now();
    for(const auto &d : D)
    {
        vector<tuple<string, string>> u_tokens;
        PSI_.Update_client(true, d.first, d.second, u_tokens);
        PSI_.Update_server(u_tokens);

        long long held = PSI_.Buffered_add() + PSI_.Buffered_del();
        if(held > peak_buffer) peak_buffer = held;
    }
    auto b1 = chrono::high_resolution_clock::now();

    S.build_ms  = chrono::duration_cast<chrono::nanoseconds>(b1 - b0).count() / 1e6;
    S.update_us = (S.build_ms * 1000.0) / Bench_Updates;

    /* Every scheme is measured with all Bench_Updates updates at the server, so Psi's residual
     * buffer is offloaded first. It costs Psi one more epoch, hence one more pair of tokens at
     * every search, which is the conservative direction.
     */
    {
        vector<tuple<string, string>> u_tokens;
        PSI_.Flush(u_tokens);
        PSI_.Update_server(u_tokens);
    }

    long long entries = 0;
    S.index_KB   = logical_bytes(PSI_.Sigma().Data.map2, entries) / 1024.0;
    S.entries    = entries;
    S.per_update = (double)entries / Bench_Updates;

    /* Psi's client holds the key, two epoch counters and the buffer. The buffer is what grows, and
     * what the client must be able to hold is the largest it ever became -- an identifier and a
     * keyword per pending update.
     */
    S.client_KB = peak_buffer * (16.0 + 4.0) / 1024.0;

    // ---------------------------------------- search ----------------------------------------

    auto one_search = [&](int a, int b, double &tok_B, double &resp_B, double &tokens, double &matches)
    {
        tuple<int, int> rq = make_tuple(a, b);

        vector<PsiToken> S_add, S_del;
        vector<PsiRes>   R_add, R_del;

        auto t0 = chrono::high_resolution_clock::now();
        PSI_.Search_client(rq, S_add, S_del);
        PSI_.Search_server(S_add, S_del, R_add, R_del);
        PsiResult res = PSI_.Search_post(rq, ">=", "<=", R_add, R_del);
        auto t1 = chrono::high_resolution_clock::now();

        tok_B = 0; resp_B = 0; tokens = 0;
        for(const auto &SS : {S_add, S_del})
            for(const auto &s : SS)
            {
                for(const auto &t : s.stk_a) { tok_B += t.size(); tokens += 1; }
                for(const auto &t : s.stk_b) { tok_B += t.size(); tokens += 1; }
            }
        for(const auto &RR : {R_add, R_del})
            for(const auto &r : RR)
            {
                for(const auto &v : r.res_a) resp_B += v.size();
                for(const auto &v : r.res_b) resp_B += v.size();
            }

        matches = (double)res.size;

        return chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
    };

    for(const auto &q : bench_warmup_queries())
    {
        double cu = 0, cd = 0, t = 0, m = 0;
        one_search(q.first, q.second, cu, cd, t, m);
    }

    vector<vector<pair<int, int>>> Q = bench_queries();
    vector<vector<double>> times(Bench_NWidths);
    vector<SearchPoint> pts(Bench_NWidths);

    for(int r = 0; r < Bench_Rounds; r++)
    {
        for(int i = 0; i < Bench_NWidths; i++)
        {
            for(const auto &q : Q[i])
            {
                double cu = 0, cd = 0, t = 0, m = 0;
                times[i].push_back(one_search(q.first, q.second, cu, cd, t, m));
                pts[i].tok_B = cu; pts[i].resp_B = cd; pts[i].tokens = t; pts[i].matches = m;
            }
        }
    }

    for(int i = 0; i < Bench_NWidths; i++)
    {
        pts[i].width     = Bench_Widths[i];
        pts[i].search_ms = median_of(times[i]);
        points.push_back(pts[i]);
    }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% MoRSE %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void run_morse(Storage &S, vector<SearchPoint> &points)
{
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    Mitra MITRA_;
    MoRSE_Setup(MITRA_, Bench_Ind_Width);

    vector<pair<string, int>> D = bench_workload();

    auto b0 = chrono::high_resolution_clock::now();
    for(const auto &d : D)
    {
        vector<tuple<string, string>> u_tokens;
        MoRSE_Update_client(MITRA_, true, d.second, d.first, Bench_Height, u_tokens);
        MoRSE_Update_server(MITRA_, u_tokens);
    }
    auto b1 = chrono::high_resolution_clock::now();

    S.build_ms  = chrono::duration_cast<chrono::nanoseconds>(b1 - b0).count() / 1e6;
    S.update_us = (S.build_ms * 1000.0) / Bench_Updates;

    long long entries = 0, counters = 0;
    S.index_KB   = logical_bytes(MITRA_.Data.map2, entries) / 1024.0;
    S.entries    = entries;
    S.per_update = (double)entries / Bench_Updates;
    S.client_KB  = logical_bytes(MITRA_.Data.map1, counters) / 1024.0;      // A MITRA counter per tree node touched

    // ---------------------------------------- search ----------------------------------------

    auto one_search = [&](int a, int b, double &tok_B, double &resp_B, double &tokens, double &matches)
    {
        tuple<int, int> rq = make_tuple(a, b);

        vector<string> CSet;
        vector<vector<string>> Stk, R;
        vector<string> result;

        auto t0 = chrono::high_resolution_clock::now();
        MoRSE_Search_client(MITRA_, rq, Bench_Height, CSet, Stk);
        MoRSE_Search_server(MITRA_, Stk, R);
        MoRSE_Search_post(MITRA_, CSet, R, result);
        auto t1 = chrono::high_resolution_clock::now();

        tok_B = 0; resp_B = 0; tokens = 0;
        for(const auto &s : Stk) { tokens += s.size(); for(const auto &t : s) tok_B += t.size(); }
        for(const auto &r : R)   { for(const auto &v : r) resp_B += v.size(); }

        matches = (double)result.size();

        return chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
    };

    for(const auto &q : bench_warmup_queries())
    {
        double cu = 0, cd = 0, t = 0, m = 0;
        one_search(q.first, q.second, cu, cd, t, m);
    }

    vector<vector<pair<int, int>>> Q = bench_queries();
    vector<vector<double>> times(Bench_NWidths);
    vector<SearchPoint> pts(Bench_NWidths);

    for(int r = 0; r < Bench_Rounds; r++)
    {
        for(int i = 0; i < Bench_NWidths; i++)
        {
            for(const auto &q : Q[i])
            {
                double cu = 0, cd = 0, t = 0, m = 0;
                times[i].push_back(one_search(q.first, q.second, cu, cd, t, m));
                pts[i].tok_B = cu; pts[i].resp_B = cd; pts[i].tokens = t; pts[i].matches = m;
            }
        }
    }

    for(int i = 0; i < Bench_NWidths; i++)
    {
        pts[i].width     = Bench_Widths[i];
        pts[i].search_ms = median_of(times[i]);
        points.push_back(pts[i]);
    }
}


// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% scale sweep %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

/* One pass up to the largest checkpoint, recording at each checkpoint the cumulative update time
 * so far and a full-range search. That yields both "search against database size" and "update
 * against database size" without rebuilding, which matters because (RS)^2 takes minutes per build.
 */
struct ScalePoint
{
    int    updates    = 0;
    double build_ms   = 0;                                      // cumulative, client + server
    double update_us  = 0;                                      // mean over all updates so far
    double search_ms  = 0;                                      // median, client + server
    double resp_B     = 0;
    double matches    = 0;
};

void scale_psi(vector<ScalePoint> &out)
{
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    Psi PSI_;
    PSI_.Setup(Bench_KS, Bench_Buffer);

    vector<pair<string, int>> D = bench_workload(Bench_Scale[Bench_NScale - 1]);

    long long cum_ns = 0;
    int next = 0;

    for(int i = 0; i < (int)D.size(); i++)
    {
        vector<tuple<string, string>> u_tokens;

        auto t0 = chrono::high_resolution_clock::now();
        PSI_.Update_client(true, D[i].first, D[i].second, u_tokens);
        PSI_.Update_server(u_tokens);
        auto t1 = chrono::high_resolution_clock::now();

        cum_ns += chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count();

        if(next < Bench_NScale && i + 1 == Bench_Scale[next])
        {
            ScalePoint p;
            p.updates   = Bench_Scale[next];
            p.build_ms  = cum_ns / 1e6;
            p.update_us = (cum_ns / 1e3) / p.updates;

            vector<double> times;
            double resp = 0, matches = 0;

            for(int q = 0; q < Bench_ScaleReps; q++)
            {
                tuple<int, int> rq = make_tuple(0, Bench_KS - 1);
                vector<PsiToken> S_add, S_del;
                vector<PsiRes>   R_add, R_del;

                auto s0 = chrono::high_resolution_clock::now();
                PSI_.Search_client(rq, S_add, S_del);
                PSI_.Search_server(S_add, S_del, R_add, R_del);
                PsiResult res = PSI_.Search_post(rq, ">=", "<=", R_add, R_del);
                auto s1 = chrono::high_resolution_clock::now();

                if(q == 0)
                {
                    resp = 0;
                    for(const auto &RR : {R_add, R_del})
                        for(const auto &r : RR)
                        {
                            for(const auto &v : r.res_a) resp += v.size();
                            for(const auto &v : r.res_b) resp += v.size();
                        }
                    matches = (double)res.size;
                }
                if(q >= 5) times.push_back(chrono::duration_cast<chrono::nanoseconds>(s1 - s0).count() / 1e6);
            }

            p.search_ms = median_of(times);
            p.resp_B    = resp;
            p.matches   = matches;
            out.push_back(p);
            next++;
        }
    }
}

void scale_morse(vector<ScalePoint> &out)
{
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    Mitra MITRA_;
    MoRSE_Setup(MITRA_, Bench_Ind_Width);

    vector<pair<string, int>> D = bench_workload(Bench_Scale[Bench_NScale - 1]);

    long long cum_ns = 0;
    int next = 0;

    for(int i = 0; i < (int)D.size(); i++)
    {
        vector<tuple<string, string>> u_tokens;

        auto t0 = chrono::high_resolution_clock::now();
        MoRSE_Update_client(MITRA_, true, D[i].second, D[i].first, Bench_Height, u_tokens);
        MoRSE_Update_server(MITRA_, u_tokens);
        auto t1 = chrono::high_resolution_clock::now();

        cum_ns += chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count();

        if(next < Bench_NScale && i + 1 == Bench_Scale[next])
        {
            ScalePoint p;
            p.updates   = Bench_Scale[next];
            p.build_ms  = cum_ns / 1e6;
            p.update_us = (cum_ns / 1e3) / p.updates;

            vector<double> times;
            double resp = 0, matches = 0;

            for(int q = 0; q < Bench_ScaleReps; q++)
            {
                tuple<int, int> rq = make_tuple(0, Bench_KS - 1);
                vector<string> CSet;
                vector<vector<string>> Stk, R;
                vector<string> result;

                auto s0 = chrono::high_resolution_clock::now();
                MoRSE_Search_client(MITRA_, rq, Bench_Height, CSet, Stk);
                MoRSE_Search_server(MITRA_, Stk, R);
                MoRSE_Search_post(MITRA_, CSet, R, result);
                auto s1 = chrono::high_resolution_clock::now();

                if(q == 0)
                {
                    resp = 0;
                    for(const auto &r : R) for(const auto &v : r) resp += v.size();
                    matches = (double)result.size();
                }
                if(q >= 5) times.push_back(chrono::duration_cast<chrono::nanoseconds>(s1 - s0).count() / 1e6);
            }

            p.search_ms = median_of(times);
            p.resp_B    = resp;
            p.matches   = matches;
            out.push_back(p);
            next++;
        }
    }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void write_storage(ofstream &f, const string &name, const Storage &S)
{
    f << name << "," << S.build_ms << "," << S.update_us << "," << S.entries << ","
      << S.per_update << "," << S.index_KB << "," << S.client_KB << "\n";
}

void write_search(ofstream &f, const string &name, const vector<SearchPoint> &pts)
{
    for(const auto &p : pts)
    {
        f << name << "," << p.width << "," << p.search_ms << "," << p.tokens << ","
          << p.tok_B << "," << p.resp_B << "," << p.matches << "\n";
    }
}

int main()
{
    cout << "=================== Head to head, part 1: Psi and MoRSE over MITRA ==================" << endl;
    cout << "  |W| = " << Bench_KS << ",  updates = " << Bench_Updates
         << ",  Psi buffer B = " << Bench_Buffer << endl << endl;

    Storage psi_S, morse_S;
    vector<SearchPoint> psi_pts, morse_pts;

    cout << "  running Psi ..." << endl;
    run_psi(psi_S, psi_pts);

    cout << "  running MoRSE ..." << endl;
    run_morse(morse_S, morse_pts);

    if(system("mkdir -p results") != 0) return 1;

    ofstream fs("results/mitra_storage.csv");
    fs << "scheme,build_ms,update_us,entries,entries_per_update,index_KB,client_KB\n";
    write_storage(fs, "Psi", psi_S);
    write_storage(fs, "MoRSE", morse_S);

    ofstream fq("results/mitra_search.csv");
    fq << "scheme,width,search_ms,tokens,token_bytes,response_bytes,matches\n";
    write_search(fq, "Psi", psi_pts);
    write_search(fq, "MoRSE", morse_pts);

    cout << endl << left << setw(10) << "scheme" << setw(14) << "update(us)"
         << setw(16) << "entries/upd" << setw(14) << "index(KB)" << setw(14) << "client(KB)" << endl;
    cout << string(68, '-') << endl;
    cout << left << fixed << setw(10) << "Psi" << setw(14) << setprecision(2) << psi_S.update_us
         << setw(16) << setprecision(3) << psi_S.per_update
         << setw(14) << setprecision(1) << psi_S.index_KB
         << setw(14) << setprecision(1) << psi_S.client_KB << endl;
    cout << left << fixed << setw(10) << "MoRSE" << setw(14) << setprecision(2) << morse_S.update_us
         << setw(16) << setprecision(3) << morse_S.per_update
         << setw(14) << setprecision(1) << morse_S.index_KB
         << setw(14) << setprecision(1) << morse_S.client_KB << endl << endl;

    cout << "  running the scale sweep ..." << endl;

    vector<ScalePoint> psi_sc, morse_sc;
    scale_psi(psi_sc);
    scale_morse(morse_sc);

    ofstream fc("results/mitra_scale.csv");
    fc << "scheme,updates,build_ms,update_us,search_ms,response_bytes,matches\n";
    for(const auto &p : psi_sc)
        fc << "Psi," << p.updates << "," << p.build_ms << "," << p.update_us << ","
           << p.search_ms << "," << p.resp_B << "," << p.matches << "\n";
    for(const auto &p : morse_sc)
        fc << "MoRSE," << p.updates << "," << p.build_ms << "," << p.update_us << ","
           << p.search_ms << "," << p.resp_B << "," << p.matches << "\n";

    cout << endl << "  wrote results/mitra_storage.csv, mitra_search.csv and mitra_scale.csv"
         << endl << endl;

    return 0;
}
