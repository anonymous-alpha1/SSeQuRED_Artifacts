/* Correctness self check for (RS)^2, the reduced-storage range DSSE of Wang et al.
 * (DSEE_Wang22.pdf, Figure 4), kept apart from main.cpp so the interactive driver there is
 * untouched.
 *
 * (RS)^2 is stateful across searches in a way MoRSE is not: a search moves the results it finds out
 * of T_e and into T_c, gives the covering node a fresh key, and resets that node's update counter.
 * So the interesting cases are not single searches but sequences -- update, search, update again,
 * search again -- and that is what most of the checks below are.
 */

#include "../src/RS_Square.h"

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

const int Ind_Width = 15;                                                                   // (RS)^2 XORs ind||op against a 16-byte mask, so ind is exactly 15 bytes

string pad(const string &id)
{
    int padding = Ind_Width - (int)id.size();
    if(padding < 0)
    {
        cerr << "Identifier too long for the fixed width" << endl;
        return id.substr(0, Ind_Width);
    }
    return id + string(padding, '_');
}

string unpad(const string &id)
{
    size_t last = id.find_last_not_of('_');
    return last == string::npos ? "" : id.substr(0, last + 1);
}

// One update, applied to the scheme and to the plaintext model together
void apply(DSSE &RS_2, map<string, int> &live, const int m, const bool op, const string &id, const int w)
{
    vector<tuple<string, string>> t_u;

    RS_2.Update_client(m, op, pad(id), w, t_u);
    RS_2.Update_server(t_u);

    if(op) live[id] = w;
    else   live.erase(id);
}

// One full Search protocol run
set<string> search(DSSE &RS_2, const int m, const int a, const int b, size_t &tokens)
{
    tuple<int, int> range_query = make_tuple(a, b);

    vector<tuple<string, string, int>> t_q;
    vector<string> R;

    RS_2.Search_client(m, range_query, t_q);
    RS_2.Search_server(t_q, R);

    tokens = t_q.size();

    set<string> got;
    for(const string &id : R)
    {
        got.insert(unpad(id));
    }

    return got;
}

set<string> ground_truth(const map<string, int> &live, const int a, const int b)
{
    set<string> want;
    for(const auto &e : live)
    {
        if(e.second >= a && e.second <= b) want.insert(e.first);
    }
    return want;
}

string describe(const set<string> &s)
{
    string out = "{";
    int n = 0;
    for(const auto &e : s)
    {
        if(n++) out += ", ";
        if(n > 6) { out += "..."; break; }
        out += e;
    }
    return out + "}";
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% The checks %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void check_basic(const int m)
{
    if(system("rm -rf map1_W map2_T_e map3_T_c") != 0) return;

    DSSE RS_2;
    RS_2.Setup();

    map<string, int> live;
    const int span = 1 << m;

    for(int i = 0; i < 200; i++)
    {
        apply(RS_2, live, m, true, "ID" + to_string(i), i % span);
    }

    size_t tokens = 0;
    set<string> got  = search(RS_2, m, 0, span - 1, tokens);
    set<string> want = ground_truth(live, 0, span - 1);

    report("a first search over the whole space returns every document",
           got == want, "got " + to_string(got.size()) + ", expected " + to_string(want.size()));
}

void check_repeat_search(const int m)
{
    /* Searching twice must give the same answer. The first search empties T_e into T_c, so the
     * second one is served entirely from the archive.
     */
    if(system("rm -rf map1_W map2_T_e map3_T_c") != 0) return;

    DSSE RS_2;
    RS_2.Setup();

    map<string, int> live;
    const int span = 1 << m;

    for(int i = 0; i < 100; i++)
    {
        apply(RS_2, live, m, true, "ID" + to_string(i), i % span);
    }

    size_t tokens = 0;
    set<string> first  = search(RS_2, m, 0, span - 1, tokens);
    set<string> second = search(RS_2, m, 0, span - 1, tokens);

    report("searching the same range twice gives the same answer",
           first == second && first == ground_truth(live, 0, span - 1),
           "first " + to_string(first.size()) + ", second " + to_string(second.size()));
}

void check_update_after_search(const int m)
{
    /* The case the construction turns on. A search over the whole space puts the root into the
     * client's map W with a fresh key and c^u = 0. Every later update walks its ancestors, finds
     * the root present, and takes (k_tau, c^u) from it -- so the address it writes is
     * H1(k_tau || c^u + 1). If nothing advances c^u, two updates in a row write the same address
     * and the second overwrites the first.
     */
    if(system("rm -rf map1_W map2_T_e map3_T_c") != 0) return;

    DSSE RS_2;
    RS_2.Setup();

    map<string, int> live;
    const int span = 1 << m;

    apply(RS_2, live, m, true, "A", 0);

    size_t tokens = 0;
    search(RS_2, m, 0, span - 1, tokens);                                                   // Retrieves the root, so W[root] is now set

    apply(RS_2, live, m, true, "B", 1);                                                     // Two further updates, both walking through the root
    apply(RS_2, live, m, true, "C", 2);

    set<string> got  = search(RS_2, m, 0, span - 1, tokens);
    set<string> want = ground_truth(live, 0, span - 1);

    report("two updates after a search are both kept",
           got == want,
           "got " + describe(got) + ", expected " + describe(want));
}

void check_interleaved(const int m)
{
    /* Long interleaving of updates and searches, which is how the scheme is actually used and the
     * only way the archive, the key rotation and the counter reset all get exercised together.
     */
    if(system("rm -rf map1_W map2_T_e map3_T_c") != 0) return;

    DSSE RS_2;
    RS_2.Setup();

    map<string, int> live;
    const int span = 1 << m;

    mt19937 gen(20260908);
    uniform_int_distribution<> value(0, span - 1);
    uniform_int_distribution<> kw(0, span - 1);

    bool all = true;
    string first_bad;

    int next = 0;

    for(int round = 0; round < 20 && all; round++)
    {
        for(int i = 0; i < 25; i++)
        {
            apply(RS_2, live, m, true, "ID" + to_string(next++), value(gen));
        }

        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);

        size_t tokens = 0;
        set<string> got  = search(RS_2, m, a, b, tokens);
        set<string> want = ground_truth(live, a, b);

        if(got != want)
        {
            all = false;
            first_bad = "round " + to_string(round) + ", range [" + to_string(a) + ", "
                      + to_string(b) + "]: got " + to_string(got.size())
                      + ", expected " + to_string(want.size());
        }
    }

    report("20 rounds of 25 updates followed by a range query", all, first_bad);
}

void check_deletions(const int m)
{
    if(system("rm -rf map1_W map2_T_e map3_T_c") != 0) return;

    DSSE RS_2;
    RS_2.Setup();

    map<string, int> live;
    const int span = 1 << m;

    mt19937 gen(4242);
    uniform_int_distribution<> value(0, span - 1);

    vector<pair<string, int>> added;

    for(int i = 0; i < 200; i++)
    {
        string id = "ID" + to_string(i);
        int    w  = value(gen);
        apply(RS_2, live, m, true, id, w);
        added.push_back(make_pair(id, w));
    }

    shuffle(added.begin(), added.end(), gen);

    for(int i = 0; i < 50; i++)
    {
        apply(RS_2, live, m, false, added[i].first, added[i].second);
    }

    size_t tokens = 0;
    set<string> got  = search(RS_2, m, 0, span - 1, tokens);
    set<string> want = ground_truth(live, 0, span - 1);

    report("deletions before any search cancel their additions",
           got == want, "got " + to_string(got.size()) + ", expected " + to_string(want.size()));
}

void check_delete_after_search(const int m)
{
    /* A deletion whose addition has already been archived into T_c. The server loads RSet from the
     * archive and has to remove the identifier from it, rather than from the entries it is reading
     * out of T_e.
     */
    if(system("rm -rf map1_W map2_T_e map3_T_c") != 0) return;

    DSSE RS_2;
    RS_2.Setup();

    map<string, int> live;
    const int span = 1 << m;

    apply(RS_2, live, m, true, "X", 3);
    apply(RS_2, live, m, true, "Y", 3);

    size_t tokens = 0;
    search(RS_2, m, 0, span - 1, tokens);                                                   // Archives both into T_c

    apply(RS_2, live, m, false, "X", 3);                                                    // Now delete one of them

    set<string> got  = search(RS_2, m, 0, span - 1, tokens);
    set<string> want = ground_truth(live, 0, span - 1);

    report("a deletion removes a document that an earlier search had archived",
           got == want, "got " + describe(got) + ", expected " + describe(want));
}

void check_stress(const int m)
{
    /* Mixed additions and deletions with a range query between every batch, over a keyword space
     * large enough that a query's cover contains several internal nodes rather than just the root.
     * This is what exercises the counter advance on retrieved ancestors from every direction: nodes
     * retrieved at different times, nodes never retrieved, and updates routed through both.
     */
    if(system("rm -rf map1_W map2_T_e map3_T_c") != 0) return;

    DSSE RS_2;
    RS_2.Setup();

    map<string, int> live;
    const int span = 1 << m;
    const int Pool = 300;

    mt19937 gen(777777);
    uniform_int_distribution<> slot(0, Pool - 1);
    uniform_int_distribution<> value(0, span - 1);
    uniform_int_distribution<> kw(0, span - 1);

    vector<int> held(Pool, -1);                                                             // -1 while that document is absent

    bool all = true;
    string first_bad;

    for(int round = 0; round < 40 && all; round++)
    {
        for(int i = 0; i < 40; i++)
        {
            int s = slot(gen);
            string id = "ID" + to_string(s);

            if(held[s] >= 0)
            {
                apply(RS_2, live, m, false, id, held[s]);                                   // Present, so delete it
                held[s] = -1;
            }
            else
            {
                int w = value(gen);                                                         // Absent, so add it under a fresh value
                apply(RS_2, live, m, true, id, w);
                held[s] = w;
            }
        }

        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);

        size_t tokens = 0;
        set<string> got  = search(RS_2, m, a, b, tokens);
        set<string> want = ground_truth(live, a, b);

        if(got != want)
        {
            all = false;
            first_bad = "round " + to_string(round) + ", range [" + to_string(a) + ", "
                      + to_string(b) + "]: got " + to_string(got.size())
                      + ", expected " + to_string(want.size());
        }
    }

    report("40 rounds of 40 mixed updates and a range query, |W| = " + to_string(span),
           all, first_bad);
}

int main()
{
    cout << "=========================== (RS)^2: Correctness Self Check ==========================" << endl;

    const int m = 4;                                                                        // A keyword space of 2^4 = 16, small enough to reason about

    check_basic(m);
    check_repeat_search(m);
    check_update_after_search(m);
    check_deletions(m);
    check_delete_after_search(m);
    check_interleaved(m);
    check_stress(6);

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
