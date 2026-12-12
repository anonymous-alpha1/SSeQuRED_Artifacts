#include "Mitra.h"

/*
 * Mitra Update(K, op, (w, ind), sigma; EDB)                                [Mitra.pdf, Algorithm 2]
 * Client:
 *   1: if FileCnt[w] is NULL then
 *   2:     FileCnt[w] = 0
 *   3: end if
 *   4: FileCnt[w]++
 *   5: addr = G_K(w, FileCnt[w]||0)
 *   6: val  = (ind||op) XOR G_K(w, FileCnt[w]||1)
 *   7: Send (addr, val) to the server
 * Server:
 *   8: Set DictW[addr] = val
 */

void Mitra::Update_client(const string &ind, const string &keyword, const bool op, tuple<string, string> &u_token)
{
    // Client Side

    int c = 0;
    int decision = 0;

    decision = Retrive_FileCnt_DB(this->Data.map1, keyword, c);                             // Retrieving the counter FileCnt[keyword] from the database map1 if it exists
    if(decision == 0)
    {
        c = 0;                                                                              // The keyword is being updated for the very first time
    }

    c = c + 1;

    Store_FileCnt_DB(this->Data.map1, keyword, c);

    Update_client_static(ind, keyword, op, c, u_token);                                     // The counter is settled, the rest is the same either way

}

void Mitra::Update_client_static(const string &ind, const string &keyword, const bool op, const int c, tuple<string, string> &u_token, const SecByteBlock *key)
{
    // Client Side, with the counter supplied by the caller rather than read from FileCnt

    const SecByteBlock &k = key ? *key : this->Data.client_sk;

    string t_keyword;
    t_keyword = Mitra_Trapdoor(k, keyword);

    if((int)ind.size() != this->width_ind)
    {
        cerr << "Error: the identifier is " << ind.size() << " bytes, but the configured width is "
             << this->width_ind << endl;
        return;
    }

    string ind_op;
    ind_op = ind + to_string(op == true ? 1 : 0);                                           // ind takes width_ind byte and op takes 1 byte, so ind||op takes width_val byte

    get<0>(u_token) = Mitra_Addr(t_keyword, c);                                             // addr
    get<1>(u_token) = xorStrings(ind_op, Mitra_Mask(t_keyword, c, this->width_val));        // val

}

void Mitra::Update_server(const tuple<string, string> &u_token)
{
    // Server Side
    rocksdb::Status status = this->Data.map2->Put(rocksdb::WriteOptions(), get<0>(u_token), get<1>(u_token));
    if(!status.ok())
    {
        cerr << "Error writing to RocksDB:" << status.ToString() << endl;
    }
}
