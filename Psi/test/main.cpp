/* We are implementing our proposed dynamic SSE scheme Psi supporting range query, built on top of
 * the static range scheme Pi and hence on the single-keyword static SSE MITRA.
 *
 * Psi buffers updates locally and offloads a whole buffer at a time as one epoch. A search asks
 * every epoch the same question Pi is asked, and the client sums the answers. So the quantity the
 * protocol defines across epochs is the number of matching documents, and that is what the checks
 * below verify, against a plaintext ground truth held by the driver.
 */

#include "../src/Psi.h"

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

/*
 * The plaintext model. It holds the documents that are live after the update sequence applied so
 * far, and answers a range in the clear. Every check compares Psi against this.
 */
struct Model
{
    map<string, int> live;                                                                  // "ind|w" -> w, for the documents currently present

    void update(const bool op, const string &ind, const int w)
    {
        string key = ind + "|" + to_string(w);

        if(op)
        {
            live[key] = w;
        }
        else
        {
            live.erase(key);
        }
    }

    long long count(const int a, const string &Delta1, const int b, const string &Delta2) const
    {
        long long c = 0;

        for(const auto &entry : live)
        {
            int w = entry.second;

            bool lower = (Delta1 == ">=") ? (w >= a) : (w > a);
            bool upper = (Delta2 == "<=") ? (w <= b) : (w < b);

            if(lower && upper)
            {
                c = c + 1;
            }
        }

        return c;
    }
};

// One update, applied to the scheme and to the model together
void apply(Psi &PSI_, Model &M, const bool op, const string &ind, const int w)
{
    vector<tuple<string, string>> u_tokens;

    PSI_.Update_client(op, ind, w, u_tokens);
    PSI_.Update_server(u_tokens);

    M.update(op, ind, w);
}

// One full Search protocol run; reports the bytes that crossed the wire and the tokens sent
PsiResult range_search(Psi &PSI_, const int a, const string &Delta1, const int b, const string &Delta2,
                       long long &comm_B, long long &tokens)
{
    tuple<int, int> range_query = make_tuple(a, b);

    vector<PsiToken> S_add, S_del;
    vector<PsiRes>   R_add, R_del;

    PSI_.Search_client(range_query, S_add, S_del);

    comm_B = 0;
    tokens = 0;

    for(const auto &S : {S_add, S_del})
    {
        for(const auto &s : S)
        {
            for(const auto &t : s.stk_a) { comm_B += (long long)t.size(); tokens++; }
            for(const auto &t : s.stk_b) { comm_B += (long long)t.size(); tokens++; }
        }
    }

    PSI_.Search_server(S_add, S_del, R_add, R_del);

    for(const auto &R : {R_add, R_del})
    {
        for(const auto &r : R)
        {
            for(const auto &v : r.res_a) { comm_B += (long long)v.size(); }
            for(const auto &v : r.res_b) { comm_B += (long long)v.size(); }
        }
    }

    return PSI_.Search_post(range_query, Delta1, Delta2, R_add, R_del);
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% The checks %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void check_empty(const int m)
{
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    Psi PSI_;
    PSI_.Setup(m, 100);

    long long comm = 0, tokens = 0;
    PsiResult got = range_search(PSI_, 0, ">=", m - 1, "<=", comm, tokens);

    report("a scheme with no updates answers zero and holds no epoch",
           got.size == 0 && PSI_.Epochs_add() == 0 && PSI_.Epochs_del() == 0 && tokens == 0,
           "answered " + to_string(got.size) + " with " + to_string(PSI_.Epochs_add())
         + " add epoch(s) and " + to_string(tokens) + " token(s)");
}

void check_buffer_only(const int m)
{
    /* Below capacity nothing is uploaded, so the answer comes entirely from the client's buffer.
     * A search that consulted only the server would answer zero here.
     */
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    const int B = 100;

    Psi PSI_;
    Model M;
    PSI_.Setup(m, B);

    for(int i = 0; i < B / 2; i++)
    {
        apply(PSI_, M, true, "ID" + to_string(i), i % m);
    }

    long long comm = 0, tokens = 0;
    PsiResult got = range_search(PSI_, 0, ">=", m - 1, "<=", comm, tokens);

    report("an update that is still buffered is visible to a search",
           got.size == M.count(0, ">=", m - 1, "<=") && PSI_.Epochs_add() == 0,
           "answered " + to_string(got.size) + ", expected " + to_string(M.count(0, ">=", m - 1, "<="))
         + ", with " + to_string(PSI_.Epochs_add()) + " epoch(s)");
}

void check_offload_boundary(const int m)
{
    /* The update that finds the buffer full must not be lost: the old contents are
     * converted away and the update that triggered the conversion is then recorded.
     */
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    const int B = 64;

    Psi PSI_;
    Model M;
    PSI_.Setup(m, B);

    for(int i = 0; i < B; i++)
    {
        apply(PSI_, M, true, "ID" + to_string(i), i % m);
    }

    bool before = (PSI_.Epochs_add() == 0 && PSI_.Buffered_add() == B);

    apply(PSI_, M, true, "ID" + to_string(B), B % m);                                       // The update that fills the buffer

    bool after = (PSI_.Epochs_add() == 1 && PSI_.Buffered_add() == 1);

    long long comm = 0, tokens = 0;
    PsiResult got = range_search(PSI_, 0, ">=", m - 1, "<=", comm, tokens);

    report("a full buffer is offloaded as one epoch and the triggering update is kept",
           before && after && got.size == (long long)(B + 1),
           "epochs " + to_string(PSI_.Epochs_add()) + ", buffered " + to_string(PSI_.Buffered_add())
         + ", answered " + to_string(got.size) + " of " + to_string(B + 1));

    report("an offloaded epoch is not re-uploaded by the next one",
           PSI_.Epochs_add() == 1, "the buffer was not cleared after the offload");
}

void check_many_epochs(const int m)
{
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    const int B = 200;
    const int n = 2000;

    Psi PSI_;
    Model M;
    PSI_.Setup(m, B);

    mt19937 gen(20260908);
    uniform_int_distribution<> value(0, m - 1);

    for(int i = 0; i < n; i++)
    {
        apply(PSI_, M, true, "ID" + to_string(i), value(gen));
    }

    bool all = true;
    string first_bad;

    uniform_int_distribution<> point(0, m - 1);

    for(int q = 0; q < 200; q++)
    {
        int a = point(gen), b = point(gen);
        if(a > b) swap(a, b);

        long long comm = 0, tokens = 0;
        long long got  = range_search(PSI_, a, ">=", b, "<=", comm, tokens).size;
        long long want = M.count(a, ">=", b, "<=");

        if(got != want)
        {
            all = false;
            if(first_bad.empty())
            {
                first_bad = "query [" + to_string(a) + ", " + to_string(b) + "]: got "
                          + to_string(got) + ", expected " + to_string(want);
            }
        }
    }

    report("200 random ranges over " + to_string(PSI_.Epochs_add()) + " add epochs", all, first_bad);
}

void check_deletions(const int m)
{
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    const int B = 100;
    const int n = 800;

    Psi PSI_;
    Model M;
    PSI_.Setup(m, B);

    mt19937 gen(4242);
    uniform_int_distribution<> value(0, m - 1);

    vector<tuple<string, int>> present;

    for(int i = 0; i < n; i++)
    {
        string ind = "ID" + to_string(i);
        int    w   = value(gen);

        apply(PSI_, M, true, ind, w);
        present.push_back(make_tuple(ind, w));
    }

    /* Delete a third of what was added. Every one of these was uploaded in an add epoch already,
     * so each has to reach the delete buffer and be subtracted at search.
     */
    shuffle(present.begin(), present.end(), gen);

    for(int i = 0; i < n / 3; i++)
    {
        apply(PSI_, M, false, get<0>(present[i]), get<1>(present[i]));
    }

    bool all = true;
    string first_bad;

    uniform_int_distribution<> point(0, m - 1);

    for(int q = 0; q < 200; q++)
    {
        int a = point(gen), b = point(gen);
        if(a > b) swap(a, b);

        long long comm = 0, tokens = 0;
        long long got  = range_search(PSI_, a, ">=", b, "<=", comm, tokens).size;
        long long want = M.count(a, ">=", b, "<=");

        if(got != want)
        {
            all = false;
            if(first_bad.empty())
            {
                first_bad = "query [" + to_string(a) + ", " + to_string(b) + "]: got "
                          + to_string(got) + ", expected " + to_string(want);
            }
        }
    }

    report("200 random ranges over " + to_string(PSI_.Epochs_add()) + " add and "
         + to_string(PSI_.Epochs_del()) + " delete epochs", all, first_bad);
}

void check_cancellation(const int m)
{
    /* The two BufferUp branches. A deletion of a still-buffered addition must leave no trace at
     * all, and an addition that cancels a pending deletion must not also be recorded -- otherwise
     * the document is counted twice against the add epoch that already holds it.
     */
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    const int B = 50;

    Psi PSI_;
    Model M;
    PSI_.Setup(m, B);

    apply(PSI_, M, true,  "X", 7);
    apply(PSI_, M, false, "X", 7);                                                          // Cancels the pending addition

    long long comm = 0, tokens = 0;
    PsiResult got = range_search(PSI_, 0, ">=", m - 1, "<=", comm, tokens);

    report("deleting a still-buffered addition leaves nothing behind",
           got.size == 0 && PSI_.Buffered_add() == 0 && PSI_.Buffered_del() == 0
        && PSI_.Epochs_del() == 0,
           "answered " + to_string(got.size) + ", buffers hold " + to_string(PSI_.Buffered_add())
         + " and " + to_string(PSI_.Buffered_del()));

    // Now fill the buffer so that the addition is uploaded, then delete and re-add it.
    for(int i = 0; i < B + 1; i++)
    {
        apply(PSI_, M, true, "ID" + to_string(i), i % m);
    }

    apply(PSI_, M, true,  "Y", 9);
    for(int i = 0; i < B; i++)                                                              // Push Y out to the server
    {
        apply(PSI_, M, true, "PAD" + to_string(i), 3);
    }

    bool uploaded = (PSI_.Epochs_add() >= 2);

    apply(PSI_, M, false, "Y", 9);                                                          // Pending deletion of an uploaded document
    bool pending = (PSI_.Buffered_del() == 1);

    apply(PSI_, M, true,  "Y", 9);                                                          // Cancels it; Y is still in its add epoch
    bool cancelled = (PSI_.Buffered_del() == 0);

    got = range_search(PSI_, 9, ">=", 9, "<=", comm, tokens);

    report("re-adding a pending deletion cancels it without double counting",
           uploaded && pending && cancelled && got.size == M.count(9, ">=", 9, "<="),
           "answered " + to_string(got.size) + ", expected " + to_string(M.count(9, ">=", 9, "<="))
         + "; uploaded " + to_string(uploaded) + ", pending " + to_string(pending)
         + ", cancelled " + to_string(cancelled));
}

void check_query_types(const int m)
{
    /* All four combinations of the delimiters, and endpoints that no document carries. An absent
     * endpoint has u = l - 1 in every epoch that holds it, so it needs no special case anywhere.
     */
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    const int B = 60;

    Psi PSI_;
    Model M;
    PSI_.Setup(m, B);

    mt19937 gen(777);
    uniform_int_distribution<> value(0, m - 1);

    for(int i = 0; i < 500; i++)
    {
        int w = value(gen);
        if(w == 11 || w == 12) w = 13;                                                      // Leave 11 and 12 absent from every epoch
        apply(PSI_, M, true, "ID" + to_string(i), w);
    }

    const string d1[2] = {">=", ">"};
    const string d2[2] = {"<=", "<"};

    bool all = true;
    string first_bad;

    const int probes[6][2] = {{0, m - 1}, {5, 20}, {11, 12}, {11, 30}, {4, 12}, {13, 13}};

    for(int p = 0; p < 6; p++)
    {
        for(int i = 0; i < 2; i++)
        {
            for(int j = 0; j < 2; j++)
            {
                long long comm = 0, tokens = 0;
                long long got  = range_search(PSI_, probes[p][0], d1[i], probes[p][1], d2[j], comm, tokens).size;
                long long want = M.count(probes[p][0], d1[i], probes[p][1], d2[j]);

                if(got != want)
                {
                    all = false;
                    if(first_bad.empty())
                    {
                        first_bad = "query " + d1[i] + to_string(probes[p][0]) + " and "
                                  + d2[j] + to_string(probes[p][1]) + ": got " + to_string(got)
                                  + ", expected " + to_string(want);
                    }
                }
            }
        }
    }

    report("all four delimiter pairs, including endpoints absent from every epoch", all, first_bad);
}

void check_volume_hiding(const int m)
{
    /* Psi inherits Pi's constant cost within an epoch. So the traffic depends on the number of
     * epochs and on nothing else -- not on the width of the range, and not on how many documents
     * match. What a search does reveal is the epoch count, hence the number of updates to within
     * the buffer capacity.
     */
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    const int B = 100;

    Psi PSI_;
    Model M;
    PSI_.Setup(m, B);

    mt19937 gen(31415);
    uniform_int_distribution<> value(0, m - 1);

    vector<int> held(1000, -1);

    for(int i = 0; i < 1000; i++)
    {
        held[i] = value(gen);
        apply(PSI_, M, true, "ID" + to_string(i), held[i]);
    }
    for(int i = 0; i < 300; i++)
    {
        apply(PSI_, M, false, "ID" + to_string(i), held[i]);                                // Enough deletions to raise delete epochs alongside the add epochs
    }

    long long comm_narrow = 0, comm_wide = 0, comm_empty = 0;
    long long tok_narrow = 0, tok_wide = 0, tok_empty = 0;

    PsiResult narrow = range_search(PSI_, m / 2, ">=", m / 2 + 1, "<=", comm_narrow, tok_narrow);
    PsiResult wide   = range_search(PSI_, 0, ">=", m - 1, "<=", comm_wide, tok_wide);
    PsiResult empty  = range_search(PSI_, 1, ">=", 0, "<=", comm_empty, tok_empty);

    report("search traffic is identical whatever the result size",
           comm_narrow == comm_wide && comm_wide == comm_empty,
           "narrow " + to_string(comm_narrow) + " B, wide " + to_string(comm_wide)
         + " B, empty " + to_string(comm_empty) + " B, for result sizes "
         + to_string(narrow.size) + ", " + to_string(wide.size) + ", " + to_string(empty.size));

    long long epochs = PSI_.Epochs_add() + PSI_.Epochs_del();

    report("a range sends two tokens per epoch and nothing more",
           tok_wide == 2 * epochs,
           "sent " + to_string(tok_wide) + " tokens over " + to_string(epochs) + " epochs");

    long long comm_point = 0, tok_point = 0;
    PsiResult point = range_search(PSI_, m / 2, ">=", m / 2, "<=", comm_point, tok_point);

    report("a point query sends one token per epoch and half the traffic",
           tok_point == epochs && comm_point * 2 == comm_wide,
           "sent " + to_string(tok_point) + " tokens and " + to_string(comm_point)
         + " B, against " + to_string(comm_wide) + " B for a range");

    cout << "        (" << epochs << " epochs, " << comm_wide << " bytes for result sizes "
         << narrow.size << ", " << wide.size << " and " << empty.size << ")" << endl;
}

void check_mixed_stress(const int m)
{
    /* A long run of interleaved additions and deletions over a fixed pool of documents, so that
     * every path through BufferUp is taken many times and the cancellations straddle offloads in
     * both directions. The sequence respects the scheme's contract: a document is only added while
     * absent and only deleted while present.
     */
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    const int B     = 250;
    const int Pool  = 600;
    const int Steps = 20000;

    Psi PSI_;
    Model M;
    PSI_.Setup(m, B);

    mt19937 gen(90909);
    uniform_int_distribution<> slot(0, Pool - 1);
    uniform_int_distribution<> value(0, m - 1);
    uniform_int_distribution<> kw(0, m - 1);

    vector<int> held(Pool, -1);                                                             // -1 while that document is absent

    bool all = true;
    string first_bad;

    for(int s = 0; s < Steps; s++)
    {
        int i = slot(gen);
        string ind = "ID" + to_string(i);

        if(held[i] >= 0)
        {
            apply(PSI_, M, false, ind, held[i]);                                            // Present, so delete it
            held[i] = -1;
        }
        else
        {
            int w = value(gen);                                                             // Absent, so add it, possibly under a new value
            apply(PSI_, M, true, ind, w);
            held[i] = w;
        }

        if(s % 2000 == 1999)                                                                // Check while the buffers are part full, not only at the end
        {
            int a = kw(gen), b = kw(gen);
            if(a > b) swap(a, b);

            long long comm = 0, tokens = 0;
            PsiResult got  = range_search(PSI_, a, ">=", b, "<=", comm, tokens);
            long long want = M.count(a, ">=", b, "<=");

            if(!got.ok || got.size != want)
            {
                all = false;
                if(first_bad.empty())
                {
                    first_bad = "after " + to_string(s + 1) + " updates, query ["
                              + to_string(a) + ", " + to_string(b) + "]: got "
                              + to_string(got.size) + ", expected " + to_string(want);
                }
            }
        }
    }

    for(int q = 0; q < 200 && all; q++)
    {
        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);

        long long comm = 0, tokens = 0;
        PsiResult got  = range_search(PSI_, a, ">=", b, "<=", comm, tokens);
        long long want = M.count(a, ">=", b, "<=");

        if(!got.ok || got.size != want)
        {
            all = false;
            first_bad = "query [" + to_string(a) + ", " + to_string(b) + "]: got "
                      + to_string(got.size) + ", expected " + to_string(want);
        }
    }

    report(to_string(Steps) + " interleaved additions and deletions over "
         + to_string(PSI_.Epochs_add()) + " add and " + to_string(PSI_.Epochs_del())
         + " delete epochs", all, first_bad);
}

void check_flush(const int m)
{
    /* Flush uploads what the buffer still holds. It answers the same question afterwards, from the
     * server alone, which is the state a benchmark measures.
     */
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    const int B = 300;

    Psi PSI_;
    Model M;
    PSI_.Setup(m, B);

    mt19937 gen(5150);
    uniform_int_distribution<> value(0, m - 1);

    vector<int> held(700, -1);

    for(int i = 0; i < 700; i++)
    {
        held[i] = value(gen);
        apply(PSI_, M, true, "ID" + to_string(i), held[i]);
    }
    for(int i = 0; i < 100; i++)
    {
        apply(PSI_, M, false, "ID" + to_string(i), held[i]);                                // Deleting under the value it was added with, as the contract requires
    }

    long long comm = 0, tokens = 0;
    long long before = range_search(PSI_, 0, ">=", m - 1, "<=", comm, tokens).size;

    vector<tuple<string, string>> u_tokens;
    PSI_.Flush(u_tokens);
    PSI_.Update_server(u_tokens);

    long long after = range_search(PSI_, 0, ">=", m - 1, "<=", comm, tokens).size;

    report("a flush uploads the buffer without changing the answer",
           before == after && PSI_.Buffered_add() == 0 && PSI_.Buffered_del() == 0,
           "answered " + to_string(before) + " before the flush and " + to_string(after)
         + " after, with " + to_string(PSI_.Buffered_add()) + " and "
         + to_string(PSI_.Buffered_del()) + " still buffered");
}

void check_response_hiding(const int m)
{
    /* Psi hands Sigma the rank boundaries of each keyword, so a response-revealing backend would
     * show the server u - l + 1: the exact number of that epoch's documents carrying the keyword.
     * What comes back must therefore not be the stored pair.
     */
    if(system("rm -rf Sigma_map1 Server_map2") != 0) return;

    const int B = 40;

    Psi PSI_;
    Model M;
    PSI_.Setup(m, B);

    for(int i = 0; i < B + 1; i++)
    {
        apply(PSI_, M, true, "ID" + to_string(i), i % m);
    }

    tuple<int, int> range_query = make_tuple(3, 3);

    vector<PsiToken> S_add, S_del;
    vector<PsiRes>   R_add, R_del;

    PSI_.Search_client(range_query, S_add, S_del);
    PSI_.Search_server(S_add, S_del, R_add, R_del);

    PsiResult got = PSI_.Search_post(range_query, ">=", "<=", R_add, R_del);

    bool masked = true;
    for(const auto &r : R_add)
    {
        for(const auto &v : r.res_a)
        {
            int l = 0, u = 0;
            if(decode_lu(v.substr(0, Pi_Ind_Width), l, u) && l == got.res_add[0].start)
            {
                masked = false;                                                             // The server returned something readable as the pair
            }
        }
    }

    report("what the server returns is masked, not the stored pair", masked,
           "a returned value decoded to the boundary the client recovered");
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

int main()
{
    cout << "============================ PSI: Correctness Self Check ============================" << endl;

    const int m = 64;

    auto t0 = chrono::high_resolution_clock::now();

    check_empty(m);
    check_buffer_only(m);
    check_offload_boundary(m);
    check_many_epochs(m);
    check_deletions(m);
    check_cancellation(m);
    check_mixed_stress(m);
    check_flush(m);
    check_query_types(m);
    check_volume_hiding(m);
    check_response_hiding(m);

    auto t1 = chrono::high_resolution_clock::now();

    cout << "-------------------------------------------------------------------------------------" << endl;
    if(failures == 0)
    {
        cout << "  All checks passed." << endl;
    }
    else
    {
        cout << "  " << failures << " check(s) failed." << endl;
    }

    cout << "  The whole check took "
         << chrono::duration_cast<chrono::milliseconds>(t1 - t0).count() << " ms" << endl << endl;

    return failures == 0 ? 0 : 1;
}
