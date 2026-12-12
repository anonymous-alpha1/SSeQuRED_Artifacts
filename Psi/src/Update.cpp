#include "Psi.h"

/*
 * BufferUp(buffer, epoch, (op, ind, w))                                    [cf. paper, Algorithm 5]
 *
 * An update is recorded locally, and an update that cancels a pending one of the opposite kind
 * removes it instead. The two branches are mirror images:
 *
 *      add:  if (ind,w) is pending deletion, drop the deletion;  otherwise record the addition
 *      del:  if (ind,w) is pending addition, drop the addition;  otherwise record the deletion
 *
 * The cancelling branch must not also write into the other half of the buffer. Consider a document uploaded in an earlier add epoch, then deleted, then added again
 * before the delete buffer is offloaded. The deletion is still pending, so cancelling it restores
 * the document; recording an addition as well would leave the server holding two add entries and
 * one delete entry for it, and the client would count it twice. The mirror case is a deletion of a
 * still-buffered addition: nothing was ever uploaded, so there is nothing for the server to
 * subtract and no deletion should be recorded.
 *
 * With this rule the accounting is exact. For every document and every range, the add entries the
 * server holds minus the delete entries is 1 if the document is live and 0 otherwise, which is what
 * lets the client answer with a sum of per-epoch counts.
 */

void Psi::BufferUp(const bool op, const string &ind, const int w)
{
    string key = ind + "|" + to_string(w);

    unordered_map<string, tuple<string, int>> &same     = op ? buff_add : buff_del;
    unordered_map<string, tuple<string, int>> &opposite = op ? buff_del : buff_add;

    auto pending = opposite.find(key);

    if(pending != opposite.end())
    {
        opposite.erase(pending);                                                            // The two cancel, and neither reaches the server
        return;
    }

    same[key] = make_tuple(ind, w);
}

/*
 * DB-Conversion_d(D, W, op, ep) followed by Sigma.Setup_C                  [cf. paper, Algorithms 2, 7]
 *
 * The buffer is treated as a static database in its own right: e_s-Gen ranks its documents and
 * every keyword of the space receives the pair (l, u) of its run within *this buffer*, absent
 * keywords included. The entry is stored under the tagged keyword op||w||ep.
 *
 * The epoch counter is advanced before the conversion, so epochs are numbered 1, 2, 3, ... and a
 * search over 1..ep_op asks for exactly the epochs that exist.
 *
 * The buffer is cleared here, so no epoch re-uploads what its predecessors did.
 */
void Psi::Offload(const bool op, vector<tuple<string, string>> &u_tokens, const bool even_if_empty)
{
    unordered_map<string, tuple<string, int>> &buffer = op ? buff_add : buff_del;

    if(buffer.empty() && !even_if_empty)
    {
        return;                                                                             // A flush of an empty buffer has nothing to say
    }

    int &ep = op ? ep_add : ep_del;
    ep = ep + 1;

    SecByteBlock K_ep = Psi_EpochKey(MITRA_.Get_Client_sk(), op, ep);                       // This epoch's own Sigma instance

    vector<tuple<string, int>> D;                                                           // The buffer, as a document collection
    D.reserve(buffer.size());

    for(const auto &entry : buffer)
    {
        D.push_back(entry.second);
    }

    vector<tuple<int, int>> e_s = DB_Conversion(D, m);                                      // Sorts the buffer and ranks it, exactly as Pi does at setup

    for(int i = 0; i < m; i++)
    {
        int l = get<0>(e_s[i]);
        int u = get<1>(e_s[i]);

        tuple<string, string> u_token;

        MITRA_.Update_client_static(encode_lu(l, u), to_string(i), true, 1, u_token, &K_ep);
        u_tokens.push_back(u_token);                                                        // Every entry of this epoch is an addition to Sigma, whatever op is
    }

    buffer.clear();
}

/*
 * Psi.Update(sigma_C, op, (ind, w); EDB)                                   [cf. paper, Algorithm 7]
 * Client:
 *   1: if buff_op is not full:  BufferUp(buffer, (op, ind, w));  return
 *   2: else:                    DB~ <- DB-Conversion_d(buff_op, W, op, ep_op);  ep_op <- ep_op + 1
 *   3: EDB^op_ep <- Sigma.Setup_C(K, sigma_C, DB~)
 *   4: Send EDB^op_ep to the server
 * Server:
 *   5: Store EDB^op_ep
 *
 * Fullness is tested before the update is taken in, and the update is buffered whether or not an
 * offload happened. The paper's Algorithm 7 uploads when the
 * B-th update arrives and this code when the next one does; both count updates rather than buffer
 * entries, and they produce the same epochs.
 *
 * An update therefore costs nothing at all B-1 times out of B, and costs one epoch -- m entries --
 * on the B-th. Amortised over the buffer that is m/B entries per update, which is why B wants to be
 * large.
 */
void Psi::Update_client(const bool op, const string &ind, const int w, vector<tuple<string, string>> &u_tokens)
{
    // Client Side

    u_tokens.clear();

    if(w < 0 || w >= m)
    {
        cerr << "Error: the update carries the value " << w
             << ", which is outside the keyword space [0, " << m - 1 << "]" << endl;
        return;
    }

    int &used = op ? used_add : used_del;

    if(used >= capacity)
    {
        Offload(op, u_tokens, true);                                                        // Every B updates of a type, whatever the buffer still holds
        used = 0;
    }

    BufferUp(op, ind, w);
    used = used + 1;
}

void Psi::Flush(vector<tuple<string, string>> &u_tokens)
{
    // Client Side

    u_tokens.clear();

    Offload(true,  u_tokens);                                                               // Each is a no-op on an empty buffer, and costs an epoch otherwise
    Offload(false, u_tokens);

    used_add = 0;                                                                           // The next epoch starts its count afresh
    used_del = 0;
}

void Psi::Update_server(const vector<tuple<string, string>> &u_tokens)
{
    // Server Side

    for(const auto &u_token : u_tokens)
    {
        MITRA_.Update_server(u_token);                                                      // The addresses carry the epoch, so one store holds them all
    }
}
