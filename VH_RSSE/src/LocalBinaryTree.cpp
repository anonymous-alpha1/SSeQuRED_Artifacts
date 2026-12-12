#include "VH_RSSE.h"

/*
 * BinaryTree.BuildTree(C) and BinaryTree.LocalSearch(Q, BT)                [Liu et al., Algorithm 1]
 *
 * The tree is held as a complete binary tree in an array: the root is node 1, node i has children
 * 2i and 2i+1, and the 2^kappa leaves start at index `leaves`. Each node keeps [N_min, N_max] with
 * N_min = N.left_min and N_max = N.right_max, as the paper specifies.
 *
 * Defect (i): the paper generates 2^kappa leaves for 2^(kappa-1) < |C| <= 2^kappa but assigns only
 * |C| of them, then reads N.left_min and N.right_max off the surplus.
 *
 * The surplus leaves are padded with +infinity, and the sign matters. Since N_max := N.right_max,
 * a node's max is the max of the rightmost leaf beneath it, which is the maximum over its whole
 * subtree only while leaf maxima are non-decreasing left to right. Padding with -infinity breaks
 * that: any node whose rightmost leaf is a sentinel inherits -infinity, the test v <= N.left_max
 * then fails for every v, and the descent is pushed right into the padding, leaving the real
 * subranges under that node unreachable. Padding with +infinity keeps the sequence non-decreasing,
 * so a descent lands on a sentinel only when the value really is past every subrange -- which the
 * caller detects by the returned index being at least |C|.
 *
 * Defect (j): the paper collects the two descents with a set union and then parses the result as
 * exactly two subranges. For a narrow range both endpoints land on the same leaf, the union
 * collapses to one element, and the parse fails. The two descents are kept apart here.
 */

void VH::BuildTree()
{
    const int n = (int)this->C.size();

    this->BT.clear();
    this->leaves = 0;

    if(n == 0)
    {
        return;
    }

    this->leaves = 1;
    while(this->leaves < n)                                                                 // The smallest 2^kappa with |C| <= 2^kappa
    {
        this->leaves = this->leaves * 2;
    }

    this->BT.assign(2 * this->leaves, make_pair(INT_MAX, INT_MAX));                         // Node 0 is unused, the root is node 1

    for(int j = 0; j < this->leaves; j++)
    {
        if(j < n)
        {
            this->BT[this->leaves + j] = make_pair(this->C[j].min, this->C[j].max);
        }
        else
        {
            this->BT[this->leaves + j] = make_pair(INT_MAX, INT_MAX);                       // (i): a sentinel leaf, never selected before a real one
        }
    }

    for(int i = this->leaves - 1; i >= 1; i--)
    {
        this->BT[i].first  = this->BT[2 * i].first;                                         // N_min := N.left_min
        this->BT[i].second = this->BT[2 * i + 1].second;                                    // N_max := N.right_max
    }
}

int VH::Descend(const int value) const                                                      // The leaf reached by the paper's descent, i.e. the first subrange with max >= value
{
    if(this->C.empty())
    {
        return 0;
    }

    int i = 1;

    while(i < this->leaves)                                                                 // Nodes 1 .. leaves-1 are the internal ones
    {
        if(value <= this->BT[2 * i].second)                                                 // if v <= N.left_max then go left, else go right
        {
            i = 2 * i;
        }
        else
        {
            i = 2 * i + 1;
        }
    }

    return i - this->leaves;
}

void VH::LocalSearch(const int v_l, const int v_r, int &lo_idx, int &hi_idx) const
{
    const int n = (int)this->C.size();

    lo_idx = 0;
    hi_idx = -1;

    if(n == 0)
    {
        return;
    }

    // The first subrange whose max reaches v_l
    lo_idx = Descend(v_l);
    if(lo_idx >= n || this->C[lo_idx].max < v_l)
    {
        lo_idx = n;                                                                         // v_l lies past every subrange, so nothing matches
    }

    /* The last subrange whose min is still below v_r. One descent settles it: if v_r falls inside
     * the subrange the descent found, that is the one; if it falls in the gap before it, the
     * previous subrange is the last that qualifies.
     */
    int j = Descend(v_r);

    if(j >= n)
    {
        hi_idx = n - 1;                                                                     // v_r lies past every subrange, so all of them qualify
    }
    else if(v_r >= this->C[j].min)
    {
        hi_idx = j;
    }
    else
    {
        hi_idx = j - 1;
    }
}
