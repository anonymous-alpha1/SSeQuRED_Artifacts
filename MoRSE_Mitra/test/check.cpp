/* Correctness self check for MoRSE on MITRA.
 *
 * The range logic is a verbatim copy of the FAST-backed implementation in MoRSE/, so GetBRC is
 * checked exhaustively here as well: the copy has to be verified in its own right, and running the
 * same check on both is what would catch the two drifting apart.
 *
 * The end-to-end checks then confirm that swapping the backend changed nothing observable about the
 * answers, and that the response-hiding property the swap was made for actually holds.
 */

#include "../src/MoRSE_Mitra.h"

#include <chrono>
#include <map>
#include <set>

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

/* The leaves a prefix covers. A keyword is written as an (m+1)-bit string, so a prefix of length L
 * fixes the top L bits and leaves the remaining m+1-L free.
 */
void covered(const string &prefix, const int m, int &low, int &high)
{
    int value = 0;
    for(char c : prefix)
    {
        value = (value << 1) | (c == '1' ? 1 : 0);
    }

    int free_bits = (m + 1) - (int)prefix.size();

    low  = value << free_bits;
    high = low + (1 << free_bits) - 1;
}

void check_brc_exhaustive()
{
    bool all = true;
    string first_bad;

    size_t worst = 0;
    int    worst_m = 0;

    for(int m = 1; m <= 8 && all; m++)
    {
        int span = 1 << m;

        for(int a = 0; a < span && all; a++)
        {
            for(int b = a; b < span && all; b++)
            {
                tuple<int, int> range_query = make_tuple(a, b);
                vector<string> BRC = GetBRCm(range_query, m);

                if(BRC.size() > worst)
                {
                    worst   = BRC.size();
                    worst_m = m;
                }

                vector<int> hits(span, 0);
                bool outside = false;

                for(const string &p : BRC)
                {
                    int low = 0, high = 0;
                    covered(p, m, low, high);

                    if(high >= span)
                    {
                        outside = true;
                    }

                    for(int v = low; v <= high && v < span; v++)
                    {
                        hits[v] = hits[v] + 1;
                    }
                }

                for(int v = 0; v < span; v++)
                {
                    int want = (v >= a && v <= b) ? 1 : 0;

                    if(hits[v] != want)
                    {
                        all = false;
                        first_bad = "m = " + to_string(m) + ", range [" + to_string(a) + ", "
                                  + to_string(b) + "]: keyword " + to_string(v) + " covered "
                                  + to_string(hits[v]) + " times, expected " + to_string(want);
                        break;
                    }
                }

                if(all && outside)
                {
                    all = false;
                    first_bad = "m = " + to_string(m) + ", range [" + to_string(a) + ", "
                              + to_string(b) + "]: a node reaches past the keyword space";
                }
            }
        }
    }

    report("GetBRC covers every range exactly, for every range of every space up to 2^8", all, first_bad);

    if(all)
    {
        cout << "        (largest cover was " << worst << " nodes, at m = " << worst_m
             << ", against the 2m bound of " << 2 * worst_m << ")" << endl;
    }
}

// The plaintext answer: the identifiers of the live documents whose keyword lies in the range
set<string> ground_truth(const map<string, int> &live, const int a, const int b)
{
    set<string> want;

    for(const auto &entry : live)
    {
        if(entry.second >= a && entry.second <= b)
        {
            want.insert(entry.first);
        }
    }

    return want;
}

// One full Search protocol run, with the tokens sent and the bytes returned
set<string> range_search(Mitra &MITRA_, const int a, const int b, const int m,
                         size_t &nodes, size_t &tokens, long long &comm_B)
{
    tuple<int, int> range_query = make_tuple(a, b);

    vector<string> CSet;
    vector<vector<string>> S, R;
    vector<string> search_result;

    MoRSE_Search_client(MITRA_, range_query, m, CSet, S);
    MoRSE_Search_server(MITRA_, S, R);
    MoRSE_Search_post(MITRA_, CSet, R, search_result);

    nodes  = CSet.size();
    tokens = 0;
    comm_B = 0;

    for(const auto &s : S)
    {
        tokens = tokens + s.size();
        for(const auto &t : s) comm_B += (long long)t.size();
    }
    for(const auto &r : R)
    {
        for(const auto &v : r) comm_B += (long long)v.size();
    }

    return set<string>(search_result.begin(), search_result.end());
}

void check_end_to_end()
{
    const int m       = 7;                                                                  // A keyword space of 2^7 = 128
    const int span    = 1 << m;
    const int Size_ID = 400;

    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    Mitra MITRA_;
    MoRSE_Setup(MITRA_);

    map<string, int> live;

    mt19937 gen(20260908);
    uniform_int_distribution<> value(0, span - 1);

    size_t entries_per_update = 0;

    for(int i = 0; i < Size_ID; i++)
    {
        string ind = to_string(i);
        int    w   = value(gen);

        vector<tuple<string, string>> u_tokens;
        MoRSE_Update_client(MITRA_, true, w, ind, m, u_tokens);
        MoRSE_Update_server(MITRA_, u_tokens);

        entries_per_update = u_tokens.size();                                               // Observed on a real update; MITRA advances a counter per call, so
        live[ind] = w;                                                                      // there is no way to ask without also writing
    }

    report("an update writes one entry per node of the root-to-leaf path",
           entries_per_update == (size_t)(m + 1),
           "wrote " + to_string(entries_per_update) + " entries, expected " + to_string(m + 1));

    bool all = true;
    string first_bad;

    uniform_int_distribution<> kw(0, span - 1);

    for(int q = 0; q < 300 && all; q++)
    {
        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);

        size_t nodes = 0, tokens = 0;
        long long comm = 0;

        set<string> got  = range_search(MITRA_, a, b, m, nodes, tokens, comm);
        set<string> want = ground_truth(live, a, b);

        if(got != want)
        {
            all = false;
            first_bad = "range [" + to_string(a) + ", " + to_string(b) + "]: got "
                      + to_string(got.size()) + " identifiers, expected " + to_string(want.size());
        }
    }

    report("300 random ranges over " + to_string(Size_ID) + " documents", all, first_bad);

    // Delete a quarter of them and ask again.
    vector<pair<string, int>> present(live.begin(), live.end());
    shuffle(present.begin(), present.end(), gen);

    for(int i = 0; i < Size_ID / 4; i++)
    {
        vector<tuple<string, string>> u_tokens;
        MoRSE_Update_client(MITRA_, false, present[i].second, present[i].first, m, u_tokens);
        MoRSE_Update_server(MITRA_, u_tokens);

        live.erase(present[i].first);
    }

    all = true;
    first_bad.clear();

    for(int q = 0; q < 300 && all; q++)
    {
        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);

        size_t nodes = 0, tokens = 0;
        long long comm = 0;

        set<string> got  = range_search(MITRA_, a, b, m, nodes, tokens, comm);
        set<string> want = ground_truth(live, a, b);

        if(got != want)
        {
            all = false;
            first_bad = "range [" + to_string(a) + ", " + to_string(b) + "]: got "
                      + to_string(got.size()) + " identifiers, expected " + to_string(want.size());
        }
    }

    report("300 random ranges after deleting a quarter of the documents", all, first_bad);

    /* The two costs that grow. The token count follows the size of the best range cover, and the
     * response follows the number of matches. Both are what Psi answers with a fixed two tokens
     * and two entries per epoch, so both are measured rather than asserted.
     */
    size_t n_point = 0, n_half = 0, n_full = 0, t_point = 0, t_half = 0, t_full = 0;
    long long c_point = 0, c_half = 0, c_full = 0;

    set<string> r_point = range_search(MITRA_, span / 2, span / 2, m, n_point, t_point, c_point);
    set<string> r_half  = range_search(MITRA_, span / 4, span / 4 + span / 2 - 1, m, n_half, t_half, c_half);
    set<string> r_full  = range_search(MITRA_, 0, span - 1, m, n_full, t_full, c_full);

    report("the response grows with the number of matches",
           c_point < c_half && c_half < c_full && r_full.size() == live.size(),
           "point " + to_string(c_point) + " B, half " + to_string(c_half)
         + " B, all " + to_string(c_full) + " B");

    cout << "        (" << n_point << ", " << n_half << " and " << n_full
         << " covering nodes; " << c_point << ", " << c_half << " and " << c_full
         << " bytes for " << r_point.size() << ", " << r_half.size() << " and "
         << r_full.size() << " matches)" << endl;

    /* Response hiding. The whole reason for building this instantiation is that Psi's backend hides
     * its responses, so MoRSE's has to as well or the comparison is between backends. What the
     * server hands back must therefore not be readable as an identifier.
     */
    tuple<int, int> range_query = make_tuple(0, span - 1);

    vector<string> CSet;
    vector<vector<string>> S, R;
    vector<string> search_result;

    MoRSE_Search_client(MITRA_, range_query, m, CSet, S);
    MoRSE_Search_server(MITRA_, S, R);
    MoRSE_Search_post(MITRA_, CSet, R, search_result);

    set<string> returned(search_result.begin(), search_result.end());

    bool masked = true;
    for(const auto &r : R)
    {
        for(string v : r)
        {
            if(v.size() >= (size_t)MITRA_.width_ind)
            {
                string as_ind = v.substr(0, MITRA_.width_ind);
                ind_Depadding(as_ind);
                if(returned.count(as_ind) > 0)
                {
                    masked = false;                                                         // The server held something readable as a returned identifier
                }
            }
        }
    }

    report("what the server returns is masked, not the identifiers", masked,
           "a value the server returned decoded to an identifier the client recovered");
}

int main()
{
    cout << "======================= MoRSE on MITRA: Correctness Self Check ======================" << endl;

    check_brc_exhaustive();
    check_end_to_end();

    cout << "-------------------------------------------------------------------------------------" << endl;
    if(failures == 0)
    {
        cout << "  All checks passed." << endl;
    }
    else
    {
        cout << "  " << failures << " check(s) failed." << endl;
    }
    cout << endl;

    return failures == 0 ? 0 : 1;
}
