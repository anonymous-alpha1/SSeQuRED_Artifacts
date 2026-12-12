#ifndef PSI
#define PSI

#include "../../Pi/src/Pi.h"                                                                              // Psi is an iterated Pi, and reuses e_s-Gen and the rank codec

#include <unordered_map>

/*
 * Psi is the dynamic range-query SSE of the SSEQuRD framework. The client does not send an update
 * to the server when it happens. It accumulates updates in a local buffer, and when the buffer
 * fills it treats the contents as a small static database, runs Pi's setup over it, and ships the
 * result as one more epoch. So Psi is Pi applied repeatedly, and every property of Pi holds within
 * an epoch: one entry per keyword, two tokens per range, and a response the server cannot read.
 *
 * Every epoch is set up under its own key K_ep = F(K, op||ep), derived from the one key the client
 * holds. Two epochs therefore share no address, which is what makes successive uploads unlinkable to
 * the server and is the source of the forward privacy claimed for Psi; it is also what lets the
 * security proof treat the epochs as independent Sigma instances. Keywords need no tag of their own,
 * and one physical key-value store can still hold every epoch at once.
 */

/*
 * The buffer capacity B is the scheme's one tuning knob, and it pulls in a single direction. After
 * U updates the server holds U/B epochs and a search sends 2(U/B) tokens, while an epoch costs m
 * entries whatever it holds -- the price of writing every keyword of the space, present in that
 * buffer or not, which is what hides the volume. So a small buffer is expensive at both ends and B
 * should be as large as the client can hold. The cost of holding it is O(B) client storage and an
 * update that is not visible to a search for up to B updates.
 */
const int Psi_Default_Buffer = 10000;

/*
 * The contract on the update sequence. A search is answered by counting: the entries the add epochs
 * hold for the range, less the entries the delete epochs hold, plus the buffer's net contribution.
 * That is the true result exactly when the sequence is well formed, meaning
 *
 *      an addition names a document that is not currently present, and
 *      a deletion names one that is.
 *
 * A repeated addition of a live document is counted twice, and a deletion of an absent one
 * subtracts a document that was never there. Neither can be detected: the client would have to
 * remember every identifier it has ever uploaded, which is the O(n) state the buffer exists to
 * avoid. So this is a property of the scheme rather than of the implementation, and it is the same
 * assumption the counting argument in the paper rests on. Within one buffer the map keyed on
 * ind||w does absorb an exact repeat, but nothing spanning an offload can be caught.
 */

SecByteBlock Psi_EpochKey(const SecByteBlock &K, const bool op, const int ep);                            // K_ep^op = F(K, op||ep), the key of one epoch's Sigma instance

struct PsiToken                                                                                           // What one epoch is asked, at most one token per terminal
{
    vector<string> stk_a;
    vector<string> stk_b;
};

struct PsiRes                                                                                             // What one epoch answers, still masked
{
    vector<string> res_a;
    vector<string> res_b;
};

/*
 * An epoch answers with a run of ranks in its own database, and the runs of two epochs are not
 * comparable: rank 3 of epoch 1 and rank 3 of epoch 2 are different documents. What is defined
 * across epochs is the count, and that is what `size` holds. The per-epoch runs are kept because
 * they are what a client would use to fetch the matching records from each epoch's store.
 */
struct PsiResult
{
    vector<PiResult> res_add;                                                                             // One run per add epoch, in that epoch's rank space
    vector<PiResult> res_del;                                                                             // One run per delete epoch
    long long buffered = 0;                                                                               // Net contribution of the updates not yet uploaded
    long long size     = 0;                                                                               // Documents matching the range, over the whole history
    bool      ok       = true;                                                                            // False if any epoch failed to decode, so `size` is short
};

class Psi
{
    private:

        Mitra MITRA_;                                                                                     // Sigma, the response-hiding static SSE of every epoch

        int m = 0;                                                                                        // |W|, the keyword space, fixed at setup
        int capacity = Psi_Default_Buffer;                                                                // B

        int ep_add = 0;                                                                                   // Epochs already uploaded; the next one is ep_op + 1
        int ep_del = 0;

        /*
         * Updates taken in since the last upload of that type. Fullness is counted in updates, not in
         * surviving buffer entries: a cancellation shrinks the buffer, so counting entries would make
         * the moment of an upload depend on the content of the update sequence, which a server that
         * knows B could read off the timing. An epoch costs |W| entries whatever it carries, so
         * counting updates instead costs nothing.
         */
        int used_add = 0;
        int used_del = 0;

        /*
         * The two halves of the buffer, keyed by ind||w so that a pending update can be found and
         * cancelled in constant time. The value is the pair itself, because offloading needs to
         * hand e_s-Gen a document collection.
         */
        unordered_map<string, tuple<string, int>> buff_add;
        unordered_map<string, tuple<string, int>> buff_del;

        void BufferUp(const bool op, const string &ind, const int w);
        void Offload(const bool op, vector<tuple<string, string>> &u_tokens, const bool even_if_empty = false);   // One epoch: DB-Conversion, then Sigma.Setup

    public:

        // Constructor function
        Psi()
        {
            cout << "RQDSSE Psi: Begins " << endl;
        }
        //Destructor function
        ~Psi()
        {
            cout << "RQDSSE Psi: Ends " << endl;
        }

        void Setup(const int keyword_space, const int buffer_capacity = Psi_Default_Buffer);

        void Update_client(const bool op, const string &ind, const int w, vector<tuple<string, string>> &u_tokens);
        void Update_server(const vector<tuple<string, string>> &u_tokens);

        /*
         * Offloads whatever the buffer still holds, without waiting for it to fill. This is not part
         * of the scheme -- Psi uploads on a full buffer and at no other time -- but a client shutting
         * down would do it, and a benchmark needs it to reach the state where everything measured is
         * actually at the server rather than split across the wire and the client's memory.
         */
        void Flush(vector<tuple<string, string>> &u_tokens);

        void Search_client(const tuple<int, int> &range_query, vector<PsiToken> &S_add, vector<PsiToken> &S_del);
        void Search_server(const vector<PsiToken> &S_add, const vector<PsiToken> &S_del, vector<PsiRes> &R_add, vector<PsiRes> &R_del);
        PsiResult Search_post(const tuple<int, int> &range_query, const string &Delta1, const string &Delta2,
                              const vector<PsiRes> &R_add, const vector<PsiRes> &R_del);

        long long Buffer_Count(const tuple<int, int> &range_query, const string &Delta1, const string &Delta2) const;

        int Epochs_add()   const { return ep_add; }                                                       // For the driver and the benchmarks
        int Epochs_del()   const { return ep_del; }
        int Buffered_add() const { return (int)buff_add.size(); }
        int Buffered_del() const { return (int)buff_del.size(); }

        Mitra &Sigma() { return MITRA_; }
};

#endif
