/* n64-cflags: -O3 */
/* mtxutil.c -- libultra's matrix utilities (gu/mtxutil.c): float identity,
 * the identity Mtx, and the float matrix to Mtx copies.
 */

#include <string.h>

/* -- declarations -- */
typedef float Matrix[4][4];
typedef struct { float m[4][4]; } Mtx;
void guMtxIdentF(float mf[4][4]);
/* -- end declarations -- */

/* WHAT IT DOES: Store a float matrix as an Mtx. */
/* @implements 0x80260ED0 tgr guMtxF2L */
void guMtxF2L(float mf[4][4], Mtx *m)
{
	memcpy(m->m, mf, sizeof m->m);
}

/* WHAT IT DOES: Set a float matrix to the identity. */
/* @implements 0x80260FD0 tgr guMtxIdentF */
void guMtxIdentF(float mf[4][4])
{
	int r, c;

	for (r = 0; r < 4; r++)
	    for (c = 0; c < 4; c++)
		if (r == c)
		    mf[r][c] = 1.0;
		else
		    mf[r][c] = 0.0;
}

/* WHAT IT DOES: Set an Mtx to the identity. */
/* @implements 0x80261058 tgr guMtxIdent */
void guMtxIdent(Mtx *m)
{
	guMtxIdentF(m->m);
}

/* WHAT IT DOES: Read an Mtx as a float matrix. */
/* @implements 0x80261088 tgr guMtxL2F */
void guMtxL2F(float mf[4][4], Mtx *m)
{
	memcpy(mf, m->m, sizeof m->m);
}

/* the identity, for the commands that load it */
const Mtx tgr_identity_mtx = { { { 1.0f, 0.0f, 0.0f, 0.0f },
				 { 0.0f, 1.0f, 0.0f, 0.0f },
				 { 0.0f, 0.0f, 1.0f, 0.0f },
				 { 0.0f, 0.0f, 0.0f, 1.0f } } };
