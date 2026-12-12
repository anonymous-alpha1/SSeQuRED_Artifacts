#ifndef MORSE_MITRA
#define MORSE_MITRA

#include <bitset>

#include "../../Mitra/Mitra.h"                                                                            // Sigma, the single-keyword DSSE that MoRSE is instantiated with

/*
 * MoRSE of Wang et al. (DSEE_Wang22.pdf, Figures 2 and 3), built on MITRA instead of FAST.
 *
 * This is a second instantiation of the same scheme, not a different scheme. `MoRSE/` holds the
 * original, which calls FAST; the range logic here -- GetBRC, the prefix updates, the union over
 * the cover -- is identical, and BRC.cpp is a verbatim copy. Only the underlying DSSE differs.
 *
 * The reason for it is comparison. Psi is built on MITRA, so measuring it against a MoRSE built on
 * FAST would compare two backends as much as two range schemes: different PRF constructions,
 * different numbers of AES calls per update, different key-value layouts. With both on MITRA the
 * backend cancels out and what is left is the range construction, which is the thing in question.
 *
 * The two instantiations cannot be linked into one binary -- FAST and MITRA each define their own
 * encryptAES, sha256 and the rest -- so a comparison run uses this one and never the other.
 */

/*
 * MITRA is response-hiding, where FAST is response-revealing, and that changes the shape of the
 * search rather than just its cost. The server returns the values of the covering nodes still
 * masked and the client removes the masks, so a search is three phases here against FAST's two.
 * Deletions are therefore resolved at the client, per covering node.
 *
 * This is not a handicap invented for MoRSE: it is the same three-phase shape Psi has, which is
 * what makes the timings comparable. It is also what MoRSE's own security argument wants, since
 * Section 6.1 of the paper upgrades the construction to backward security exactly by making the
 * underlying scheme hide its responses.
 */

/*
 * The width of a stored identifier, in bytes. MITRA pads to a fixed width and XORs against a mask
 * of the same length, so this fixes the size of every entry: an address of 32 bytes plus a value of
 * (width + 1). The default matches MITRA's own, and a benchmark may narrow it -- what matters for a
 * fair comparison is that the choice is stated, since MoRSE stores document identifiers where Psi
 * stores rank pairs.
 */
const int MoRSE_Ind_Width = 15;

vector<string> GetBRCm(const tuple<int, int> &range_query, const int &height);

void MoRSE_Setup(Mitra &MITRA_, const int ind_width = MoRSE_Ind_Width);

void MoRSE_Update_client(Mitra &MITRA_, const bool &op, const int &w, const string &ind, const int &m, vector<tuple<string, string>> &u_tokens);   // Range D = {0, 1, 2, ... 2^m -1}
void MoRSE_Update_server(Mitra &MITRA_, const vector<tuple<string, string>> &u_tokens);

/*
 * CSet is the best range cover. It stays at the client: the covering nodes are plaintext prefixes
 * of the queried range, and handing them to the server would give away the range itself. Only
 * `S`, the search tokens they generate, crosses the wire.
 */
void MoRSE_Search_client(Mitra &MITRA_, const tuple<int, int> &range_query, const int &m, vector<string> &CSet, vector<vector<string>> &S);
void MoRSE_Search_server(Mitra &MITRA_, const vector<vector<string>> &S, vector<vector<string>> &R);
void MoRSE_Search_post(Mitra &MITRA_, const vector<string> &CSet, const vector<vector<string>> &R, vector<string> &search_result);

#endif
